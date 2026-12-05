#include "ark/agent.hpp"
#include "ark/live_session.hpp"
#include "native_process.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <thread>

namespace {
using V = arkjson::Value;
using native_test::check;
namespace fs = std::filesystem;
using Call = std::function<V(const std::string&, const V&)>;

V json(const std::string& text) {
    V value;
    check(arkjson::parse(text, value), "Invalid fixture JSON");
    return value;
}
const V& field(const V& value, const char* key) {
    const auto* found = value.find(key);
    check(found != nullptr, std::string("Missing ") + key);
    return *found;
}
double number(const V& value, const char* key) {
    const auto& found = field(value, key);
    check(found.t == V::Num && std::isfinite(found.num), std::string("Invalid number for ") + key);
    return found.num;
}
V atRevision(double revision, V args = V::makeObj()) {
    args.set("expected_revision", V::makeNum(revision));
    return args;
}
V pathArgs(const fs::path& path) {
    V args = V::makeObj();
    args.set("path", V::makeStr(native_test::pathUtf8(path)));
    return args;
}
void checkNear(double actual, double expected, double tolerance, const std::string& label) {
    check(std::isfinite(actual) && std::abs(actual - expected) <= tolerance,
          label + " expected " + V::makeNum(expected).dump() + ", got " + V::makeNum(actual).dump());
}

void exercise(const Call& dispatch, V fixture, const fs::path& directory) {
    auto call = [&](const std::string& tool, const V& args) {
        const auto result = dispatch(tool, args);
        const auto& data = field(result, "structuredContent");
        if (field(result, "isError").b) throw std::runtime_error(tool + " failed: " + data.dump());
        return data;
    };
    auto historyHead = [&] {
        return field(call("history_info", json(R"({"limit":1})")), "head_id").asStr();
    };
    auto saveAndReopen = [&](const fs::path& path, const V& change) {
        const double revision = number(change, "revision");
        const auto head = field(change, "head_id").asStr();
        check(!head.empty(), "Missing history head before saving");
        const auto save = call("doc_save", atRevision(revision, pathArgs(path)));
        check(number(save, "revision") == revision && fs::file_size(path) > 0, "Save revision or file");
        const auto blank = call("doc_new", atRevision(revision));
        check(number(blank, "feature_count") == 0, "Close must clear the fixture");
        const auto reopened = call("doc_load", atRevision(number(blank, "revision"), pathArgs(path)));
        check(number(reopened, "feature_count") == 2, "Both editable loft and shell must reopen");
        check(historyHead() == head, "Reopened the wrong history head");
        return number(reopened, "revision");
    };

    const auto state = call("doc_info", json(R"({"detail":"revision"})"));
    const auto blank = call("doc_new", atRevision(number(state, "revision")));
    const auto authored = call("doc_apply", atRevision(number(blank, "revision"), std::move(fixture)));
    const auto& ids = field(authored, "created_ids");
    check(ids.arr.size() == 2 && ids.arr.back().t == V::Num, "Missing shell feature ID");
    V shell = json(R"({"detail":"report"})");
    shell.set("id", ids.arr.back());
    auto report = [&] {
        const auto inspected = call("native_inspect", shell);
        const auto& value = field(inspected, "report");
        check(field(value, "brep_valid").b && number(value, "solids") == 1, "Expected one valid solid");
        check(number(value, "area_mm2") > 0 && number(value, "volume_mm3") > 0, "Nonpositive shell");
        return value;
    };

    const double openRevision = saveAndReopen(directory / "original.ark", authored);
    const auto original = report();
    // Every section coordinate, station height and the shell thickness scale
    // together. The power laws give the edited shape an independent dimensional check.
    auto edit = json(R"({"commands":[{"op":"param.set","name":"size","expr":1.25}]})");
    const double scale = number(field(edit, "commands").arr.front(), "expr");
    const auto edited = call("doc_apply", atRevision(openRevision, std::move(edit)));
    check(number(edited, "revision") == openRevision + 1 &&
          field(edited, "head_id").str != field(authored, "head_id").str, "Edit did not advance history");
    const auto beforeSave = report();
    const double expectedArea = number(original, "area_mm2") * scale * scale;
    const double expectedVolume = number(original, "volume_mm3") * scale * scale * scale;
    checkNear(number(beforeSave, "area_mm2"), expectedArea, expectedArea * 1e-8, "Edited area (mm2)");
    checkNear(number(beforeSave, "volume_mm3"), expectedVolume, expectedVolume * 1e-8, "Edited volume (mm3)");

    const double reopenedRevision = saveAndReopen(directory / "edited.ark", edited);
    const auto reopened = report();
    checkNear(number(reopened, "area_mm2"), number(beforeSave, "area_mm2"), expectedArea * 1e-10, "Reopened area");
    checkNear(number(reopened, "volume_mm3"), number(beforeSave, "volume_mm3"), expectedVolume * 1e-10, "Reopened volume");
    const auto step = directory / "edited.step";
    auto exportArgs = pathArgs(step);
    exportArgs.set("id", field(shell, "id"));
    const auto exported = call("export_step", atRevision(reopenedRevision, exportArgs));
    const auto inspection = call("cad_inspect", pathArgs(step));
    const auto& units = field(inspection, "units");
    const auto& declared = field(units, "declared_length_units");
    check(field(units, "model_length_unit").str == "mm" && number(units, "system_length_unit_mm") == 1 &&
          declared.arr.size() == 1 && declared.arr[0].str == "millimetre", "STEP millimetre evidence");
    const auto& stepReport = field(inspection, "report");
    check(field(stepReport, "brep_valid").b && number(stepReport, "solids") == 1, "Invalid transferred solid");
    const auto& faces = field(stepReport, "face_inventory").arr;
    check(std::any_of(faces.begin(), faces.end(), [](const V& f) {
        const auto kind = field(f, "type").asStr();
        return kind == "offset" || kind == "bspline" || kind == "bezier";
    }), "STEP must contain freeform faces");
    const auto offsetFaces = std::count_if(faces.begin(), faces.end(), [](const V& f) {
        return field(f, "type").str == "offset";
    });
    const auto& bounds = field(stepReport, "bounds_mm");
    check(bounds.arr.size() == 6 && bounds.arr[2].t == V::Num && bounds.arr[5].t == V::Num,
          "Missing STEP height bounds");
    checkNear(bounds.arr[5].num - bounds.arr[2].num, 48 * scale, 1e-6, "STEP height (mm)");
    checkNear(number(stepReport, "area_mm2"), expectedArea, expectedArea * 1e-8, "STEP area (mm2)");
    checkNear(number(stepReport, "volume_mm3"), expectedVolume, expectedVolume * 1e-8, "STEP volume (mm3)");

    auto importArgs = pathArgs(step);
    importArgs.set("mode", V::makeStr("import"));
    const auto imported = call("import_cad", atRevision(reopenedRevision, importArgs));
    const auto hash = field(exported, "step_sha256").asStr();
    check(hash.size() == 64 && hash == field(inspection, "source_sha256").str &&
          hash == field(imported, "source_sha256").str, "Import must consume the exported bytes");
    check(number(imported, "revision") == reopenedRevision + 1, "STEP import revision");
    V compareArgs = V::makeObj();
    compareArgs.set("id", field(imported, "created_id"));
    compareArgs.set("compare_id", field(shell, "id"));
    const auto comparison = field(call("cad_inspect", compareArgs), "comparison");
    check(field(comparison, "comparison_checked").b && field(comparison, "equivalent_in_scope").b,
          "Imported STEP differs from the reopened exact shell: " + comparison.dump());
    std::cout << std::setprecision(12) << "STEP mm, 1 solid, " << offsetFaces << " offset faces, area "
              << number(stepReport, "area_mm2") << " mm2, volume " << number(stepReport, "volume_mm3")
              << " mm3, symmetric difference " << number(comparison, "symmetric_difference_mm3") << " mm3\n";
}

void setPath(const char* name, const fs::path& value) {
#ifdef _WIN32
    check(_wputenv_s(native_test::wide(name).c_str(), value.c_str()) == 0, name);
#else
    check(setenv(name, value.c_str(), 1) == 0, name);
#endif
}
}

int main(int argc, char** argv) {
    try {
        check(argc == 3 || argc == 4, "Expected a fixture, OCCT worker and optional Studio executable");
        const auto fixture = json(native_test::readFile(argv[1]));
        native_test::TempDirectory temp("ark-loft-step-");
        setPath("ARK_OCCT_WORKER", fs::absolute(argv[2]));
        setPath("ARK_MEMORY_DIRECTORY", temp.path() / "memory");
        setPath("ARK_NATIVE_CACHE_DIRECTORY", temp.path() / "cache");
        if (argc == 3) {
            ark::AgentSession session;
            exercise([&](const std::string& name, const V& args) { return session.call(name, args); },
                     fixture, temp.path());
        } else {
#ifdef _WIN32
            const auto profile = temp.path() / "profile";
            fs::create_directory(profile);
            setPath("LOCALAPPDATA", profile);
            setPath("APPDATA", profile);
            // Pin Studio to this build even when the user has a newer runtime installed.
            check(SetEnvironmentVariableW(L"ARK_UPDATE_LAUNCHED", L"1") != 0, "Pin Studio runtime");
            const auto endpointFile = temp.path() / "endpoint.txt";
            native_test::Process studio(fs::absolute(argv[3]),
                {"--live-endpoint-file", native_test::pathUtf8(endpointFile),
                 "--settings-file", native_test::pathUtf8(temp.path() / "settings.json"), "--size", "1280", "800"},
                temp.path());
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
            std::string endpoint;
            while (endpoint.empty()) {
                check(studio.running() && std::chrono::steady_clock::now() < deadline,
                      "Studio did not publish its local endpoint");
                std::ifstream input(endpointFile);
                std::getline(input, endpoint);
                if (endpoint.empty()) std::this_thread::sleep_for(std::chrono::milliseconds(25));
            }
            exercise([&](const std::string& name, const V& args) { return ark::callLiveSession(endpoint, name, args); },
                     fixture, temp.path());
#else
            throw std::runtime_error("Studio requires Windows");
#endif
        }
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Shelled loft round trip failed: " << e.what() << '\n';
        return 1;
    }
}
