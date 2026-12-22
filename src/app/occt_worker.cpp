#include "common.hpp"
#include "../native_mesh_wire_088a.hpp"
#include "ark/occt_source.hpp"
#include "ark/occt_modeling.hpp"
#include "ark/occt_sheet.hpp"
#include "ark/occt_solid.hpp"
#include "ark/occt_frame.hpp"
#include "ark/occt_electronics.hpp"
#include "ark/drawings.hpp"
#include <Standard_Failure.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <TopoDS.hxx>
#include <IGESControl_Controller.hxx>
#include <IGESControl_Writer.hxx>
#include <IGESControl_Reader.hxx>
#include <IFSelect_ReturnStatus.hxx>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifdef NONLS
#undef NONLS
#endif
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <winnls.h>
#include <stringapiset.h>
#endif
using namespace ark::occt;
#include "../occt/cad_import.inl"
namespace {
#ifdef _WIN32
// 084A: the audit below depends only on the loaded module list and its paths.
// This signature reads the same loader list without opening any file; any load
// or unload changes it and reruns the complete audit.
std::wstring loadedModuleSignature084A(){
    try{
        std::vector<HMODULE> modules(512);DWORD needed=0;
        for(int attempt=0;attempt<4;++attempt){
            if(!K32EnumProcessModules(GetCurrentProcess(),modules.data(),DWORD(modules.size()*sizeof(HMODULE)),&needed))return {};
            if(needed<=modules.size()*sizeof(HMODULE))break;modules.resize(needed/sizeof(HMODULE)+64);needed=0;
        }
        if(!needed||needed>modules.size()*sizeof(HMODULE))return {};modules.resize(needed/sizeof(HMODULE));
        std::wstring signature,name(32768,L'\0');
        for(HMODULE module:modules){
            const DWORD length=GetModuleFileNameW(module,name.data(),DWORD(name.size()));if(!length||length>=name.size())return {};
            signature+=std::to_wstring(reinterpret_cast<std::uintptr_t>(module));signature+=L'|';signature.append(name.data(),length);signature+=L'\n';
        }
        return signature;
    }catch(...){return {};}
}
#endif
bool nativeCacheProducerLocalAudit() noexcept{
#ifdef _WIN32
    try{
        std::wstring executable(32768,L'\0'),windowsDirectory(32768,L'\0');const DWORD executableLength=GetModuleFileNameW(nullptr,executable.data(),(DWORD)executable.size()),windowsLength=GetWindowsDirectoryW(windowsDirectory.data(),(UINT)windowsDirectory.size());
        if(!executableLength||executableLength>=executable.size()||!windowsLength||windowsLength>=windowsDirectory.size())return false;executable.resize(executableLength);windowsDirectory.resize(windowsLength);
        const auto producer=fs::canonical(fs::path(executable)).parent_path();const auto system=fs::canonical(fs::path(windowsDirectory)).wstring();
        HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPMODULE|TH32CS_SNAPMODULE32,GetCurrentProcessId());if(snapshot==INVALID_HANDLE_VALUE)return false;
        struct CloseSnapshot{HANDLE handle;~CloseSnapshot(){CloseHandle(handle);}} close{snapshot};MODULEENTRY32W entry{};entry.dwSize=sizeof(entry);if(!Module32FirstW(snapshot,&entry))return false;
        do{
            const auto module=fs::canonical(fs::path(entry.szExePath));const auto path=module.wstring();
            const bool windows=path.size()>system.size()&&(path[system.size()]==L'\\'||path[system.size()]==L'/')&&CompareStringOrdinal(path.c_str(),(int)system.size(),system.c_str(),(int)system.size(),TRUE)==CSTR_EQUAL;
            if(windows)continue;const auto directory=module.parent_path().wstring(),expected=producer.wstring();if(CompareStringOrdinal(directory.c_str(),-1,expected.c_str(),-1,TRUE)!=CSTR_EQUAL)return false;
        }while(Module32NextW(snapshot,&entry));return GetLastError()==ERROR_NO_MORE_FILES;
    }catch(...){return false;}
#else
    return false;
#endif
}
// A resident worker serves many requests with one module list. Only a passed
// audit is remembered, keyed by the exact list it examined; a failed or
// unverifiable audit is repeated on the next request, as before.
bool nativeCacheProducerLocal() noexcept{
#ifdef _WIN32
    static std::wstring verified;
    const auto before=loadedModuleSignature084A();
    if(!before.empty()&&before==verified)return true;
    const bool local=nativeCacheProducerLocalAudit();
    // The audit can load nothing itself; still require the same list after it.
    if(local&&!before.empty()&&loadedModuleSignature084A()==before)verified=before;
    return local;
#else
    return nativeCacheProducerLocalAudit();
#endif
}
}
int runWorker(const fs::path& requestPath,const fs::path& resultPath){
    NativeProfileRequest profile;
    try{
        V request;{NativeProfileScope read("request.read_parse");if(!arkjson::parse(readFile(requestPath),request)||request.t!=V::Obj)throw std::runtime_error("Invalid native worker request");}
        if(const auto* threads=request.find("native_threads")){if(threads->t!=V::Num||threads->num!=std::floor(threads->num)||threads->num<1||threads->num>64)throw std::runtime_error("Invalid native request thread budget");configureNativeThreadBudget((int)threads->num);}
        {const auto* advice=request.find("failure_advice");setFailureAdvice092(advice&&advice->t==V::Bool&&advice->b);}
        auto field=[&](const char* name)->const V&{auto p=request.find(name);if(!p)throw std::runtime_error(std::string("Missing native field: ")+name);return *p;};
        auto text=[&](const char* name){auto& p=field(name);if(p.t!=V::Str||p.str.empty())throw std::runtime_error(std::string("Invalid native string: ")+name);return p.str;};
        const bool negotiated = fs::is_regular_file(requestPath.parent_path()/ark::native_mesh_wire::negotiationFile);
        ark::native_mesh_wire::Channels displayChannels;
        auto* packed=negotiated?&displayChannels:nullptr;
        auto op=text("operation");V result;bool completedByProducer=false;std::string modelOperation;if(const auto* model=request.find("request"))if(const auto* selected=model->find("op");selected&&selected->t==V::Str)modelOperation=selected->str;profile.operation(op,modelOperation);
        {NativeProfileScope dispatch("dispatch");
        if(op=="import_tube")result=importSourceTubeNative(text("source_path"),text("cache_directory"));
        else if(op=="export_tube")result=exportSourceTubeNative(field("package"),text("path"));
        else if(op=="export_notch")result=exportNotchNative(field("plan"),text("path"));
        else if(op=="restore_native_result"){result=restoreNativeResult(field("resolved_request"),field("saved_result"),packed);completedByProducer=true;}
        else if(op=="model"){result=modelSurfaceNative(field("request"));completedByProducer=true;}
        else if(op=="model_boolean_sequence"){result=booleanSequenceNative(field("request"));completedByProducer=true;}
        else if(op=="model_sheet")result=modelSheetNative(field("request"));
        else if(op=="model_solid"){const auto& model=field("request");result=model.find("op")&&model.find("op")->asStr()=="imported_cad"?modelImportedCadNative(model):modelSolidWorkerResult(model,packed);completedByProducer=modelOperation!="tube_end_fit";}
        else if(op=="profile_regions")result=inspectProfileRegionsNative073(field("profile"));
        else if(op=="inspect_imported_cad")result=inspectImportedCadNative(request);
        else if(op=="inspect_cad")result=inspectCadNative(request);
        else if(op=="import_cad")result=importCadNative(request);
        else if(op=="cad_custody")result=cadCustodyNative(field("package"));
        else if(op=="import_component")result=importComponentNative(request);
        else if(op=="component_custody")result=componentCustodyNative(field("package"));
        else if(op=="model_frame")result=frameModelNative(field("request"));
        else if(op=="model_electronics")result=modelElectronicsNative(field("request"));
        else if(op=="reference_frame")result=referenceFrameNative(field("request"));
        else if(op=="clearance")result=clearanceNative(field("request"));
        else if(op=="point_distance")result=pointDistanceNative(field("request"));
        else if(op=="solid_centroid")result=solidCentroidNative(field("request"));
        else if(op=="measurement_pick")result=measurementPickNative(field("request"));
        else if(op=="geometry_query")result=geometryQueryNative(field("request"));
        else if(op=="project_reference")result=projectReferenceNative(field("request"));
        else if(op=="drawing_view")result=drawingViewNative(field("request"));
        else if(op=="drawing_dxf")result=drawingDxfNative(field("request"));
        else if(op=="import_sheet")result=importSheetNative(request);
        else if(op=="export_sheet")result=exportSheetNative(request);
        else if(op=="export_sheet_flat_dxf")result=exportSheetFlatDxfNative(request);
        else if(op=="step_inspect"){
            auto path=fs::u8path(text("path"));auto bytes=readFile(path);auto digest=sha256(bytes);auto shape=readStep(path);result=shapeReport(shape,false);result.set("source_sha256",V::makeStr(digest));result.set("units",V::makeStr("mm"));V bodies=V::makeArr();
            bool details=false;if(auto p=request.find("faces")){if(p->t!=V::Bool)throw std::runtime_error("faces must be boolean");details=p->b;}
            const char* names[]={"plane","cylinder","cone","sphere","torus","bezier","bspline","revolution","extrusion","offset","other"};auto solids=shapes(shape,TopAbs_SOLID);
            for(size_t i=0;i<solids.size();++i){auto record=shapeReport(solids[i],true);record.set("body_index",V::makeNum(i));V counts=V::makeObj(),faces=V::makeArr();size_t index=0;
                for(auto& item:shapes(solids[i],TopAbs_FACE)){auto face=TopoDS::Face(item);BRepAdaptor_Surface surface(face);int kind=(int)surface.GetType();std::string name=names[kind>=0&&kind<10?kind:10];auto count=counts.find(name.c_str());counts.set(name,V::makeNum(count?count->num+1:1));
                    if(details){V row=V::makeObj();row.set("face_index",V::makeNum(index));row.set("type",V::makeStr(name));row.set("area_mm2",V::makeNum(properties(face,'a')));V box=V::makeArr();for(auto n:bounds(face))box.arr.push_back(V::makeNum(n));row.set("bounds_mm",box);faces.arr.push_back(row);}++index;
                }record.set("surface_counts",counts);if(details)record.set("face_inventory",faces);bodies.arr.push_back(record);
            }result.set("bodies",bodies);if(sha256(readFile(path))!=digest)throw std::runtime_error("STEP changed during inspection");
        }
        else if(op=="display_tessellate"){
            const auto& requested=field("level");
            if(requested.t!=V::Num || (requested.num!=2 && requested.num!=4))throw std::runtime_error("Invalid display refinement level");
            result=V::makeObj();result.set("mesh",refinedDisplayMesh088(text("brep_base64"),static_cast<unsigned>(requested.num),packed));
        }
        else if(op=="kernel_info"){result=V::makeObj();result.set("kernel",V::makeStr("OCCT"));result.set("version",V::makeStr(kernelVersion()));result.set("language",V::makeStr("C++"));result.set("python_required",V::makeBool(false));result.set("native_threads",V::makeNum(nativeThreadBudget()));result.set("parallel_tessellation",V::makeBool(nativeThreadBudget()>1));result.set("exact_geometry_backend",V::makeStr("CPU OCCT"));}
        else if(op=="export_iges"){
            auto shape=readBrep(text("brep_base64"));auto path=fs::u8path(text("path")),pending=path;pending+=".pending.igs";
            if(!path.parent_path().empty())fs::create_directories(path.parent_path());
            IGESControl_Controller::Init();IGESControl_Writer writer("MM",1);
            if(!writer.AddShape(shape))throw std::runtime_error("IGES cannot represent this B-rep");
            writer.ComputeModel();auto bytes=pending.u8string();std::string name(bytes.begin(),bytes.end());
            if(!writer.Write(name.c_str()))throw std::runtime_error("IGES write failed");
            IGESControl_Reader reader;
            if(reader.ReadFile(name.c_str())!=IFSelect_RetDone||!reader.TransferRoots())throw std::runtime_error("IGES readback failed");
            auto returned=reader.OneShape();result=shapeReport(returned,false);
            auto before=bounds(shape),after=bounds(returned);double delta=0;
            for(size_t i=0;i<before.size();++i)delta=std::max(delta,std::abs(before[i]-after[i]));
            const double areaError=std::abs(properties(shape,'a')-properties(returned,'a'));
            if(delta>1e-4||areaError>std::max(1e-4,properties(shape,'a')*1e-6))throw std::runtime_error("IGES readback changed surface bounds or area");
            result.set("iges_roundtrip_bounds_error_mm",V::makeNum(delta));result.set("iges_roundtrip_area_error_mm2",V::makeNum(areaError));
            result.set("units",V::makeStr("mm"));result.set("authority",V::makeStr("exact_brep_exchange"));
            result.set("solid_topology_preserved",V::makeBool(shapes(shape,TopAbs_SOLID).size()==shapes(returned,TopAbs_SOLID).size()));
            result.set("path",V::makeStr(text("path")));replaceFile(pending,path);result.set("iges_sha256",V::makeStr(sha256(readFile(path))));
        }
        else if(op=="export_brep"){
            auto shape=readBrep(text("brep_base64"));auto path=fs::u8path(text("path")),pending=path;pending+=".pending.step";writeStep(shape,pending);auto returned=readStep(pending);
            bool solid=!shapes(shape,TopAbs_SOLID).empty();double error=solid?symmetricDifference(shape,returned):0,tol=std::max(1e-6,std::abs(properties(shape))*1e-8);
            auto before=bounds(shape),after=bounds(returned);double boundError=0;for(int i=0;i<6;++i)boundError=std::max(boundError,std::abs(before[i]-after[i]));double areaError=std::abs(properties(shape,'a')-properties(returned,'a'));
            if(error>tol||boundError>1e-6||areaError>std::max(1e-6,properties(shape,'a')*1e-8)||shapes(shape,TopAbs_SOLID).size()!=shapes(returned,TopAbs_SOLID).size())throw std::runtime_error("STEP roundtrip changed native geometry");
            result=shapeReport(returned,false);for(const auto& body:shapes(returned,TopAbs_SOLID))shapeReport(body,true);replaceFile(pending,path);result.set("step_roundtrip_difference_mm3",solid?V::makeNum(error):V{});result.set("step_roundtrip_area_error_mm2",V::makeNum(areaError));result.set("step_roundtrip_bounds_error_mm",V::makeNum(boundError));result.set("step_sha256",V::makeStr(sha256(readFile(path))));result.set("path",V::makeStr(text("path")));auto sidecar=path;sidecar.replace_extension(".validation.json");writeFile(sidecar,result.dump());
        }else throw std::runtime_error("Unknown native worker operation");}
        if(!completedByProducer){NativeProfileScope complete("worker.complete_selection");result=completeSelectionReferences(std::move(result));}
        if(const char* cache=std::getenv("ARK_NATIVE_RESULT_CACHE");!cache||std::string(cache)!="0"){NativeProfileScope provenance("worker.producer_local");result.set("native_cache_producer_local",V::makeBool(nativeCacheProducerLocal()));}
        std::string response;
        {
            NativeProfileScope encode("response.serialize");
            const bool direct = !displayChannels.positions.empty();
            if (!negotiated || !ark::native_mesh_wire::encode(result,response,direct?&displayChannels:nullptr)) response=result.dump();
        }{NativeProfileScope write("response.write");writeFile(resultPath,response);}profile.succeeded();return 0;
    }catch(const Standard_Failure& e){V error=V::makeObj();error.set("error",V::makeStr(e.GetMessageString()?e.GetMessageString():"OCCT failure"));writeFile(resultPath,error.dump());std::cerr<<error.dump()<<'\n';return 1;}
    catch(const std::exception& e){V error=V::makeObj();error.set("error",V::makeStr(e.what()));writeFile(resultPath,error.dump());std::cerr<<error.dump()<<'\n';return 1;}
}

#ifdef _WIN32
int wmain(int argc,wchar_t** argv){
    if(argc!=3)return 2;
    if(std::wstring(argv[1])==L"--server"){
        fs::path directory(argv[2]);auto prefix=L"Local\\"+directory.filename().wstring();
        HANDLE request=OpenEventW(SYNCHRONIZE,FALSE,(prefix+L"-request").c_str());
        HANDLE done=OpenEventW(EVENT_MODIFY_STATE,FALSE,(prefix+L"-done").c_str());
        if(!request||!done)return 3;
        while(WaitForSingleObject(request,30000)==WAIT_OBJECT_0){
            runWorker(directory/"request.json",directory/"result.json");
            if(!SetEvent(done))break;
        }
        CloseHandle(done);CloseHandle(request);return 0;
    }
    return runWorker(fs::path(argv[1]),fs::path(argv[2]));
}
#else
int main(int argc,char** argv){if(argc!=3)return 2;return runWorker(fs::u8path(argv[1]),fs::u8path(argv[2]));}
#endif
