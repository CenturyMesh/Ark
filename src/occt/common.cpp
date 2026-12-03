#include "common.hpp"
#include "../native_mesh_wire_088a.hpp"
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <BRepTools.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepAlgoAPI_Check.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepBndLib.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepGProp.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <OSD_ThreadPool.hxx>
#include <thread>
#include <cstdlib>
#include <Bnd_Box.hxx>
#include <GProp_GProps.hxx>
#include <STEPControl_Reader.hxx>
#include <STEPControl_Writer.hxx>
#include <IFSelect_ReturnStatus.hxx>
#include <Standard_Version.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Vertex.hxx>
#include <TopExp_Explorer.hxx>
#include <TopExp.hxx>
#include <NCollection_IndexedDataMap.hxx>
#include <NCollection_IndexedMap.hxx>
#include <NCollection_List.hxx>
#include <TopTools_ShapeMapHasher.hxx>
#include <TopLoc_Location.hxx>
#include <Poly_Triangulation.hxx>
#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepAdaptor_Curve2d.hxx>
#include <GCPnts_QuasiUniformDeflection.hxx>
#include <GeomAbs_CurveType.hxx>
#include <NCollection_Array1.hxx>
#include <Precision.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <gp_Pnt2d.hxx>
#include <gp_Vec2d.hxx>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <vector>
#include <cstdint>
#include <algorithm>
#include <limits>
#include <memory>
#include <set>
#include <map>
#include <chrono>
#include <atomic>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace ark::occt {
namespace {
struct NativePhaseTiming {std::uint64_t calls=0,inclusive=0,self=0;};
struct NativeRequestTiming {fs::path directory;std::string operation="unparsed",modelOperation="none";bool success=false;std::uint64_t start=0;std::map<std::string,NativePhaseTiming> phases;};
thread_local NativeRequestTiming* activeNativeProfile=nullptr;
thread_local NativeProfileScope* activeNativeScope=nullptr;
std::uint64_t nativeProfileClock() noexcept{return (std::uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();}
std::string profileOperation(const std::string& value){
    static const std::set<std::string> known{"model","model_solid","profile_regions","model_boolean_sequence","model_sheet","model_frame","model_electronics","reference_frame","geometry_query","point_distance","solid_centroid","measurement_pick","clearance","kernel_info","import_tube","export_tube","export_notch","import_cad","inspect_cad","inspect_imported_cad","cad_custody","import_component","component_custody","project_reference","drawing_view","drawing_dxf","import_sheet","export_sheet","export_sheet_flat_dxf","step_inspect","export_iges","export_brep","box","cylinder","sphere","cone","torus","round_tube","rect_tube","extrude","union","cut","common","hole","holes_orchestrator","fillet","chamfer","draft","linear_pattern","circular_pattern","mirror","shell","transform","split_plane","split_line","split_surface","split_tool","offset","vertex_pull","tube_end_fit","imported_brep","imported_cad","vent","wood","rib","gusset","boss","mount_pad","screw_support","nut_seat","lid_lip","lid_groove","curve_pattern","hole_pattern","loft","sweep","surface_fill","bspline_surface","thicken","sew","surface_edit","trim","untrim","extend"};
    return value=="restore_native_result"?value:known.count(value)?value:"other";
}
}
NativeProfileRequest::NativeProfileRequest() noexcept{
    if(activeNativeProfile)return;
    try{const char* directory=std::getenv("ARK_NATIVE_PROFILE_DIRECTORY");if(!directory||!*directory)return;auto* state=new NativeRequestTiming;try{state->directory=fs::u8path(directory);state->start=nativeProfileClock();}catch(...){delete state;throw;}state_=state;activeNativeProfile=state;}catch(...){}
}
NativeProfileRequest::~NativeProfileRequest() noexcept{
    auto* state=static_cast<NativeRequestTiming*>(state_);if(!state)return;
    const auto elapsed=nativeProfileClock()-state->start;activeNativeProfile=nullptr;activeNativeScope=nullptr;
    try{static std::atomic<std::uint64_t> serial{0};V trace=V::makeObj(),rows=V::makeArr();trace.set("schema",V::makeStr("ark-native-request-timing-1"));trace.set("operation",V::makeStr(state->operation));trace.set("model_operation",V::makeStr(state->modelOperation));trace.set("success",V::makeBool(state->success));trace.set("elapsed_ms",V::makeNum(elapsed/1e6));
        for(const auto& [name,time]:state->phases){V row=V::makeObj();row.set("phase",V::makeStr(name));row.set("calls",V::makeNum((double)time.calls));row.set("inclusive_ms",V::makeNum(time.inclusive/1e6));row.set("self_ms",V::makeNum(time.self/1e6));rows.arr.push_back(std::move(row));}trace.set("phases",std::move(rows));
        writeFile(state->directory/("request-"+std::to_string(state->start)+"-"+std::to_string(++serial)+".json"),trace.dump());
    }catch(...){}delete state;
}
void NativeProfileRequest::operation(const std::string& worker,const std::string& model) noexcept{auto* state=static_cast<NativeRequestTiming*>(state_);if(!state)return;try{state->operation=profileOperation(worker);state->modelOperation=model.empty()?"none":profileOperation(model);}catch(...){} }
void NativeProfileRequest::succeeded() noexcept{if(auto* state=static_cast<NativeRequestTiming*>(state_))state->success=true;}
NativeProfileScope::NativeProfileScope(const char* phase) noexcept{if(!activeNativeProfile)return;name_=phase;parent_=activeNativeScope;start_=nativeProfileClock();activeNativeScope=this;}
NativeProfileScope::~NativeProfileScope() noexcept{if(!name_)return;const auto elapsed=nativeProfileClock()-start_;activeNativeScope=parent_;if(parent_)parent_->children_+=elapsed;if(activeNativeProfile)try{auto& timing=activeNativeProfile->phases[name_];++timing.calls;timing.inclusive+=elapsed;timing.self+=elapsed-std::min(elapsed,children_);}catch(...){} }
std::string readFile(const fs::path& path){
    std::ifstream file(path,std::ios::binary);if(!file)throw std::runtime_error("Cannot read native geometry file");
    file.seekg(0,std::ios::end);auto length=file.tellg();if(length<0||length>256*1024*1024)throw std::runtime_error("Native geometry file exceeds 256 MiB");file.seekg(0);
    std::string bytes(static_cast<size_t>(length),'\0');
    if((length && !file.read(bytes.data(),static_cast<std::streamsize>(length))) ||
       file.peek()!=std::char_traits<char>::eof())
        throw std::runtime_error("Native geometry file changed during read");
    return bytes;
}
void writeFile(const fs::path& path,const std::string& bytes){
    if(!path.parent_path().empty())fs::create_directories(path.parent_path());
    std::ofstream file(path,std::ios::binary|std::ios::trunc);file.write(bytes.data(),(std::streamsize)bytes.size());file.flush();if(!file)throw std::runtime_error("Cannot write native geometry file");
}
void replaceFile(const fs::path& staged,const fs::path& destination){
#ifdef _WIN32
    if(!MoveFileExW(staged.c_str(),destination.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))throw std::runtime_error("Cannot publish native file atomically");
#else
    fs::rename(staged,destination);
#endif
}
std::string sha256(const std::string& bytes){
    static constexpr uint32_t k[]={0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    uint32_t h[]={0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    auto rr=[](uint32_t x,int n){return (x>>n)|(x<<(32-n));};
    std::vector<unsigned char> data(bytes.begin(),bytes.end());uint64_t bits=(uint64_t)data.size()*8;data.push_back(0x80);while(data.size()%64!=56)data.push_back(0);for(int i=7;i>=0;--i)data.push_back((unsigned char)(bits>>(i*8)));
    for(size_t offset=0;offset<data.size();offset+=64){uint32_t w[64];for(int i=0;i<16;++i)w[i]=(uint32_t(data[offset+i*4])<<24)|(uint32_t(data[offset+i*4+1])<<16)|(uint32_t(data[offset+i*4+2])<<8)|data[offset+i*4+3];
        for(int i=16;i<64;++i){uint32_t a=w[i-15],b=w[i-2];w[i]=w[i-16]+(rr(a,7)^rr(a,18)^(a>>3))+w[i-7]+(rr(b,17)^rr(b,19)^(b>>10));}
        uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],q=h[7];
        for(int i=0;i<64;++i){uint32_t t1=q+(rr(e,6)^rr(e,11)^rr(e,25))+((e&f)^((~e)&g))+k[i]+w[i],t2=(rr(a,2)^rr(a,13)^rr(a,22))+((a&b)^(a&c)^(b&c));q=g;g=f;f=e;e=d+t1;d=c;c=b;b=a;a=t1+t2;}
        h[0]+=a;h[1]+=b;h[2]+=c;h[3]+=d;h[4]+=e;h[5]+=f;h[6]+=g;h[7]+=q;
    }
    const char* hex="0123456789abcdef";std::string out;for(auto word:h)for(int shift=28;shift>=0;shift-=4)out+=hex[(word>>shift)&15];return out;
}
std::string base64Encode(const std::string& bytes){
    const char* table="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";std::string out;out.reserve((bytes.size()+2)/3*4);
    for(size_t i=0;i<bytes.size();i+=3){uint32_t n=uint32_t((unsigned char)bytes[i])<<16;if(i+1<bytes.size())n|=uint32_t((unsigned char)bytes[i+1])<<8;if(i+2<bytes.size())n|=(unsigned char)bytes[i+2];out+=table[(n>>18)&63];out+=table[(n>>12)&63];out+=i+1<bytes.size()?table[(n>>6)&63]:'=';out+=i+2<bytes.size()?table[n&63]:'=';}return out;
}
std::string base64Decode(const std::string& text){
    if(text.size()%4||text.size()>256*1024*1024)throw std::runtime_error("Invalid base64 geometry size");
    auto digit=[](char c)->int{if(c>='A'&&c<='Z')return c-'A';if(c>='a'&&c<='z')return c-'a'+26;if(c>='0'&&c<='9')return c-'0'+52;if(c=='+')return 62;if(c=='/')return 63;return -1;};
    std::string out;out.reserve(text.size()/4*3);
    for(size_t i=0;i<text.size();i+=4){int a=digit(text[i]),b=digit(text[i+1]),c=text[i+2]=='='?0:digit(text[i+2]),d=text[i+3]=='='?0:digit(text[i+3]);bool p=text[i+2]=='=',q=text[i+3]=='=';
        if(a<0||b<0||c<0||d<0||(p&&!q)||((p||q)&&i+4!=text.size())||(p&&(b&15))||(!p&&q&&(c&3)))throw std::runtime_error("Invalid base64 geometry encoding");
        uint32_t n=(a<<18)|(b<<12)|(c<<6)|d;out+=char(n>>16);if(!p)out+=char(n>>8);if(!q)out+=char(n);
    }return out;
}
TopoDS_Shape readStep(const fs::path& path){
    STEPControl_Reader reader;auto u8=path.u8string();std::string name(u8.begin(),u8.end());
    if(reader.ReadFile(name.c_str())!=IFSelect_RetDone)throw std::runtime_error("STEP read failed");reader.SetSystemLengthUnit(1.0);
    if(!reader.TransferRoots())throw std::runtime_error("STEP transfer failed");auto shape=reader.OneShape();
    if(shape.IsNull()||!BRepCheck_Analyzer(shape).IsValid())throw std::runtime_error("Invalid STEP B-rep");return shape;
}
void writeStep(const TopoDS_Shape& shape,const fs::path& path){
    if(!path.parent_path().empty())fs::create_directories(path.parent_path());auto u8=path.u8string();std::string name(u8.begin(),u8.end());STEPControl_Writer writer;
    if(writer.Transfer(shape,STEPControl_AsIs)!=IFSelect_RetDone||writer.Write(name.c_str())!=IFSelect_RetDone)throw std::runtime_error("STEP write failed");
}
namespace {
enum class VolumeMethod { AnalyticGauss, PolynomialTrimGauss, RationalSurfaceKronrod };
VolumeMethod volumeMethod(const TopoDS_Shape& shape){
    bool rational=false,polynomialTrim=false,freeformSurface=false;
    for(const auto& item:shapes(shape,TopAbs_EDGE)){
        if(BRep_Tool::Degenerated(TopoDS::Edge(item)))continue;
        BRepAdaptor_Curve curve(TopoDS::Edge(item));
        if(curve.GetType()==GeomAbs_BSplineCurve||curve.GetType()==GeomAbs_BezierCurve){polynomialTrim=true;rational|=curve.IsRational();}
    }
    for(const auto& item:shapes(shape,TopAbs_FACE)){
        auto face=TopoDS::Face(item);BRepAdaptor_Surface surface(face);
        freeformSurface|=surface.GetType()==GeomAbs_BSplineSurface||surface.GetType()==GeomAbs_BezierSurface;
        for(const auto& edge:shapes(face,TopAbs_EDGE)){
            if(BRep_Tool::Degenerated(TopoDS::Edge(edge)))continue;
            BRepAdaptor_Curve2d curve(TopoDS::Edge(edge),face);
            if(curve.GetType()==GeomAbs_BSplineCurve||curve.GetType()==GeomAbs_BezierCurve){polynomialTrim=true;rational|=curve.IsRational();}
        }
    }
    if(rational||freeformSurface)return VolumeMethod::RationalSurfaceKronrod;
    return polynomialTrim?VolumeMethod::PolynomialTrimGauss:VolumeMethod::AnalyticGauss;
}
}
const char* volumeIntegrationMethod(const TopoDS_Shape& shape){
    switch(volumeMethod(shape)){case VolumeMethod::AnalyticGauss:return "analytic_gauss";case VolumeMethod::PolynomialTrimGauss:return "adaptive_gauss_polynomial_trim";default:return "gauss_kronrod_rational_or_freeform";}
}
namespace {
// Exact numeric integration is pure in the serialized B-rep. OCCT algorithms
// may share/mutate TShapes, so pointer identity is deliberately insufficient.
// Keep only small successful results; every lookup hashes the current complete
// geometry (without disposable triangulation), including placements/tolerances.
struct IntegratedPropertyCache077 {
    struct Entry {GProp_GProps properties;uint64_t used;};
    std::map<std::string,Entry> entries;uint64_t clock=0;
    static IntegratedPropertyCache077& get(){static thread_local IntegratedPropertyCache077 cache;return cache;}
    static std::string key(const TopoDS_Shape& shape,bool centroid,bool inertia) noexcept {try{
        if(const char* disabled=std::getenv("ARK_NATIVE_PROPERTY_CACHE");disabled&&std::string(disabled)=="0")return {};
        NativeProfileScope timing("volume.memo_identity");std::ostringstream bytes;BRepTools::Write(shape,bytes,false,false,TopTools_FormatVersion_CURRENT);
        return std::string(centroid?"c":"v")+(inertia?"i":"n")+sha256(bytes.str());
    }catch(...){return {};}}
    static bool lookup(const std::string& key,GProp_GProps& props){if(key.empty())return false;auto& cache=get();const auto found=cache.entries.find(key);if(found==cache.entries.end())return false;props=found->second.properties;found->second.used=++cache.clock;NativeProfileScope reused("volume.memo_reuse");return true;}
    static void store(const std::string& key,const GProp_GProps& props) noexcept {try{if(key.empty()||!std::isfinite(props.Mass()))return;auto& cache=get();if(cache.entries.size()>=128){auto oldest=std::min_element(cache.entries.begin(),cache.entries.end(),[](const auto& a,const auto& b){return a.second.used<b.second.used;});cache.entries.erase(oldest);}cache.entries.insert_or_assign(key,Entry{props,++cache.clock});}catch(...){/* Optional retention cannot reject valid integration. */}}
};
void integrateVolume(const TopoDS_Shape& shape,GProp_GProps& props,bool centroid,bool inertia){
    NativeProfileScope profile("volumeProperties");
    double error=0;
    VolumeMethod method;{NativeProfileScope classify("volume.classify");method=volumeMethod(shape);}
    const auto memoKey=method==VolumeMethod::AnalyticGauss?std::string():IntegratedPropertyCache077::key(shape,centroid,inertia);
    if(IntegratedPropertyCache077::lookup(memoKey,props))return;
    NativeProfileScope integrate("volume.integrate");switch(method){
        // Exact analytic surfaces and trims retain the original bounded Gauss rule.
        // GK moment refinement around their zero terms can take seconds per tube.
        case VolumeMethod::AnalyticGauss:BRepGProp::VolumeProperties(shape,props,false,false,false);break;
        // Polynomial trimming of analytic surfaces needs adaptive integration,
        // but not the expensive rational/freeform moment algorithm.
        case VolumeMethod::PolynomialTrimGauss:error=BRepGProp::VolumeProperties(shape,props,1e-12,false,false);break;
        case VolumeMethod::RationalSurfaceKronrod:{
            // GK refines every requested moment to a 1e-10 relative error; on a
            // symmetric revolved conic that alone exceeds the worker time limit.
            // The bounded Gauss rule is accepted only when its volume matches the
            // GK volume (cheap without moments) to 1e-9; trimmed freeform bodies
            // miss that by far more and keep the full GK integration.
            if(centroid||inertia){
                GProp_GProps reference;const double referenceError=BRepGProp::VolumePropertiesGK(shape,reference,1e-10,false,true,false,false,false);
                if(referenceError>=0&&std::isfinite(referenceError)&&reference.Mass()>0){
                    GProp_GProps bounded;BRepGProp::VolumeProperties(shape,bounded,false,false,false);
                    if(std::isfinite(bounded.Mass())&&std::abs(bounded.Mass()-reference.Mass())<=1e-9*reference.Mass()){props=bounded;IntegratedPropertyCache077::store(memoKey,props);return;}
                }
            }
            error=BRepGProp::VolumePropertiesGK(shape,props,1e-10,false,true,centroid||inertia,inertia,false);break;
        }
    }
    if(error<0||!std::isfinite(error))throw std::runtime_error("Exact volume integration failed");
    IntegratedPropertyCache077::store(memoKey,props);
}
}
void volumeProperties(const TopoDS_Shape& shape,GProp_GProps& props,bool moments){integrateVolume(shape,props,moments,moments);}
void volumeCentroidProperties(const TopoDS_Shape& shape,GProp_GProps& props){integrateVolume(shape,props,true,false);}

namespace {
#include "face_area_quadrature.inl"
constexpr double kAreaRelativePrecision=1e-10;
}
// A missed BRepGProp estimate says nothing about the other faces either: it
// omits the inner integral everywhere, and fixed Gauss on elementary faces has
// none. Every face is integrated again and the unchanged requirement is checked
// against the summed error estimates of these integrals.
double piecewiseArea(const TopoDS_Shape& shape){
    NativeProfileScope profile("area.piecewise");
    constexpr long long faceEvaluations=8000000,shapeEvaluations=32000000,perFace=250000; // Deterministic work limits.
    std::vector<double> scales;double scale=0,total=0,error=0;
    for(TopExp_Explorer face(shape,TopAbs_FACE);face.More();face.Next()){GProp_GProps rough;BRepGProp::SurfaceProperties(face.Current(),rough);scales.push_back(std::abs(rough.Mass()));scale+=scales.back();}
    long long available=shapeEvaluations+perFace*(long long)scales.size();size_t index=0;
    for(TopExp_Explorer face(shape,TopAbs_FACE);face.More()&&available>0&&std::isfinite(error);face.Next(),++index){
        // Aim well inside the requirement so that its outcome does not depend
        // on the compiler's rounding.
        const double target=.1*kAreaRelativePrecision*(scales[index]+.1*scale/scales.size());
        long long remaining=std::min(available,faceEvaluations);const long long granted=remaining;
        const auto area=facearea::Integrator(TopoDS::Face(face.Current()),remaining).area(target);
        available-=granted-remaining;total+=area.value;error+=area.error;
    }
    if(index!=scales.size()||!std::isfinite(total)||!std::isfinite(error)||error>kAreaRelativePrecision*std::abs(total))throw std::runtime_error("Exact surface area integration did not meet its relative precision");
    return total;
}
double properties(const TopoDS_Shape& shape,char kind){
    NativeProfileScope profile(kind=='a'?"areaProperties":kind=='l'?"lengthProperties":"volumeScalar");GProp_GProps props;if(shape.IsNull())return 0;
    if(kind=='a'){
        // Select quadrature per face. One spline face must not send every
        // elementary face through adaptive integration (including planar trims
        // whose near-zero moment terms can exhaust that integrator).
        double absoluteError=0;
        for(TopExp_Explorer face(shape,TopAbs_FACE);face.More();face.Next()){
            const auto type=BRepAdaptor_Surface(TopoDS::Face(face.Current())).GetType();
            GProp_GProps part;
            if(type==GeomAbs_Plane||type==GeomAbs_Cylinder||type==GeomAbs_Cone||type==GeomAbs_Sphere||type==GeomAbs_Torus)BRepGProp::SurfaceProperties(face.Current(),part);
            else {const double error=BRepGProp::SurfaceProperties(face.Current(),part,1e-14,false);if(!std::isfinite(error)||error<0||!std::isfinite(part.Mass()))throw std::runtime_error("Exact surface area integration failed");absoluteError+=error*std::abs(part.Mass());}
            props.Add(part);
        }
        // OCCT returns the maximum FACE-relative estimate, not the relative
        // error of the summed area. Accumulate absolute errors before applying
        // the unchanged 1e-10 precision requirement to this shape's area.
        if(!std::isfinite(absoluteError)||absoluteError>kAreaRelativePrecision*std::abs(props.Mass()))return piecewiseArea(shape);
    }else if(kind=='l')BRepGProp::LinearProperties(shape,props);else volumeProperties(shape,props,false);return props.Mass();
}
std::vector<TopoDS_Shape> shapes(const TopoDS_Shape& shape,TopAbs_ShapeEnum kind){std::vector<TopoDS_Shape> out;for(TopExp_Explorer ex(shape,kind);ex.More();ex.Next())out.push_back(ex.Current());return out;}
std::array<double,6> bounds(const TopoDS_Shape& shape){NativeProfileScope profile("bounds");Bnd_Box box;BRepBndLib::AddOptimal(shape,box,false,false);if(box.IsVoid())throw std::runtime_error("Empty native shape bounds");std::array<double,6> b;box.Get(b[0],b[1],b[2],b[3],b[4],b[5]);return b;}
template<class Op>TopoDS_Shape booleanOp(const TopoDS_Shape& a,const TopoDS_Shape& b){NativeProfileScope profile("boolean.single_build");Op op(a,b);if(!op.IsDone()||op.HasErrors())throw std::runtime_error("Native Boolean operation failed");return op.Shape();}
TopoDS_Shape cut(const TopoDS_Shape& a,const TopoDS_Shape& b){return booleanOp<BRepAlgoAPI_Cut>(a,b);}
TopoDS_Shape common(const TopoDS_Shape& a,const TopoDS_Shape& b){return booleanOp<BRepAlgoAPI_Common>(a,b);}
TopoDS_Shape fuse(const TopoDS_Shape& a,const TopoDS_Shape& b){return booleanOp<BRepAlgoAPI_Fuse>(a,b);}
TopoDS_Shape compound(const std::vector<TopoDS_Shape>& parts){BRep_Builder b;TopoDS_Compound out;b.MakeCompound(out);for(auto& p:parts)b.Add(out,p);return out;}
TopoDS_Shape transformed(const TopoDS_Shape& s,const gp_Trsf& t){BRepBuilderAPI_Transform op(s,t,true);if(!op.IsDone())throw std::runtime_error("Native shape transform failed");return op.Shape();}
V vec(const gp_XYZ& p){V out=V::makeArr();for(double n:{p.X(),p.Y(),p.Z()})out.arr.push_back(V::makeNum(n));return out;}
V matrix(const gp_Trsf& t){V out=V::makeArr();for(int c=1;c<=4;++c)for(int r=1;r<=4;++r)out.arr.push_back(V::makeNum(r<=3?t.Value(r,c):(c==4?1:0)));return out;}
namespace {int requestThreadBudget=0;}
int nativeThreadBudget(){
    static const int budget=[](){
        int threads=std::max(1,std::min(8,(int)std::thread::hardware_concurrency()));
        if(const char* requested=std::getenv("ARK_NATIVE_THREADS")){
            char* end=nullptr;long value=std::strtol(requested,&end,10);
            if(end!=requested&&!*end&&value>=1&&value<=64)threads=(int)value;
        }
        const auto& pool=OSD_ThreadPool::DefaultPool(threads);
        threads=std::min(threads,pool->NbThreads());pool->SetNbDefaultThreadsToLaunch(threads);return threads;
    }();return requestThreadBudget?requestThreadBudget:budget;
}
void configureNativeThreadBudget(int threads){
    if(threads<1||threads>64)throw std::runtime_error("Native request thread budget must be 1..64");
    (void)nativeThreadBudget();const auto& pool=OSD_ThreadPool::DefaultPool();
    if(pool->IsInUse())throw std::runtime_error("Cannot change native thread allowance during an active job");
    if(pool->NbThreads()<threads)pool->Init(threads);
    pool->SetNbDefaultThreadsToLaunch(threads);requestThreadBudget=threads;
}
namespace {
// Rendering metadata only. The full, ordered edge polylines remain authoritative
// for picking and semantic index bindings. Unknown regularity stays visible.
bool visibleNativeEdge(const TopoDS_Edge& edge,const NCollection_IndexedDataMap<TopoDS_Shape,NCollection_List<TopoDS_Shape>,TopTools_ShapeMapHasher>& owners){
    if(BRep_Tool::Degenerated(edge))return false; // Existing empty preview edge.
    if(!owners.Contains(edge))return true; // Standalone curve/wire.
    const auto& faces=owners.FindFromKey(edge);
    if(faces.Extent()!=2)return true; // Free boundaries and non-manifold uses.
    const auto first=TopoDS::Face(faces.First());const auto second=TopoDS::Face(faces.Last());
    if(first.IsSame(second)){
        if(!BRep_Tool::IsClosed(edge,first))return true;
        // Two p-curves prove a parametric seam, but not necessarily smoothness
        // for a C0 freeform surface. Analytic periodic surfaces are smooth away
        // from their already-degenerate poles/apex; other seams need regularity.
        const auto type=BRepAdaptor_Surface(first).GetType();
        if(type==GeomAbs_Cylinder||type==GeomAbs_Cone||type==GeomAbs_Sphere||type==GeomAbs_Torus)return false;
    }
    return !BRep_Tool::HasContinuity(edge,first,second)||BRep_Tool::Continuity(edge,first,second)<GeomAbs_G1;
}
}
V edgeVisibility(const TopoDS_Shape& shape){
    V visible=V::makeArr();NCollection_IndexedDataMap<TopoDS_Shape,NCollection_List<TopoDS_Shape>,TopTools_ShapeMapHasher> owners;
    TopExp::MapShapesAndAncestors(shape,TopAbs_EDGE,TopAbs_FACE,owners);
    for(const auto& item:shapes(shape,TopAbs_EDGE))visible.arr.push_back(V::makeBool(visibleNativeEdge(TopoDS::Edge(item),owners)));
    return visible;
}
static V tessellateMeshChannels(const TopoDS_Shape& s,double deflection,double angle,size_t maxVertices,size_t maxTriangles,bool includeTopology,ark::native_mesh_wire::Channels* packed=nullptr){
    NativeProfileScope profile("meshData");{NativeProfileScope tessellate("mesh.tessellate");BRepMesh_IncrementalMesh mesher(s,deflection,false,angle,nativeThreadBudget()>1);if(!mesher.IsDone())throw std::runtime_error("Native preview tessellation failed");}NativeProfileScope pack("mesh.pack");V pos=V::makeArr(),idx=V::makeArr(),spans=V::makeArr(),edges=V::makeArr();
    const auto faces=shapes(s,TopAbs_FACE);
    size_t vertices=0,triangles=0;
    for(const auto& item:faces){
        TopLoc_Location loc;
        const auto mesh=BRep_Tool::Triangulation(TopoDS::Face(item),loc);
        if(mesh.IsNull())throw std::runtime_error("Native face has no triangulation");
        if(static_cast<size_t>(mesh->NbNodes())>maxVertices-vertices || static_cast<size_t>(mesh->NbTriangles())>maxTriangles-triangles)
            throw std::runtime_error("Native preview exceeds mesh size limit");
        vertices+=mesh->NbNodes();triangles+=mesh->NbTriangles();
    }
    if(!vertices||!triangles||3*(vertices+triangles)<ark::native_mesh_wire::minimumScalars)packed=nullptr;
    if(packed){packed->positions.reserve(vertices*3);packed->indices.reserve(triangles*3);}
    else{pos.arr.reserve(vertices*3);idx.arr.reserve(triangles*3);}
    if(includeTopology)spans.arr.reserve(faces.size());
    size_t base=0,start=0;
    for(const auto& item:faces){
        const auto face=TopoDS::Face(item);TopLoc_Location loc;
        const auto tri=BRep_Tool::Triangulation(face,loc);
        for(int i=1;i<=tri->NbNodes();++i){
            const auto point=tri->Node(i).Transformed(loc.Transformation());
            for(double value:{point.X(),point.Y(),point.Z()}){
                const double coordinate=std::round(value*1e8)/1e8;
                if(packed)packed->positions.push_back(coordinate);
                else pos.arr.push_back(V::makeNum(coordinate));
            }
        }
        for(int i=1;i<=tri->NbTriangles();++i){
            int a,b,c;tri->Triangle(i).Get(a,b,c);
            if(face.Orientation()==TopAbs_REVERSED)std::swap(b,c);
            for(int node:{a,b,c}){
                if(node<1||node>tri->NbNodes())throw std::runtime_error("Invalid native preview triangle index");
                const auto index=static_cast<std::uint32_t>(base+node-1);
                if(packed)packed->indices.push_back(index);
                else idx.arr.push_back(V::makeNum(index));
            }
        }
        if(includeTopology){
            V span=V::makeArr();span.arr.push_back(V::makeNum(static_cast<double>(start)));
            span.arr.push_back(V::makeNum(tri->NbTriangles()));spans.arr.push_back(std::move(span));
        }
        base+=tri->NbNodes();start+=tri->NbTriangles();
    }
    V mesh=V::makeObj();mesh.set("pos",packed?V{}:std::move(pos));mesh.set("idx",packed?V{}:std::move(idx));
    if(!includeTopology)return mesh;
    auto edgeVisible=edgeVisibility(s);
    for(auto& item:shapes(s,TopAbs_EDGE)){V poly=V::makeArr();const auto edge=TopoDS::Edge(item);
        if(BRep_Tool::Degenerated(edge)){edges.arr.push_back(std::move(poly));continue;}
        BRepAdaptor_Curve curve(edge);const double a=curve.FirstParameter(),b=curve.LastParameter();
        if(!std::isfinite(a)||!std::isfinite(b))throw std::runtime_error("Native edge preview has an unbounded parameter range");
        auto append=[&](const gp_Pnt& p){for(double v:{p.X(),p.Y(),p.Z()})poly.arr.push_back(V::makeNum(std::round(v*1e8)/1e8));};
        if(curve.GetType()==GeomAbs_Line||a==b){append(curve.Value(a));append(curve.Value(b));}
        else{
            // Display/picking follows curved B-rep edges at the same deflection
            // and angular deflection as the surface mesh, rather than a coarse
            // fixed twelve chords.
            GCPnts_QuasiUniformDeflection sampler(curve,deflection,a,b,GeomAbs_C0);
            if(!sampler.IsDone()||sampler.NbPoints()<2||sampler.NbPoints()>16384)throw std::runtime_error("Native edge preview tessellation failed or exceeds its bound");
            // An inflected spline can put both endpoints AND its midpoint on
            // one chord. Check quarter points too and refine the display
            // polyline; these sampled checks are not an exact-curve certificate.
            auto chordDistance=[](const gp_Pnt& p,const gp_Pnt& start,const gp_Pnt& end){
                const gp_Vec chord(start,end),offset(start,p);const double length2=chord.SquareMagnitude();
                const double t=length2>1e-24?std::clamp(offset.Dot(chord)/length2,0.0,1.0):0.0;
                return p.Distance(start.Translated(chord*t));
            };
            size_t points=1;std::vector<double> parameters{sampler.Parameter(1)};
            auto refine=[&](auto&& self,double u,double v,const gp_Pnt& start,const gp_Pnt& end,int depth)->void{
                const double mid=u+(v-u)*0.5;const auto center=curve.Value(mid);
                double error=chordDistance(center,start,end);
                for(double fraction:{0.25,0.75})error=std::max(error,chordDistance(curve.Value(u+(v-u)*fraction),start,end));
                if(!std::isfinite(error))throw std::runtime_error("Native edge preview has nonfinite samples");
                if(error>deflection){
                    if(depth>=24||mid==u||mid==v)throw std::runtime_error("Native edge preview refinement exceeds its bound");
                    self(self,u,mid,start,center,depth+1);self(self,mid,v,center,end,depth+1);
                }else{if(++points>16384)throw std::runtime_error("Native edge preview exceeds its point bound");parameters.push_back(v);}
            };
            for(int i=2;i<=sampler.NbPoints();++i){const double u=sampler.Parameter(i-1),v=sampler.Parameter(i);refine(refine,u,v,curve.Value(u),curve.Value(v),0);}
            // Drawn outlines also respect the surface mesher's angular deflection.
            // Chord deviation alone drew small radii on large bodies with a few
            // long chords over finer shaded faces: 22.5 degrees for r=6 at 1.2 m,
            // an octagonal r=6 hole at the 0.5 mm cap. Splitting is best effort
            // within the unchanged point bound and never rejects: short chords
            // (cusps of C0 curves) stop refining at a quarter deflection.
            auto turning=[&](double u,double v){gp_Pnt p;gp_Vec start,middle,end;curve.D1(u,p,start);curve.D1(u+(v-u)*0.5,p,middle);curve.D1(v,p,end);
                if(start.Magnitude()<1e-12||middle.Magnitude()<1e-12||end.Magnitude()<1e-12)return 0.0;return start.Angle(middle)+middle.Angle(end);};
            size_t budget=16384-parameters.size();std::vector<double> refined{parameters.front()};
            auto split=[&](auto&& self,double u,double v,int depth)->void{
                const double mid=u+(v-u)*0.5;
                if(budget&&depth<24&&mid!=u&&mid!=v&&curve.Value(u).Distance(curve.Value(v))>deflection*0.25&&turning(u,v)>angle){--budget;self(self,u,mid,depth+1);self(self,mid,v,depth+1);}
                else refined.push_back(v);
            };
            for(size_t i=1;i<parameters.size();++i)split(split,parameters[i-1],parameters[i],0);
            for(double u:refined)append(curve.Value(u));
        }
        edges.arr.push_back(std::move(poly));
    }
    mesh.set("face_spans",std::move(spans));mesh.set("edges",std::move(edges));mesh.set("edge_visible",std::move(edgeVisible));return mesh;
}
V meshData(const TopoDS_Shape& s,double deflection,double angle){
    return tessellateMeshChannels(s,deflection,angle,2000000,2000000,true);
}
DisplayTessellation displayTessellation(const TopoDS_Shape& shape){
    // A fixed 0.025 mm / 0.12 rad produced millions of triangles on metre-scale
    // freeform panels, and their tessellation dominated opening a document.
    Bnd_Box box;BRepBndLib::Add(shape,box,false);if(box.IsVoid())return {.025,.12};
    double x0,y0,z0,x1,y1,z1;box.Get(x0,y0,z0,x1,y1,z1);const double diagonal=std::sqrt((x1-x0)*(x1-x0)+(y1-y0)*(y1-y0)+(z1-z0)*(z1-z0));
    if(!std::isfinite(diagonal)||diagonal<=250)return {.025,.12};
    return {std::min(.5,std::max(.025,diagonal*1e-4)),.25};
}
V displayMeshData(const TopoDS_Shape& shape,ark::native_mesh_wire::Channels* packed){
    const auto tessellation=displayTessellation(shape);
    return tessellateMeshChannels(shape,tessellation.deflection,tessellation.angle,2000000,2000000,true,packed);
}
V displayMeshData(const TopoDS_Shape& shape){return displayMeshData(shape,nullptr);}
V refinedDisplayMesh088(const std::string& encoded,unsigned level,ark::native_mesh_wire::Channels* channels){
    if(encoded.empty() || encoded.size()>8*1024*1024 || (level!=2 && level!=4))
        throw std::runtime_error("Invalid screen-detail request");
    auto shape=readBrep(encoded);
    const auto base=displayTessellation(shape);
    return tessellateMeshChannels(shape,base.deflection/(level*level),base.angle/level,120000,160000,false,channels);
}
std::string brepData(const TopoDS_Shape& shape){NativeProfileScope profile("brepData");std::ostringstream stream;BRepTools::Write(shape,stream,false,false,TopTools_FormatVersion_CURRENT);return base64Encode(stream.str());}
namespace {
TopoDS_Shape readCheckedBrepBytes(std::string bytes){std::istringstream stream(std::move(bytes));TopoDS_Shape shape;BRep_Builder builder;{NativeProfileScope read("brep.read");BRepTools::Read(shape,stream,builder);}{NativeProfileScope validate("brep.validate");if(shape.IsNull()||!BRepCheck_Analyzer(shape).IsValid())throw std::runtime_error("Invalid native B-rep payload");}return shape;}
// knownVolume: this exact shape's volume, already measured by properties().
V measuredShapeReport(const TopoDS_Shape& shape,bool requireSolid,const double* knownVolume=nullptr);
double measuredSolidVolume(const TopoDS_Shape& shape,bool requireSolid,const double* knownVolume=nullptr);
// A request-local proof created only by decoding and checking its own B-rep.
// It exposes no mutable shape or unchecked construction from another shape.
// Measurements are fresh; neither saved reports nor process caches are evidence.
class ValidatedBrepSnapshot {
    TopoDS_Shape shape_;
    std::string identity_;
public:
    ValidatedBrepSnapshot(const std::string& encoded,const std::string& expectedIdentity){
        NativeProfileScope profile("readBrep");std::string bytes;{NativeProfileScope decode("brep.decode");bytes=base64Decode(encoded);}identity_=sha256(bytes);
        if(identity_!=expectedIdentity)throw std::runtime_error("Saved native result rejected: B-rep digest mismatch");shape_=readCheckedBrepBytes(std::move(bytes));
    }
    ValidatedBrepSnapshot(const ValidatedBrepSnapshot&)=delete;
    ValidatedBrepSnapshot& operator=(const ValidatedBrepSnapshot&)=delete;
    const TopoDS_Shape& shape() const{return shape_;}
    const std::string& identity() const{return identity_;}
    V report(bool requireSolid) const{NativeProfileScope profile("shapeReport");{NativeProfileScope reused("report.reuse_validation");}return measuredShapeReport(shape_,requireSolid);}
};
}
double requireOnePositiveSolid(const TopoDS_Shape& shape){NativeProfileScope profile("requireOnePositiveSolid");return measuredSolidVolume(shape,true);}
TopoDS_Shape readBrep(const std::string& encoded){NativeProfileScope profile("readBrep");std::string bytes;{NativeProfileScope decode("brep.decode");bytes=base64Decode(encoded);}return readCheckedBrepBytes(std::move(bytes));}
std::string kernelVersion(){return OCC_VERSION_COMPLETE;}
V shapeReport(const TopoDS_Shape& shape,bool requireSolid){
    NativeProfileScope profile("shapeReport");{NativeProfileScope validate("report.validate");if(shape.IsNull()||!BRepCheck_Analyzer(shape).IsValid())throw std::runtime_error("Native result failed B-rep validation");}
    return measuredShapeReport(shape,requireSolid);
}
namespace {
double measuredSolidVolume(const TopoDS_Shape& shape,bool requireSolid,const double* knownVolume){
    auto solids=shapes(shape,TopAbs_SOLID);
    const double measuredVolume=solids.empty()?0:knownVolume?*knownVolume:properties(shape);
    if(requireSolid&&(solids.size()!=1||measuredVolume<=0)){
        std::ostringstream message;
        message<<"Native operation must produce one positive-volume solid; result contains "<<solids.size()<<" solids";
        if(!solids.empty())message<<" with total signed volume "<<measuredVolume<<" mm3";
        if(solids.size()>1)message<<". A union may contain disconnected parts or a cut may have split its base. Keep separate parts as assembly instances, or revise contact/cutter geometry; inspect inputs before retrying.";
        else if(solids.empty())message<<". The result is empty or has no solid; check overlap, cutter extent and closed profiles.";
        else message<<". Check orientation and degenerate dimensions.";
        throw std::runtime_error(message.str());
    }
    return measuredVolume;
}
V measuredShapeReport(const TopoDS_Shape& shape,bool requireSolid,const double* knownVolume){
    auto solids=shapes(shape,TopAbs_SOLID);
    const double measuredVolume=measuredSolidVolume(shape,requireSolid,knownVolume);
    V report=V::makeObj();report.set("kernel",V::makeStr("OCCT"));report.set("kernel_version",V::makeStr(kernelVersion()));report.set("brep_valid",V::makeBool(true));report.set("solids",V::makeNum(solids.size()));report.set("faces",V::makeNum(shapes(shape,TopAbs_FACE).size()));report.set("area_mm2",V::makeNum(properties(shape,'a')));report.set("volume_mm3",solids.empty()?V{}:V::makeNum(measuredVolume));report.set("display_mesh_authoritative",V::makeBool(false));report.set("self_intersections_checked",V::makeBool(false));report.set("manufacturing_authoritative",V::makeBool(false));
    V b=V::makeArr();for(auto x:bounds(shape))b.arr.push_back(V::makeNum(x));report.set("bounds_mm",b);return report;
}
V takeGeneratedField(V& object,const char* name,V fallback){for(auto& field:object.obj)if(field.first==name)return std::move(field.second);return fallback;}
V* mutableGeneratedField(V& object,const char* name){for(auto& field:object.obj)if(field.first==name)return &field.second;return nullptr;}
V completeSelectionReferencesOnShape(V result,const TopoDS_Shape& shape,const std::string& identity){
    NativeProfileScope profile("completeSelectionReferences");
    const auto faces=shapes(shape,TopAbs_FACE),edges=shapes(shape,TopAbs_EDGE);
    auto describe=[](const TopoDS_Shape& entity,TopAbs_ShapeEnum kind){V descriptor=V::makeObj();
        if(kind==TopAbs_FACE){BRepAdaptor_Surface surface(TopoDS::Face(entity));
            if(surface.GetType()==GeomAbs_Plane){const auto plane=surface.Plane();auto normal=plane.Axis().Direction();if(entity.Orientation()==TopAbs_REVERSED)normal.Reverse();descriptor.set("origin",vec(plane.Location().XYZ()));descriptor.set("normal",vec(normal.XYZ()));descriptor.set("x_axis",vec(plane.XAxis().Direction().XYZ()));}
            else descriptor.set("surface_type",V::makeStr("non_planar"));
        }else if(!BRep_Tool::Degenerated(TopoDS::Edge(entity))){BRepAdaptor_Curve curve(TopoDS::Edge(entity));const double u=curve.FirstParameter()+(curve.LastParameter()-curve.FirstParameter())*.5;gp_Pnt p;gp_Vec tangent;curve.D1(u,p,tangent);descriptor.set("origin",vec(p.XYZ()));if(tangent.Magnitude()>1e-12){tangent.Normalize();descriptor.set("tangent",vec(tangent.XYZ()));}}
        return descriptor;
    };
    V topology=takeGeneratedField(result,"topology",V::makeObj());
    if(topology.t!=V::Obj)throw std::runtime_error("Invalid native selection topology");
    if(const auto* digest=topology.find("brep_sha256");digest&&(digest->t!=V::Str||digest->str!=identity))throw std::runtime_error("Selection topology B-rep digest mismatch");
    topology.set("brep_sha256",V::makeStr(identity));
    V rows=takeGeneratedField(topology,"references",V::makeArr());
    if(rows.t!=V::Arr||rows.arr.size()>16384)throw std::runtime_error("Selection reference inventory exceeds16384 entries");
    std::set<std::string> names;size_t semanticCount=0;
    for(auto& row:rows.arr){
        const auto* name=row.find("name");if(!name||name->t!=V::Str||!names.insert(name->str).second)throw std::runtime_error("Invalid or duplicate selection reference");
        const auto marker=name->str.find("@ark.");
        if(marker!=std::string::npos){
            const std::string referenceName=name->str;
            const auto digestStart=name->str.find('.',marker+5);
            const auto originalDigest=digestStart==std::string::npos?std::string():name->str.substr(digestStart+1,64);
            const auto kindName=digestStart==std::string::npos?std::string():referenceName.substr(marker+5,digestStart-marker-5);
            const auto suffix=digestStart==std::string::npos||referenceName.size()<digestStart+66?std::string():referenceName.substr(digestStart+66);
            if((kindName!="face"&&kindName!="edge")||originalDigest.size()!=64||originalDigest.find_first_not_of("0123456789abcdef")!=std::string::npos||suffix.empty()||suffix.size()>7||suffix.find_first_not_of("0123456789")!=std::string::npos||referenceName[digestStart+65]!='.')throw std::runtime_error("Invalid reserved current-B-rep reference provenance");
            const auto* status=row.find("status"),*rowKind=row.find("kind"),*indices=row.find("indices");const size_t index=std::stoul(suffix);
            if(originalDigest==identity){
                const auto& entities=kindName=="face"?faces:edges;
                if(!rowKind||rowKind->asStr()!=kindName||index>=entities.size())throw std::runtime_error("Current-B-rep reference index provenance mismatch");
                if(status&&(status->asStr()=="bound"||status->asStr()=="merged"))if(!indices||indices->t!=V::Arr||indices->arr.size()!=1||indices->arr[0].t!=V::Num||indices->arr[0].num!=index)throw std::runtime_error("Current-B-rep reference index provenance mismatch");
                // A previously obsolete handle can bind only if its complete
                // serialized identity and encoded exact index are restored.
                V bound=V::makeArr();bound.arr.push_back(V::makeNum(index));row.set("status",V::makeStr("bound"));row.set("indices",bound);
                const V descriptor=describe(entities[index],kindName=="face"?TopAbs_FACE:TopAbs_EDGE);row.set("descriptor",descriptor);row.set("frame_available",V::makeBool(descriptor.find("normal")||descriptor.find("tangent")));
                row.obj.erase(std::remove_if(row.obj.begin(),row.obj.end(),[](const auto& item){return item.first=="reason";}),row.obj.end());
            }
            row.set("reference_scope",V::makeStr("current_brep"));row.set("persistent",V::makeBool(false));row.set("brep_sha256",V::makeStr(originalDigest));
            if(originalDigest!=identity){row.set("status",V::makeStr("obsolete"));row.set("indices",V::makeArr());row.set("reason",V::makeStr("B-rep identity changed; select the current geometry"));}
        }else if(++semanticCount>512)throw std::runtime_error("Semantic topology registry exceeds512 entries. Every exact face and edge is named: a sampled polyline profile such as a sketch equation2d recipe adds a flat side face and edges per segment. Use exact sketch curves (ellipse, conic, parabola or style_spline recipes, splines, arcs); fewer samples only make a coarser faceted prism");
    }
    V* mesh=mutableGeneratedField(result,"mesh");
    for(const auto kind:{TopAbs_FACE,TopAbs_EDGE}){
        const std::string label=kind==TopAbs_FACE?"face":"edge";
        const auto& entities=kind==TopAbs_FACE?faces:edges;
        NCollection_IndexedMap<TopoDS_Shape,TopTools_ShapeMapHasher> covered,seen;
        for(const auto& row:rows.arr){const auto* rowKind=row.find("kind"),*status=row.find("status"),*indices=row.find("indices");
            if(!rowKind||rowKind->asStr()!=label||!status||(status->asStr()!="bound"&&status->asStr()!="merged"))continue;
            if(!indices||indices->t!=V::Arr||indices->arr.size()!=1||indices->arr[0].t!=V::Num||indices->arr[0].num<0||indices->arr[0].num!=std::floor(indices->arr[0].num)||indices->arr[0].num>=entities.size())throw std::runtime_error("Invalid bound selection reference index");
            covered.Add(entities[(size_t)indices->arr[0].num]);
        }
        V canonical=V::makeArr();std::vector<size_t> firstIndices;
        for(size_t index=0;index<entities.size();++index){const auto& entity=entities[index];
            const bool duplicate=seen.Contains(entity);const auto mapped=seen.Add(entity);
            if(!duplicate)firstIndices.push_back(index);canonical.arr.push_back(V::makeNum(firstIndices[(size_t)mapped-1]));
            if(duplicate||covered.Contains(entity))continue;
            if(kind==TopAbs_EDGE&&BRep_Tool::Degenerated(TopoDS::Edge(entity)))continue;
            if(rows.arr.size()>=16384)throw std::runtime_error("Selection reference inventory exceeds16384 entries; no partial inventory was published");
            const auto name="@ark."+label+"."+identity+"."+std::to_string(index);
            if(!names.insert(name).second)throw std::runtime_error("Reserved current-B-rep reference namespace collision");
            V row=V::makeObj(),indices=V::makeArr();const V descriptor=describe(entity,kind);indices.arr.push_back(V::makeNum(index));
            row.set("name",V::makeStr(name));row.set("kind",V::makeStr(label));row.set("status",V::makeStr("bound"));row.set("indices",indices);
            row.set("display_name",V::makeStr((kind==TopAbs_FACE?"Face ":"Edge ")+std::to_string(index+1)));
            row.set("reference_scope",V::makeStr("current_brep"));row.set("persistent",V::makeBool(false));row.set("brep_sha256",V::makeStr(identity));
            row.set("descriptor",descriptor);row.set("frame_available",V::makeBool(descriptor.find("normal")||descriptor.find("tangent")));rows.arr.push_back(row);
        }
        if(mesh&&mesh->t==V::Obj)if(const auto* displayed=mesh->find(kind==TopAbs_FACE?"face_spans":"edges");displayed&&displayed->t==V::Arr&&displayed->arr.size()==entities.size())mesh->set(kind==TopAbs_FACE?"face_canonical":"edge_canonical",std::move(canonical));
    }
    topology.set("references",std::move(rows));topology.set("selection_inventory_complete",V::makeBool(true));topology.set("generic_reference_scope",V::makeStr("current_brep_digest"));topology.set("reference_capacity",V::makeNum(16384));result.set("topology",std::move(topology));return result;
}
}
V completeSelectionReferences(V result){
    const auto* encoded=result.find("brep_base64");if(!encoded||encoded->t!=V::Str)return result;
    const std::string identity=sha256(base64Decode(encoded->str));const auto shape=readBrep(encoded->str);
    return completeSelectionReferencesOnShape(std::move(result),shape,identity);
}
namespace {
V generatedShapeResultWithVolume(const TopoDS_Shape& shape,bool requireSolid,const std::function<V(const std::string&)>& topologyBuilder,bool vertices,const double* knownVolume,ark::native_mesh_wire::Channels* channels=nullptr){
    NativeProfileScope profile("shapeResult");V r=V::makeObj();
    {NativeProfileScope report("shapeReport");{NativeProfileScope validate("report.validate");if(shape.IsNull()||!BRepCheck_Analyzer(shape).IsValid())throw std::runtime_error("Native result failed B-rep validation");}r.set("report",measuredShapeReport(shape,requireSolid,knownVolume));}std::string encoded=brepData(shape);const std::string identity=sha256(base64Decode(encoded));
    if(topologyBuilder)r.set("topology",topologyBuilder(encoded));r.set("brep_base64",V::makeStr(std::move(encoded)));r.set("mesh",displayMeshData(shape,channels));r=completeSelectionReferencesOnShape(std::move(r),shape,identity);
    if(vertices){NativeProfileScope inventory("vertexInventory.generated");NCollection_IndexedMap<TopoDS_Shape,TopTools_ShapeMapHasher> points;TopExp::MapShapes(shape,TopAbs_VERTEX,points);V* topology=mutableGeneratedField(r,"topology");if(!topology)throw std::runtime_error("Generated solid lost its topology registry");V rows=V::makeArr();const bool complete=points.Extent()<=16384;
        if(complete)for(int i=1;i<=points.Extent();++i){V row=V::makeObj();row.set("name",V::makeStr("vertex."+std::to_string(i-1)));row.set("point_mm",vec(BRep_Tool::Pnt(TopoDS::Vertex(points(i))).XYZ()));row.set("source_topology",V::makeStr(identity));row.set("persistent",V::makeBool(false));rows.arr.push_back(std::move(row));}
        topology->set("vertices",std::move(rows));topology->set("vertex_inventory_complete",V::makeBool(complete));topology->set("vertex_reference_scope",V::makeStr("current_exact_brep_digest"));
    }return r;
}
}
V generatedShapeResult(const TopoDS_Shape& shape,bool requireSolid,const std::function<V(const std::string&)>& topologyBuilder,bool vertices){return generatedShapeResultWithVolume(shape,requireSolid,topologyBuilder,vertices,nullptr);}
V generatedShapeResult(const TopoDS_Shape& shape,bool requireSolid,const std::function<V(const std::string&)>& topologyBuilder,bool vertices,ark::native_mesh_wire::Channels* channels){return generatedShapeResultWithVolume(shape,requireSolid,topologyBuilder,vertices,nullptr,channels);}
V shapeResult(const TopoDS_Shape& shape,bool requireSolid){return generatedShapeResult(shape,requireSolid,{},false);}
V solidShapeResult(const TopoDS_Shape& shape,double measuredVolume){return generatedShapeResultWithVolume(shape,true,{},false,&measuredVolume);}
namespace {
#include "restore_result_031b.inl"
}
V restoreNativeResult(const V& resolvedRequest,const V& savedResult,ark::native_mesh_wire::Channels* channels){return snapshot031b::restore(resolvedRequest,savedResult,channels);}
V restoreNativeResult(const V& resolvedRequest,const V& savedResult){return restoreNativeResult(resolvedRequest,savedResult,nullptr);}
double symmetricDifference(const TopoDS_Shape& a,const TopoDS_Shape& b){return std::abs(properties(cut(a,b)))+std::abs(properties(cut(b,a)));}
}
