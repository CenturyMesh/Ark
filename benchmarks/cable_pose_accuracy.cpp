#include "cable_surface_samples.hpp"
#include "ark/agent.hpp"
#include "ark/assembly.hpp"
#include "ark/motion_cables.hpp"
#include "ark/serialize.hpp"
#include <chrono>
#include <filesystem>
#include <iostream>

namespace {
using namespace ark;
using V=arkjson::Value;
using Clock=std::chrono::steady_clock;
double elapsed(Clock::time_point t){return std::chrono::duration<double,std::milli>(Clock::now()-t).count();}
u64 identifier(const std::string& value){
    if(value.empty()||value.find_first_not_of("0123456789")!=std::string::npos)throw std::invalid_argument("id");
    const auto id=std::stoull(value);if(!id)throw std::invalid_argument("id");return id;
}
int run(const std::vector<std::string>& args){
    if(args.size()<5||args.size()>6){
        std::cerr<<"Usage: ark-cable-pose-accuracy <copy.ark> <driver-id> <mate-id> <delta> [rotate|translate]\n";return 2;
    }
    const char* stage="arguments";
    try{
        const u64 driver=identifier(args[2]),mate=identifier(args[3]);
        size_t used=0;const double requested=std::stod(args[4],&used);
        if(used!=args[4].size()||!std::isfinite(requested))throw std::invalid_argument("delta");
        const auto mode=args.size()==6?args[5]:"rotate";
        if(mode!="rotate"&&mode!="translate")throw std::invalid_argument("mode");
        stage="load";AgentSession session;session.suppressFailureCapture();session.suppressIterationHistory();
        V load=V::makeObj();load.set("path",V::makeStr(args[1]));load.set("expected_revision",V::makeNum(0));
        auto loaded=session.call("doc_load",load);if(loaded.find("isError")->b)throw std::runtime_error("load");
        auto& doc=session.document;const auto revision=session.revision;const auto source=documentToJson(doc);
        stage="joint";AssemblyManipulationProgram program;std::string reason;
        if(!buildAssemblyManipulation(doc,program,reason))throw std::runtime_error("assembly");
        AssemblyManipulationPath path(program,driver,mate,mode);AssemblyManipulationPreview preview;
        if(!path.previewPose(requested,preview,reason))throw std::runtime_error("pose");
        if(preview.placements.size()!=program.baseline.size())throw std::runtime_error("changed occurrence census");
        std::set<u64> moving;
        for(size_t i=0;i<preview.placements.size();++i){
            const auto& a=preview.placements[i],&b=program.baseline[i];
            if(a.node!=b.node||a.copy!=b.copy||a.feature!=b.feature)throw std::runtime_error("changed occurrence order");
            for(size_t k=0;k<16;++k)if(std::abs(a.world.m[k]-b.world.m[k])>1e-9){moving.insert(a.node);break;}
        }
        stage="native_cables";const auto start=Clock::now();const auto precise=previewMovedCables(doc,preview.placements,moving);
        V report=V::makeObj(),rows=V::makeArr();report.set("native_ms",V::makeNum(elapsed(start)));
        report.set("driver",V::makeNum(static_cast<double>(driver)));report.set("mate",V::makeNum(static_cast<double>(mate)));
        report.set("mode",V::makeStr(mode));report.set("requested_delta",V::makeNum(requested));report.set("solved_delta",V::makeNum(preview.delta));
        size_t measured=0;double squared=0,worst=0;size_t totalSamples=0;
        for(const auto& [id,exact]:precise){
            stage="rest_mesh";const auto body=std::find_if(doc.evalBodies.begin(),doc.evalBodies.end(),[&](const Body& b){return b.id==id;});
            if(body==doc.evalBodies.end()||!body->baked)throw std::runtime_error("missing rest body");
            V row=V::makeObj();row.set("feature",V::makeNum(static_cast<double>(id)));row.set("exact_triangles",V::makeNum(static_cast<double>(exact.triCount())));
            auto t=Clock::now();const auto skin=bindMotionCableDeformation(doc,id,*body->baked,program.baseline,reason);
            row.set("bind_ms",V::makeNum(elapsed(t)));
            if(!skin){row.set("status",V::makeStr("native_required"));rows.arr.push_back(std::move(row));continue;}
            stage="visual_pose";Mesh draft;t=Clock::now();
            if(!sampleMotionCableDeformation(*skin,preview.placements,draft))throw std::runtime_error("rejected visual pose");
            row.set("sample_ms",V::makeNum(elapsed(t)));row.set("visual_vertices",V::makeNum(static_cast<double>(draft.vertCount())));
            stage="surface_sampling";const auto distances=benchmark::compareCableSurfaceSamples(draft,exact);
            row.set("status",V::makeStr("compared"));row.set("samples",V::makeNum(static_cast<double>(distances.samples)));
            row.set("rms_mm",V::makeNum(distances.rmsMm));row.set("max_mm",V::makeNum(distances.maximumMm));
            totalSamples+=distances.samples;squared+=distances.rmsMm*distances.rmsMm*distances.samples;worst=std::max(worst,distances.maximumMm);
            ++measured;rows.arr.push_back(std::move(row));
        }
        stage="source_parity";if(source!=documentToJson(doc)||session.revision!=revision)throw std::runtime_error("source changed");
        report.set("source_preserved",V::makeBool(true));report.set("cables",std::move(rows));report.set("compared",V::makeNum(static_cast<double>(measured)));
        report.set("samples",V::makeNum(static_cast<double>(totalSamples)));
        if(totalSamples){report.set("rms_mm",V::makeNum(std::sqrt(squared/totalSamples)));report.set("max_mm",V::makeNum(worst));}
        report.set("scope",V::makeStr("Sampled displayed vertices to the native swept surface mesh; one pose, no authoring or file write"));
        std::cout<<report.dump()<<'\n';return 0;
    }catch(const std::exception&){std::cerr<<"Cable pose comparison failed during "<<stage<<"\n";return 1;}
}
}
#ifdef _WIN32
int wmain(int argc,wchar_t** argv){
    std::vector<std::string> args;for(int i=0;i<argc;++i){const auto bytes=std::filesystem::path(argv[i]).u8string();args.emplace_back(bytes.begin(),bytes.end());}
    return run(args);
}
#else
int main(int argc,char** argv){return run(std::vector<std::string>(argv,argv+argc));}
#endif
