// 089E measured scan reference: package contract, subdivision parity with the
// package producers, persistence, immutability, agent reads and comparisons.
#include "ark/agent.hpp"
#include "ark/iteration_history.hpp"
#include "ark/scan_mesh.hpp"
#include "ark/serialize.hpp"
#include "ark/snapshot_032d.hpp"
#include "ark/io.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <limits>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using arkjson::Value;
using ark::u8;
using ark::u32;

int checks = 0;
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

Value parse(const std::string& text) {
    Value value;
    if (!arkjson::parse(text, value)) throw std::runtime_error("invalid test JSON");
    return value;
}

Value accepted(const Value& response) {
    const Value* error = response.find("isError");
    if (error && error->b) {
        const Value* payload = response.find("structuredContent");
        throw std::runtime_error(payload && payload->find("error") ? payload->find("error")->str : "MCP call failed");
    }
    return *response.find("structuredContent");
}

std::string failure(ark::AgentSession& session, const char* tool, const Value& args) {
    const Value response = session.call(tool, args);
    const Value* error = response.find("isError");
    if (!error || !error->b) throw std::runtime_error(std::string(tool) + " should have failed");
    return response.find("structuredContent")->find("error")->str;
}

std::string base64(const std::vector<u8>& bytes) {
    static const char* alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((bytes.size() + 2) / 3 * 4);
    for (size_t i = 0; i < bytes.size(); i += 3) {
        const u32 n = (u32)bytes[i] << 16 | (i + 1 < bytes.size() ? (u32)bytes[i + 1] << 8 : 0) | (i + 2 < bytes.size() ? bytes[i + 2] : 0);
        out.push_back(alphabet[n >> 18 & 63]);
        out.push_back(alphabet[n >> 12 & 63]);
        out.push_back(i + 1 < bytes.size() ? alphabet[n >> 6 & 63] : '=');
        out.push_back(i + 2 < bytes.size() ? alphabet[n & 63] : '=');
    }
    return out;
}

template <class T>
std::vector<u8> raw(const std::vector<T>& values) {
    std::vector<u8> out(values.size() * sizeof(T));
    if (!out.empty()) std::memcpy(out.data(), values.data(), out.size());
    return out;
}

struct ScanFixture {
    std::vector<float> positions;
    std::vector<u32> indices;
    int levels = 0;
    std::vector<u8> colors;
};

Value package(const ScanFixture& scan, const char* generator = "ark-scan test") {
    const auto p = raw(scan.positions), i = raw(scan.indices);
    std::string joined(p.begin(), p.end());
    joined.append(i.begin(), i.end());
    joined.append(scan.colors.begin(), scan.colors.end());
    Value out = Value::makeObj();
    out.set("format", Value::makeStr("ark-scan-mesh"));
    out.set("version", Value::makeNum(1));
    out.set("generator", Value::makeStr(generator));
    out.set("vertices", Value::makeNum((double)scan.positions.size() / 3));
    out.set("triangles", Value::makeNum((double)scan.indices.size() / 3));
    out.set("positions_f32le_base64", Value::makeStr(base64(p)));
    out.set("indices_u32le_base64", Value::makeStr(base64(i)));
    if (!scan.colors.empty()) {
        out.set("color_levels", Value::makeNum(scan.levels));
        out.set("colors_rgb8_base64", Value::makeStr(base64(scan.colors)));
    }
    out.set("payload_sha256", Value::makeStr(ark::iterationSha256(joined)));
    out.set("measured", parse(R"({"envelope":{"length_mm":10,"width_mm":10,"height_mm":10,"base_mm":[5,5,0],"x_dir":[1,0,0]},"cylinders":[],"planes":[{"id":"scan_p1","origin_mm":[5,5,0],"normal":[0,0,1],"rms_mm":0.4}]})"));
    return out;
}

// Closed 10 mm cube, corner at the origin, outward counter-clockwise faces.
ScanFixture cube(int levels) {
    ScanFixture scan;
    for (int z = 0; z < 2; ++z) for (int y = 0; y < 2; ++y) for (int x = 0; x < 2; ++x)
        for (float c : {10.f * x, 10.f * y, 10.f * z}) scan.positions.push_back(c);
    scan.indices = {0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5};
    scan.levels = levels;
    const size_t fine = ark::scanMeshSubdividedVertexCount(8, scan.indices, levels);
    for (size_t v = 0; v < fine; ++v) for (int k = 0; k < 3; ++k) scan.colors.push_back((u8)((v * 37 + k * 91) & 255));
    return scan;
}

Value addScan(ark::AgentSession& session, const Value& scan, const char* name = "Scan") {
    Value command = Value::makeObj(), commands = Value::makeArr(), args = Value::makeObj();
    command.set("op", Value::makeStr("feature.add"));
    command.set("type", Value::makeStr("scan_mesh"));
    command.set("name", Value::makeStr(name));
    command.set("scan", scan);
    commands.arr.push_back(command);
    args.set("expected_revision", Value::makeNum((double)session.revision));
    args.set("commands", commands);
    return args;
}

Value ids(double id) { Value v = Value::makeObj(); v.set("id", Value::makeNum(id)); return v; }

void subdivisionMatchesProducer() {
    // Two triangles sharing edge 1-2. The producer numbers midpoints in the
    // order the triangles first reach each undirected edge: ab, bc, ca.
    std::vector<float> positions = {0, 0, 0, 2, 0, 0, 0, 2, 0, 2, 2, 0};
    std::vector<u32> indices = {0, 1, 2, 1, 3, 2};
    ark::scanMeshSubdivide(positions, indices, 1);
    check(positions.size() == 9 * 3, "two triangles with five edges gain five midpoints");
    const std::vector<u32> expected = {0, 4, 6, 4, 1, 5, 6, 5, 2, 4, 5, 6, 1, 7, 5, 7, 3, 8, 5, 8, 2, 7, 8, 5};
    check(indices == expected, "triangle split order and midpoint numbering follow the published package contract");
    // Midpoint 4 lies between 0 and 1; midpoint 5 between 1 and 2 (shared).
    check(positions[12] == 1 && positions[13] == 0 && positions[15] == 1 && positions[16] == 1, "midpoints average their parent vertices");
    check(ark::scanMeshSubdividedVertexCount(4, {0, 1, 2, 1, 3, 2}, 2) == 25, "two levels of a two-triangle square give a 5x5 lattice");
    std::vector<float> none = {0, 0, 0, 1, 0, 0, 0, 1, 0};
    std::vector<u32> one = {0, 1, 2};
    ark::scanMeshSubdivide(none, one, 0);
    check(one.size() == 3 && none.size() == 9, "zero levels leave the measured mesh unchanged");
}

void evaluatesPersistsAndStaysImmutable(const std::filesystem::path& dir) {
    ark::AgentSession session;
    const auto scan = cube(2);
    const Value created = accepted(session.call("doc_apply", addScan(session, package(scan))));
    const double id = created.find("created_ids")->arr.at(0).num;
    const ark::Body* body = nullptr;
    for (const auto& b : session.document.evalBodies) if (b.id == (ark::u64)id) body = &b;
    check(body && body->baked, "scan evaluates to a display body");
    check(body->baked->triCount() == 12 * 16, "two colour levels display 16 triangles per measured triangle");
    check(body->baked->hasVertexColors() && body->baked->rgb.size() == scan.colors.size(), "measured colours travel with the display mesh");
    check(body->baked->rgb[30] == scan.colors[30], "colour bytes are preserved in subdivided vertex order");
    check(body->nativeData.find("measured_triangles")->num == 12 && body->nativeData.find("geometric_authority")->str == "measured_reference", "report separates measured and display counts and names the authority");
    check(body->nativeData.find("closed_oriented_edges")->b, "a flat subdivision of a closed cube stays closed and oriented");

    const auto json = ark::documentToJson(session.document, false, false);
    const Value saved = parse(json);
    check(saved.find("version")->num == 61, "a scan reference saves document version 61");
    const auto jsonPath = (dir / "scan.arkjson").string(), containerPath = (dir / "scan.ark").string();
    check(ark::saveDocument(session.document, jsonPath.c_str()) && ark::saveDocument(session.document, containerPath.c_str()), "scan saves as JSON and container");
    for (const auto& path : {jsonPath, containerPath}) {
        Value args = Value::makeObj();
        args.set("path", Value::makeStr(path));
        ark::AgentSession reopened;
        accepted(reopened.call("doc_load", args));
        const auto again = ark::documentToJson(reopened.document, false, false);
        check(again == json, "scan reopens byte-identically from " + path);
        check(reopened.document.evalBodies.size() == 1 && reopened.document.evalBodies[0].baked->rgb == body->baked->rgb, "reopened scan reproduces colours");
    }
    Value downgraded = saved;
    downgraded.set("version", Value::makeNum(60));
    ark::Document rejected;
    std::string error;
    check(!ark::documentFromJson(downgraded.dump(), rejected, &error) && error.find("version 61") != std::string::npos, "an older format cannot carry a scan: " + error);

    // Immutable payload; display metadata may change.
    Value edit = parse(R"({"commands":[{"op":"feature.edit","id":1,"p":{"dx":1}}]})");
    edit.set("expected_revision", Value::makeNum((double)session.revision));
    check(failure(session, "doc_apply", edit).find("immutable") != std::string::npos, "scan parameters are immutable");
    Value replace = Value::makeObj(), commands = Value::makeArr(), command = Value::makeObj();
    command.set("op", Value::makeStr("feature.edit"));
    command.set("id", Value::makeNum(id));
    command.set("scan", package(cube(0)));
    commands.arr.push_back(command);
    replace.set("commands", commands);
    replace.set("expected_revision", Value::makeNum((double)session.revision));
    check(failure(session, "doc_apply", replace).find("immutable") != std::string::npos, "scan payload cannot be replaced in place");
    Value rename = parse(R"({"commands":[{"op":"feature.edit","id":1,"name":"Dinosaur scan"}]})");
    rename.set("expected_revision", Value::makeNum((double)session.revision));
    accepted(session.call("doc_apply", rename));
    check(session.document.find((ark::u64)id)->name == "Dinosaur scan", "a scan can be renamed");
    Value weld = parse(R"({"commands":[{"op":"feature.add","type":"mesh_weld","inputs":[1]}]})");
    weld.set("expected_revision", Value::makeNum((double)session.revision));
    check(failure(session, "doc_apply", weld).find("reference evidence") != std::string::npos, "mesh operations reject a scan input");

    // Agent reads never return the base64 payload.
    const Value document = accepted(session.call("doc_get", Value::makeObj()));
    const auto text = document.dump();
    check(text.find("positions_f32le_base64") == std::string::npos && text.find("positions_f32le_bytes") != std::string::npos, "doc_get summarizes scan payload channels");
    const Value mesh = accepted(session.call("mesh_inspect", ids(id)));
    check(mesh.dump().find("_base64") == std::string::npos && mesh.find("scan") && mesh.find("scan")->find("package")->find("measured"), "mesh_inspect on a scan returns provenance and fits without payload");
    check(mesh.find("mesh_model") && mesh.find("mesh_model")->find("mesh_operation")->str == "scan_mesh", "mesh_inspect reports the scan authority");
    check(mesh.find("mesh_model")->find("bounds_mm")->find("size")->arr[2].num == 10, "scan bounds are measured in mm");
    Value compact = ids(id);
    compact.set("include_measured", Value::makeBool(false));
    check(!accepted(session.call("mesh_inspect", compact)).find("scan")->find("package")->find("measured"), "include_measured:false omits the producer evidence");
    Value misplaced = Value::makeObj();
    misplaced.set("compare_id", Value::makeNum(id));
    check(failure(session, "mesh_inspect", misplaced).find("scan_mesh id") != std::string::npos, "comparison arguments require a scan id");

    check(ark::rawScanFeature(session.document) == (ark::u64)id, "a document holding only a scan is a raw scan");
    const auto prompt = ark::scanPolishPrompt(session.document, (ark::u64)id);
    for (const char* needle : {"Polish model with ARK", "mesh_inspect{id:1,compare_id:", "expected_revision", "Never edit, replace or delete the scan", "envelope"})
        check(prompt.find(needle) != std::string::npos, std::string("polish brief mentions ") + needle);
    const Value bom = accepted(session.call("bom_inspect", Value::makeObj()));
    check(bom.dump().find("Dinosaur scan") == std::string::npos, "a scan reference is not a BOM part");

    // A reconstruction candidate beside the scan.
    Value box = parse(R"({"commands":[{"op":"feature.add","type":"box","name":"Rebuilt","p":{"dx":10,"dy":10,"dz":10}},{"op":"feature.add","type":"box","name":"Too big","p":{"dx":12,"dy":12,"dz":12}}]})");
    box.set("expected_revision", Value::makeNum((double)session.revision));
    accepted(session.call("doc_apply", box));
    check(ark::rawScanFeature(session.document) == 0, "authored features end the raw-scan state");
    Value compare = ids(id);
    compare.set("compare_id", Value::makeStr("Rebuilt"));
    const Value close = *accepted(session.call("mesh_inspect", compare)).find("scan")->find("comparison");
    check(close.find("scan_to_model")->find("max_mm")->num < 1e-4 && close.find("model_to_scan")->find("max_mm")->num < 1e-4, "an equal box measures no deviation: " + close.dump());
    compare.set("compare_id", Value::makeStr("Too big"));
    const Value far = *accepted(session.call("mesh_inspect", compare)).find("scan")->find("comparison");
    check(far.find("model_to_scan")->find("max_mm")->num > 1.9 && far.find("hausdorff_bound")->b == false, "a larger box shows its measured excess: " + far.dump());
}

void rejectsInvalidPackages() {
    ark::AgentSession session;
    const Value good = package(cube(1));
    auto expectReject = [&](Value scan, const char* needle, const char* what) {
        const auto message = failure(session, "doc_apply", addScan(session, scan));
        check(message.find(needle) != std::string::npos, std::string(what) + ": " + message);
        check(session.document.features.empty(), std::string(what) + " leaves the document unchanged");
    };
    Value v = good; v.set("payload_sha256", Value::makeStr(std::string(64, '0')));
    expectReject(v, "payload_sha256", "a wrong digest");
    v = good; v.set("unexpected", Value::makeNum(1));
    expectReject(v, "unknown package field", "an unknown field");
    v = good; v.set("format", Value::makeStr("ply"));
    expectReject(v, "format", "a foreign format");
    v = good; v.set("triangles", Value::makeNum(11));
    expectReject(v, "12 bytes per triangle", "a short index channel");
    v = good; { auto text = v.find("positions_f32le_base64")->str; text[5] = '*'; v.set("positions_f32le_base64", Value::makeStr(text)); }
    expectReject(v, "strict base64", "a non-base64 character");
    v = good; v.obj.erase(std::remove_if(v.obj.begin(), v.obj.end(), [](const auto& item) { return item.first == "colors_rgb8_base64"; }), v.obj.end());
    expectReject(v, "color_levels requires", "levels without colours");
    v = good; v.set("color_levels", Value::makeNum(2));
    expectReject(v, "colors", "colours for another subdivision level");
    ScanFixture outOfRange = cube(0);
    outOfRange.indices[4] = 99;
    expectReject(package(outOfRange), "references vertex 99", "an index outside the vertex channel");
    ScanFixture nonFinite = cube(0);
    nonFinite.positions[1] = std::numeric_limits<float>::infinity();
    expectReject(package(nonFinite), "finite", "a non-finite position");
    v = good; v.set("triangles", Value::makeNum((double)ark::kScanMaxTriangles + 1));
    expectReject(v, "triangles must be an integer", "a count beyond capacity");
}

// A producer-written fixture (tests/corpus/ark-scan-minimal-089e.ark): an independent
// writer and subdivision of the package, with colours computed by the producer.
void producerDocumentOpens(const std::string& path) {
    Value args = Value::makeObj();
    args.set("path", Value::makeStr(path));
    ark::AgentSession session;
    accepted(session.call("doc_load", args));
    check(session.document.features.size() == 1 && session.document.features[0].type == ark::FeatureType::ScanMesh && session.document.features[0].name == "Golden cube scan", "producer document holds one scan feature");
    const auto& body = session.document.evalBodies.at(0);
    check(body.nativeData.find("generator")->str == "ark-scan golden" && body.nativeData.find("measured_triangles")->num == 12 && body.nativeData.find("color_levels")->num == 2, "producer counts and colour levels are read as written");
    check(body.baked->triCount() == 192 && body.baked->vertCount() == 98 && body.baked->hasVertexColors(), "ARK's subdivision reaches the producer's 98 coloured vertices");
    check(body.nativeData.find("closed_oriented_edges")->b, "the producer's cube stays closed and outward after ARK's subdivision");
    // The producer coloured each subdivided vertex from its own position:
    // red rises with X, green with Y, blue with Z (mm, x12). ARK's vertex of
    // the same index must sit where that colour says.
    size_t matched = 0;
    for (size_t v = 0; v < body.baked->vertCount(); ++v) {
        const float x = body.baked->pos[v * 3], y = body.baked->pos[v * 3 + 1], z = body.baked->pos[v * 3 + 2];
        const int r = body.baked->rgb[v * 3], g = body.baked->rgb[v * 3 + 1], b = body.baked->rgb[v * 3 + 2];
        if (std::abs(r - (x + 10) * 12) <= 1.01 && std::abs(g - (y + 10) * 12) <= 1.01 && std::abs(b - z * 12) <= 1.01) ++matched;
    }
    check(matched == body.baked->vertCount(), "every producer colour lands on the vertex it was measured for (" + std::to_string(matched) + "/98)");
    check(ark::rawScanFeature(session.document) == 1, "the producer document opens as a raw scan with the Polish / Open as scanned choice");
    // The software snapshot agents look through draws the measured colour.
    const auto materials = ark::snapshotBodyMaterials(session.document, body, *body.baked);
    ark::SnapCam camera;
    camera.useTarget = true; camera.target = {0, 0, 10}; camera.useDirection = true; camera.direction = {1, -1, 1}; camera.up = {0, 0, 1}; camera.dist = 90; camera.fovDeg = 30;
    const ark::Image image = ark::renderSnapshot(*body.baked, 320, 200, camera, materials);
    size_t saturated = 0;
    for (size_t i = 0; i + 2 < image.px.size(); i += 3) {
        const int r = image.px[i], g = image.px[i + 1], b = image.px[i + 2];
        if (std::max({r, g, b}) - std::min({r, g, b}) > 60) ++saturated;
    }
    check(saturated > 2000, "the software snapshot shows the scan's colours, not the default grey (" + std::to_string(saturated) + " saturated pixels)");
    const auto& bounds = *body.nativeData.find("bounds_mm");
    check(bounds.find("min")->arr[2].num == 0 && bounds.find("max")->arr[2].num == 20 && bounds.find("size")->arr[0].num == 20, "producer millimetres and +Z up are preserved");
}

void largeScanRoundTrip(const std::filesystem::path& dir) {
    // A 300 x 300 cell height field with one colour level: 180k measured and
    // 720k displayed triangles, well beyond the old 4 MiB logical document.
    constexpr int cells = 300, n = cells + 1;
    ScanFixture scan;
    for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x)
        for (float c : {(float)x * 0.5f, (float)y * 0.5f, 3.f * std::sin(x * 0.05f) * std::cos(y * 0.04f)}) scan.positions.push_back(c);
    for (int y = 0; y < cells; ++y) for (int x = 0; x < cells; ++x) {
        const u32 i00 = (u32)(y * n + x), i10 = i00 + 1, i01 = i00 + (u32)n, i11 = i01 + 1;
        for (u32 index : {i00, i10, i01, i10, i11, i01}) scan.indices.push_back(index);
    }
    scan.levels = 1;
    const size_t fine = ark::scanMeshSubdividedVertexCount((size_t)n * n, scan.indices, 1);
    for (size_t v = 0; v < fine; ++v) for (int k = 0; k < 3; ++k) scan.colors.push_back((u8)(v * (k + 3)));
    ark::AgentSession session;
    const auto started = std::chrono::steady_clock::now();
    accepted(session.call("doc_apply", addScan(session, package(scan))));
    const auto evaluated = std::chrono::steady_clock::now();
    const auto path = (dir / "large-scan.ark").string();
    check(ark::saveDocument(session.document, path.c_str()), "large scan saves");
    Value args = Value::makeObj();
    args.set("path", Value::makeStr(path));
    ark::AgentSession reopened;
    accepted(reopened.call("doc_load", args));
    const auto loaded = std::chrono::steady_clock::now();
    const auto& body = reopened.document.evalBodies.at(0);
    check(body.baked->triCount() == (size_t)cells * cells * 2 * 4 && body.baked->hasVertexColors(), "large scan reopens with every displayed triangle and colour");
    const auto bytes = std::filesystem::file_size(path);
    std::cout << "large scan: measured " << scan.indices.size() / 3 << " / displayed " << body.baked->triCount() << " triangles, file " << bytes
              << " bytes, add+evaluate " << std::chrono::duration<double, std::milli>(evaluated - started).count() << " ms, save+load+evaluate "
              << std::chrono::duration<double, std::milli>(loaded - evaluated).count() << " ms\n";
    check(bytes > 4u * 1024u * 1024u, "fixture exceeds the legacy 4 MiB logical document size");
}
} // namespace

// 090B: context_graph on a document holding a large scan. The scan payload is
// immutable and digest-checked, so an unchanged document must not pay for
// serialising and hashing it on every call.
void contextGraphOnLargeScan() {
    ScanFixture scan; const int n = 700;
    for (int y = 0; y <= n; ++y) for (int x = 0; x <= n; ++x) for (float c : {(float)x * .1f, (float)y * .1f, (float)(.05 * std::sin(x * .1) * std::cos(y * .1))}) scan.positions.push_back(c);
    for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) { const u32 a = (u32)(y * (n + 1) + x), b = a + 1, c = a + (u32)n + 1, d = c + 1; for (u32 i : {a, b, d, a, d, c}) scan.indices.push_back(i); }
    ark::AgentSession session; session.suppressFailureCapture(); session.suppressIterationHistory();
    accepted(session.call("doc_apply", addScan(session, package(scan), "Large scan")));
    auto graph = [&] { Value args = Value::makeObj(); args.set("query", Value::makeStr("scan")); args.set("depth", Value::makeNum(1)); return accepted(session.call("context_graph", args)); };
    auto time = [](auto&& action) { const auto start = std::chrono::steady_clock::now(); action(); return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(); };
    Value first, again; const double build = time([&] { first = graph(); });
    double repeat = 0; for (int i = 0; i < 5; ++i) repeat += time([&] { again = graph(); });
    check(first.find("total_nodes")->num >= 1 && again.find("index_reused")->b && again.find("source_sha256")->str == first.find("source_sha256")->str, "context_graph reuses its index on an unchanged scan document");
    // An edit elsewhere still invalidates the index.
    accepted(session.call("doc_apply", parse(R"({"expected_revision":)" + std::to_string(session.revision) + R"(,"commands":[{"op":"param.set","name":"after_scan","expr":"3"}]})")));
    const Value edited = graph(); check(!edited.find("index_reused")->b && edited.find("source_sha256")->str != first.find("source_sha256")->str, "An edit beside the scan rebuilds the index");
    // The parameter-name walk no longer reads the base64 channels, so a short parameter name gets no spurious edge from the scan.
    accepted(session.call("doc_apply", parse(R"({"expected_revision":)" + std::to_string(session.revision) + R"(,"commands":[{"op":"param.set","name":"a","expr":"1"}]})")));
    const Value around = accepted(session.call("context_graph", parse(R"({"keys":["params:a"],"depth":1})")));
    check(around.find("page")->find("incident_edges")->num == 0, "The scan package creates no spurious parameter edge");
    std::cout << "SCAN_GRAPH triangles=" << scan.indices.size() / 3 << " first_call_ms=" << build << " unchanged_call_ms=" << repeat / 5 << std::endl;
}

int main(int argc, char** argv) {
    try {
        const auto dir = std::filesystem::temp_directory_path() / ("ark-scan-089e-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::create_directories(dir);
        subdivisionMatchesProducer();
        evaluatesPersistsAndStaysImmutable(dir);
        rejectsInvalidPackages();
        if (argc > 1) producerDocumentOpens(argv[1]);
        else std::cout << "producer fixture not given; skipped\n";
        largeScanRoundTrip(dir);
        contextGraphOnLargeScan();
        std::error_code ignored;
        std::filesystem::remove_all(dir, ignored);
        std::cout << "scan-mesh-089e: " << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "scan-mesh-089e failed after " << checks << " checks: " << error.what() << "\n";
        return 1;
    }
}
