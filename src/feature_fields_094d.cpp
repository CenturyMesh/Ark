#include "ark/feature_fields_094d.hpp"
#include "ark/native_features.hpp"
#include <algorithm>
#include <map>
#include <set>
#include <vector>

// The lists follow the code that reads each feature:
//   legacy types       evaluate.cpp, tube.cpp, notch_preview.cpp, mesh_model.cpp
//   native_solid       native_features.cpp solidFeatureRequest, then occt/solid_modeling.cpp
//   surfaces, curves   native_features.cpp surfaceRequest
//   sheet, electronics native_features.cpp sheetRequest, electronics.cpp
// An operation that gains a parameter gains it here too. Operations that reject
// unknown fields when they evaluate (090B, 031B recipes, curves with an op,
// mesh_edit, mesh_net, sew, vent, wood, vertex_pull, split_line...) stay out:
// their own check is the authority.
namespace ark {
namespace {
using V=arkjson::Value;
using Keys=std::vector<const char*>;
struct Fields {
    Keys p,native;   // read only from that object
    Keys either;     // native_solid numbers: p and native merge into one request
    Keys quiet;      // read from native, but not worth listing in a report
    bool checkNative=true;
    std::string note; // a sentence on why a key the type knows is not read here
};

const std::map<std::string,Fields>& solidFields(){
    static const Keys edges{"edges","selection"},booleans{"instances","boolean_mode","result_mode","reference_namespace"};
    auto with=[](Keys base,const Keys& more){base.insert(base.end(),more.begin(),more.end());return base;};
    static const std::map<std::string,Fields> fields{
        {"box",{{},{},{"width","depth","height"}}},
        {"cylinder",{{},{},{"radius","height"}}},
        {"sphere",{{},{},{"radius"}}},
        {"cone",{{},{},{"radius_bottom","radius_top","height"}}},
        {"torus",{{},{},{"major_radius","minor_radius"}}},
        {"round_tube",{{},{"segments"},{"od","wall"}}},
        {"rect_tube",{{},{"segments"},{"width","height","wall"}}},
        {"extrude",{{"sketch"},{"mode","source_face","limit_face","profile","regions","region_mode","thin_side","thin_method","thin_join","result_mode"},{"depth","direction","symmetric","start_offset","thickness"}}},
        {"union",{{},booleans,{}}},{"cut",{{},booleans,{}}},{"common",{{},booleans,{}}},
        {"hole",{{"sketch"},{"cutter","reference_namespace"},{}}},
        {"fillet",{{},with(edges,{"radius_law","radius_domain"}),{"radius","min_angle"}}},
        {"chamfer",{{},with(edges,{"mode","reference_face"}),{"distance","distance2","angle","min_angle"}}},
        {"shell",{{},{"faces"},{"thickness"}}},
        {"offset",{{},{"join"},{"distance"}}},
        {"draft",{{},{"faces","direction","neutral"},{"angle","neutral_offset"}}},
        {"linear_pattern",{{},{},{"count","dx","dy","dz","fuse"}}},
        {"circular_pattern",{{},{"axis"},{"count","step","ox","oy","oz","fuse"}}},
        {"mirror",{{},{"plane","face","normal","origin"},{"copy_only","fuse","ox","oy","oz"}}},
        {"split_plane",{{},{"keep","plane","face","normal","origin"},{"ox","oy","oz"}}},
        {"split_surface",{{},{"tool_face","retain"},{}}},
        {"split_tool",{{},{"tool_face","retain"},{}}},
        {"curve_pattern",{{},{"reference","references","pitch_mode","skip","orientation","support_faces","reference_scheme","offset","x_hint"},
            {"count","pitch_mm","margin_mm","start_margin_mm","end_margin_mm","phase_mm","reverse","project","offset_mm","max_deviation_mm","flip_normal","named_copies"}}},
        {"hole_pattern",{{},{"reference","normal","offset"},{"count","margin_mm","radius","depth"}}},
        {"transform",{{"tx","ty","tz","rx","ry","rz"},{"frame"},{}}}};
    return fields;
}

std::string text(const V* value){return value&&value->t==V::Str?value->str:std::string();}

// The operation as solidFeatureRequest resolves it: p.op first, then aliases.
std::string solidOperation(const Feature& feature){
    std::string op=feature.get("op");
    if(op.empty())op=text(feature.nativeSpec.find("op"));
    if(op=="boolean_union")return "union";
    if(op=="boolean_cut")return "cut";
    if(op=="boolean_common"||op=="intersect")return "common";
    if(op=="pocket"||op=="slot")return "hole";
    if(op=="rigid_transform")return "transform";
    return op;
}

bool profileFields(const Feature& feature,Fields& out,const Keys& more){
    if(!feature.get("sketch").empty()){
        out.p={"sketch","ox","oy","oz"};
        out.note="The sketch named in p.sketch supplies the outline and its plane.";
    }else out.p={"sketch","shape","w","d","r","n","cx","cy","plane","ox","oy","oz"};
    out.p.insert(out.p.end(),more.begin(),more.end());return true;
}

bool acceptedFields(const Feature& feature,Fields& out,std::string& label){
    const std::string op=text(feature.nativeSpec.find("op"));
    label=featureTypeName(feature.type);
    switch(feature.type){
        case FeatureType::NativeSolid: {
            const auto name=solidOperation(feature);const auto found=solidFields().find(name);
            if(found==solidFields().end())return false;
            out=found->second;label+=" "+name;
            // Every op reads result_mode; regions keeps the evaluator's own rejection.
            out.quiet={"op","result_mode","regions"};
            if(name=="transform"&&feature.nativeSpec.find("frame")){out.p.clear();out.note="With native.frame set, that frame alone places the body.";}
            return true;
        }
        case FeatureType::Box: out.p={"dx","dy","dz"};return true;
        case FeatureType::Cylinder: out.p={"r","h"};return true;
        case FeatureType::Sphere: out.p={"r"};return true;
        case FeatureType::Cone: out.p={"rb","rt","h"};return true;
        case FeatureType::Torus: out.p={"R","r"};return true;
        case FeatureType::Extrude: return profileFields(feature,out,{"height","both"});
        case FeatureType::Revolve: return profileFields(feature,out,{"angle"});
        case FeatureType::SketchCut: out.p={"sketch","depth","offset"};return true;
        case FeatureType::Transform: out.p={"tx","ty","tz","rx","ry","rz"};return true;
        case FeatureType::Boolean: out.note="The command field mode selects 0 union, 1 cut or 2 common.";return true;
        case FeatureType::LinearPattern: out.p={"count","dx","dy","dz"};return true;
        case FeatureType::ParametricSurface: out.p={"x","y","z","nu","nv","u0","u1","v0","v1","wrap_u","wrap_v"};return true;
        case FeatureType::Tube:
            out.p={"section","wall","tail","chord_tol","sides"};
            if(feature.get("section","round")=="rect"){out.p.insert(out.p.end(),{"width","height"});out.note="A rect section is sized by width and height.";}
            else{out.p.push_back("od");out.note="A round section is sized by od; p.section:\"rect\" reads width and height.";}
            return true;
        case FeatureType::NotchedTube: out.p={"width_mm","height_mm","wall_mm","length_mm","hinge_offset_mm"};return true;
        case FeatureType::MeshWeld: out.p={"epsilon","sample"};return true;
        case FeatureType::MeshSmooth: out.p={"iterations","lambda","pin_boundary","sample"};return true;
        case FeatureType::MeshDecimate: out.p={"ratio","sample"};return true;
        case FeatureType::MeshOffset: out.p={"distance","sample"};return true;
        case FeatureType::MeshFill: out.p={"sample"};return true;
        case FeatureType::Loft: out.p={"solid","ruled","max_degree","smooth","compatible","continuity"};out.native={"sections","guides","controls"};out.quiet={"regions"};return true;
        case FeatureType::SurfaceFill: out.p={"sketch"};out.native={"op","boundary_curve","profile","guide_curves","constraints","validation"};out.quiet={"regions"};return true;
        case FeatureType::BSplineSurface:
            if(!op.empty())return false;
            out.p={"u_degree","v_degree"};out.native={"poles","weights"};out.quiet={"op","regions"};return true;
        case FeatureType::Thicken: out.p={"thickness"};out.native={"method"};out.quiet={"regions"};return true;
        case FeatureType::OffsetSurface: out.p={"distance"};out.native={"method"};out.quiet={"regions"};return true;
        case FeatureType::Sweep: out.p={"solid","correction","contact"};out.native={"path","section","sections","orientation","laws","regions"};return true;
        case FeatureType::ExtrudeSurface: out.p={"sketch","distance","solid","start_offset","symmetric"};out.native={"profile","regions","region_mode","region_walls"};return true;
        case FeatureType::RevolveSurface: out.p={"sketch","angle","solid"};out.native={"axis","profile","regions","region_mode","region_walls"};return true;
        case FeatureType::Bridge: out.p={"continuity"};out.native={"a","b"};return true;
        case FeatureType::IntersectionCurve: out.native={"plane"};return true;
        case FeatureType::Curve: {
            static const std::set<std::string> own{"iso_curve","edge_curve","boundary_curve","intersect","project_normal","offset_curve"};
            if(own.count(op))return false;
            if(!op.empty())label+=" "+op;
            out.quiet={"op"};
            if(!feature.nativeSpec.find("op"))out.native={"start","segments","constraints","start_ref"};
            else if(op=="project_surface")out.native={"direction"};
            else if(op=="surface_spline")out.native={"controls","weights","face"};
            else out.checkNative=false; // helix, equation and project check their own
            return true;
        }
        case FeatureType::SurfaceEdit:
            label+=" "+op;
            out.quiet={"op"};
            if(op=="extract_face")out.native={"face"};
            else if(op=="trim_plane")out.native={"keep","plane","normal","origin"};
            else if(op=="trim_wire")out.native={"keep_point"};
            else out.checkNative=false; // the others reject unknown native fields themselves
            return !op.empty();
        // Their native programs are structured documents with their own checks.
        case FeatureType::SheetMetal: out.p={"width","leg_a","leg_b","thickness","inner_radius","angle","k_factor"};out.checkNative=false;return true;
        case FeatureType::PCB: out.p={"thickness","clearance","edge_clearance","min_trace_width","min_drill","min_annular_ring"};out.checkNative=false;return true;
        case FeatureType::CableRoute: out.p={"radius","bend_radius","width","thickness"};out.checkNative=false;return true;
        case FeatureType::ConstructionFrame: case FeatureType::Suspension: out.checkNative=false;return true;
        default: return false;
    }
}

bool listed(const Keys& keys,const std::string& key){return std::any_of(keys.begin(),keys.end(),[&](const char* item){return key==item;});}
std::string join(const Keys& keys){std::string out;for(const char* key:keys)out+=(out.empty()?"":", ")+std::string(key);return out;}
// Keys an author writes to put a body somewhere.
bool placementKey(const std::string& key){
    static const std::set<std::string> keys{"x","y","z","tx","ty","tz","rx","ry","rz","ox","oy","oz","cx","cy","cz","px","py","pz","pos","position","origin","at",
        "center","centre","location","translate","translation","offset","rotate","rotation","orientation","frame","transform","plane","datum"};
    return keys.count(key)!=0;
}
const char* placeFeature(){return "To position the result add native_solid native:{op:\"transform\"} with inputs:[this feature] and p:{tx,ty,tz,rx,ry,rz}, draw its sketch on a datum placed with plane.set, or place the part with assembly.add p:{tx,ty,tz,rx,ry,rz}.";}
// The cutter of a hole: solidFeatureRequest places it and occt cutter() shapes
// it. A position without a datum plane would leave the hole at the origin.
std::string unusedCutterFields(const V& cutter,const V* stored){
    const auto kind=text(cutter.find("kind"));const bool datum=cutter.find("plane")!=nullptr;Keys keys{"kind","depth","plane"};
    if(kind=="circle")keys.push_back("radius");
    else if(kind=="slot")keys.insert(keys.end(),{"length","width"});
    else if(kind=="profile")keys.push_back("profile");
    else return {};
    if(datum)keys.insert(keys.end(),{"cx","cy","offset"});else keys.push_back("frame");
    std::string names;
    for(const auto& [key,value]:cutter.obj){
        if(listed(keys,key))continue;
        if(stored&&stored->t==V::Obj)if(const V* prior=stored->find(key.c_str());prior&&prior->dump()==value.dump())continue;
        names+=(names.empty()?"":", ")+std::string("native.cutter.")+key;
    }
    if(names.empty())return {};
    return "Unused parameter: native_solid hole does not read "+names+". A "+kind+" cutter reads "+(kind=="circle"?"radius, ":kind=="slot"?"length, width, ":"profile or p.sketch, ")+
        "depth, and its position from plane (a datum name such as XY) with cx, cy and offset, or from frame alone.";
}
}

std::string unusedFeatureFields(const Feature& feature,const V& command,const Feature* before){
    const V* p=command.find("p"),*native=command.find("native");
    if(!p&&!native)return {};
    Fields fields;std::string label;if(!acceptedFields(feature,fields,label))return {};
    std::vector<std::string> unused;bool placement=false,stored=false;std::string moved;
    auto report=[&](const char* where,const std::string& key,const char* other,bool readElsewhere){
        unused.push_back(std::string(where)+"."+key);
        if(readElsewhere)moved+=(moved.empty()?"":", ")+std::string(where)+"."+key+" is read as "+other+"."+key;
        else placement|=placementKey(key);
    };
    if(p&&p->t==V::Obj)for(const auto& [key,value]:p->obj){
        // density overrides the material; name is a free label the evaluator skips.
        if(key=="density"||key=="name"||(key=="op"&&feature.type==FeatureType::NativeSolid)||listed(fields.p,key)||listed(fields.either,key))continue;
        const auto now=feature.p.find(key);
        if(before&&before->p.count(key)){if(now!=feature.p.end()&&before->p.at(key)==now->second)continue;stored=true;}
        report("p",key,"native",listed(fields.native,key));
    }
    if(native&&native->t==V::Obj&&fields.checkNative)for(const auto& [key,value]:native->obj){
        if(listed(fields.native,key)||listed(fields.either,key)||listed(fields.quiet,key))continue;
        if(before)if(const V* prior=before->nativeSpec.find(key.c_str());prior&&prior->dump()==value.dump())continue;
        report("native",key,"p",listed(fields.p,key)||key=="density");
    }
    if(unused.empty()){
        const V* cutter=label=="native_solid hole"&&native&&native->t==V::Obj?native->find("cutter"):nullptr;
        return cutter&&cutter->t==V::Obj?unusedCutterFields(*cutter,before?before->nativeSpec.find("cutter"):nullptr):std::string();
    }
    std::string names;for(const auto& name:unused)names+=(names.empty()?"":", ")+name;
    std::string message="Unused parameter: "+label+" does not read "+names+". It reads ";
    Keys numbers=fields.either;numbers.insert(numbers.end(),fields.p.begin(),fields.p.end());
    message+=numbers.empty()?"no p dimensions":"p:{"+join(numbers)+"}";
    if(fields.checkNative&&!fields.native.empty())message+=" and native:{"+join(fields.native)+"}";
    message+=".";
    if(!fields.note.empty())message+=" "+fields.note;
    if(!moved.empty())message+=" "+moved+".";
    const bool places=label=="native_solid transform"||feature.type==FeatureType::Transform;
    if(placement&&!places)message+=std::string(" ")+placeFeature();
    if(stored)message+=" p_remove clears a key already stored on the feature.";
    return message;
}

// Fields each doc_apply branch reads (agent.cpp dispatch, editNode, assembly_io
// editMate). Operations without a row are not checked.
std::string unusedCommandFields(const V& command,const Feature* feature){
    static const std::map<std::string,Keys> read{
        {"feature.add",{"type","name","p","native","inputs","mode","bends","notches","mesh","mesh_edit","scan","material","appearance","manufacturing","part","classification"}},
        {"feature.edit",{"id","name","p","p_remove","native","inputs","suppressed","bends","notches","mesh","mesh_edit","material","appearance","manufacturing","part","part_patch","classification"}},
        {"assembly.add",{"feature","name","parent","p","fixed","visible","pattern","classification"}},
        {"assembly.edit",{"id","feature","name","parent","p","fixed","visible","pattern","classification"}},
        {"mate.add",{"type","a","b","reference_a","reference_b","fraction_a","fraction_b","value","limits","motion"}},
        {"mate.edit",{"id","type","a","b","reference_a","reference_b","fraction_a","fraction_b","value","limits","motion"}},
        {"plane.set",{"name","parent","kind","support","p"}},
        {"sketch.set",{"name","sketch","owner_feature"}},
        {"param.set",{"name","expr","hud"}},
        {"material.set",{"name","density","density_kg_m3","physical","appearance"}}};
    const std::string op=text(command.find("op"));const auto found=read.find(op);if(found==read.end())return {};
    if(std::all_of(command.obj.begin(),command.obj.end(),[&](const auto& item){return item.first=="op"||listed(found->second,item.first);}))return {};
    const auto split=op.find('.');const std::string family=op.substr(0,split);
    const auto sibling=read.find(family+(op.substr(split)==".add"?".edit":".add"));
    Fields fields;std::string label;const bool known=feature&&acceptedFields(*feature,fields,label);
    std::string names,moved;bool placement=false;
    for(const auto& [key,value]:command.obj){
        if(key=="op"||listed(found->second,key))continue;
        FeatureType type;const bool retype=op=="feature.edit"&&key=="type";
        if(retype&&feature&&featureTypeFromName(text(&value),type)&&type==feature->type)continue; // restates the stored type
        names+=(names.empty()?"":", ")+key;
        const bool inP=known&&(listed(fields.p,key)||listed(fields.either,key)),inNative=known&&fields.checkNative&&listed(fields.native,key);
        if(retype)moved+=" The type of a feature is fixed; add a new feature instead.";
        else if(inP||(feature&&key=="density"))moved+=" "+key+" belongs in p.";
        else if(inNative)moved+=" "+key+" belongs in native.";
        else if(sibling!=read.end()&&listed(sibling->second,key))moved+=" "+key+" is read by "+sibling->first+" only.";
        else placement|=placementKey(key);
    }
    if(names.empty())return {};
    std::string message="Unused parameter: "+op+" does not read the command field "+names+". Beside op it reads "+join(found->second)+"."+moved;
    if(!placement)return message;
    if(family=="feature")message+=std::string(" ")+placeFeature();
    if(family=="assembly")message+=" An instance is placed with p:{tx,ty,tz,rx,ry,rz}.";
    if(family=="plane")message+=" A datum is placed with p:{ox,oy,oz,rx,ry,rz}.";
    if(family=="sketch")message+=" A sketch lies on the datum named in sketch.plane; plane.set places a datum.";
    return message;
}
}
