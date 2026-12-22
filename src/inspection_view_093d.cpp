#include "inspection_view_093d.hpp"
#include "display_pose_093d.hpp"
#include "scene_render_093d.hpp"
#include "ark/assembly.hpp"
#include "ark/exploded_view.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <set>
#include <stdexcept>
namespace ark {
namespace {
using V=arkjson::Value;
void need(bool ok,const std::string& why){if(!ok)throw std::runtime_error(why);}
struct NamedView {const char* name;Vec3 direction,up;const char* caption;int across,vertical;}; // image axes: 0 X, 1 Y, 2 Z
const NamedView kViews[]={
    {"iso",{1,-1,.8},{0,0,1},"ISO",-1,-1},{"iso_back",{-1,1,.8},{0,0,1},"ISO BACK",-1,-1},
    {"front",{0,-1,0},{0,0,1},"FRONT",0,2},{"right",{1,0,0},{0,0,1},"RIGHT",1,2},{"top",{0,0,1},{0,1,0},"TOP",0,1},
    {"back",{0,1,0},{0,0,1},"BACK",0,2},{"left",{-1,0,0},{0,0,1},"LEFT",1,2},{"bottom",{0,0,-1},{0,-1,0},"BOTTOM",0,1}};
const NamedView& namedView(const std::string& name){for(const auto& view:kViews)if(name==view.name)return view;
    throw std::runtime_error(name=="viewport"?"snapshot view viewport needs a live Studio session; use iso, front, right, top or sheet":"snapshot view must be sheet, iso, iso_back, front, back, left, right, top, bottom or custom");}
V vector(Vec3 p){V a=V::makeArr();for(double x:{p.x,p.y,p.z})a.arr.push_back(V::makeNum(x));return a;}
Vec3 readVector(const V& value,const char* name){
    double c[3];const std::string why=std::string("snapshot camera ")+name+" must contain three finite numbers";need(value.t==V::Arr&&value.arr.size()==3,why);
    for(size_t i=0;i<3;++i){need(value.arr[i].t==V::Num&&std::isfinite(value.arr[i].num)&&std::fabs(value.arr[i].num)<=1e9,why);c[i]=value.arr[i].num;}return {c[0],c[1],c[2]};}
double number(const V& value,double low,double high,const std::string& why){need(value.t==V::Num&&std::isfinite(value.num)&&value.num>=low&&value.num<=high,why);return value.num;}
std::string fixed(double value,int digits){char text[48];std::snprintf(text,sizeof text,"%.*f",digits,value);return text;}
std::string size(double mm){return fixed(mm,std::fabs(mm)>=1000?0:std::fabs(mm)>=100?1:2);}
// Distinct, light enough to keep shading readable.
const Vec3 kTints[]={{.36,.62,.90},{.95,.62,.30},{.42,.76,.47},{.86,.42,.44},{.66,.55,.86},{.78,.66,.34},{.90,.55,.76},{.35,.74,.76},{.70,.80,.38},{.60,.60,.64},{.98,.82,.36},{.55,.44,.36}};
// Twelve hues, then the same hues darker, then lighter: 36 distinct colours.
constexpr size_t kDistinctTints=std::size(kTints)*3;
Vec3 tintOfPart(size_t index){const Vec3 base=kTints[index%std::size(kTints)];const size_t cycle=index/std::size(kTints)%3;return cycle==0?base:cycle==1?base*.62:base*.45+Vec3{.55,.55,.55};}
struct Panel {std::string label,note;scene_render::Camera camera;int x=0,y=0,w=0,h=0;const NamedView* named=nullptr;std::vector<AssemblyPlacement> placements;std::map<u64,Mesh> cables;double time=0;size_t frame=0;};
// Smallest distance and centred aim that keep every drawn point inside the
// panel. The box corners used for presentation views leave an oblique view of
// a long or L-shaped assembly small and off centre.
void fitPoints(scene_render::Camera& camera,const std::vector<scene_render::Scene>& scenes,int height,const scene_render::Region& region,const AABB& kept){
    const Vec3 direction=camera.direction.normalized(),right=camera.up.cross(direction).normalized(),up=direction.cross(right),forward=-direction;
    const double fy=(height/2.)/std::tan(camera.fovDeg*K_PI/360),kx=(region.x1-region.x0)/2*region.margin/fy,ky=(region.y1-region.y0)/2*region.margin/fy;
    double highX=-1e300,lowX=1e300,highY=-1e300,lowY=1e300,nearest=1e300,farthest=-1e300;
    for(const auto& scene:scenes)for(const auto& tri:scene.triangles)for(Vec3 p:tri.p){if(kept.valid())p={std::clamp(p.x,kept.mn.x,kept.mx.x),std::clamp(p.y,kept.mn.y,kept.mx.y),std::clamp(p.z,kept.mn.z,kept.mx.z)};const Vec3 rel=p-camera.target;const double x=rel.dot(right),y=rel.dot(up),z=rel.dot(forward);
        highX=std::max(highX,x-kx*z);lowX=std::min(lowX,x+kx*z);highY=std::max(highY,y-ky*z);lowY=std::min(lowY,y+ky*z);nearest=std::min(nearest,z);farthest=std::max(farthest,z);}
    if(!(highX>-1e300))return;
    camera.distance=std::max({(highX-lowX)/(2*kx),(highY-lowY)/(2*ky),-nearest+(farthest-nearest)*.05+1e-3});camera.fixedDistance=true;
    camera.target=camera.target+right*((highX+lowX)/2)+up*((highY+lowY)/2);
}
void fill(Image& image,int x,int y,int w,int h,const u8 rgb[3]){for(int py=std::max(0,y);py<std::min(image.h,y+h);++py)for(int px=std::max(0,x);px<std::min(image.w,x+w);++px)std::copy(rgb,rgb+3,&image.px[((size_t)py*image.w+px)*3]);}
}
InspectionResult renderInspection(Document& d,u64 revision,const V& args,const InspectionSelection& selection,bool inlineImage,Image& image){
    InspectionResult out;V& evidence=out.evidence;evidence=V::makeObj();
    SnapshotAppearanceOptions044B appearance;V surfaces=V::makeObj();appearance.receipt=&surfaces;if(const auto* time=args.find("media_time_s"))appearance.mediaTimeS=number(*time,0,86400,"media_time_s must be 0..86400 seconds");
    // ---- which views
    const auto* viewArg=args.find("view");const auto* custom=args.find("camera");const auto* viewList=args.find("views");std::string view="iso";
    if(viewArg){need(viewArg->t==V::Str,"snapshot view must be a view name");view=viewArg->str;}
    need(!viewList||!viewArg||view=="sheet","snapshot accepts view or views, not both");
    std::vector<std::string> names;
    if(viewList){need(viewList->t==V::Arr&&viewList->arr.size()>=2&&viewList->arr.size()<=6,"snapshot views must list 2..6 view names");for(const auto& item:viewList->arr){need(item.t==V::Str,"snapshot views must list view names");namedView(item.str);need(std::find(names.begin(),names.end(),item.str)==names.end(),"snapshot views must be distinct");names.push_back(item.str);}view="sheet";}
    else if(view=="sheet")names={"iso","front","right","top"};
    scene_render::Camera requested;const NamedView* single=nullptr;
    if(custom){
        need(!viewList&&(!viewArg||view=="custom"),"snapshot camera requires view custom or an omitted view");view="custom";need(custom->t==V::Obj,"snapshot camera must be an object");
        for(const auto& field:custom->obj)need(field.first=="direction"||field.first=="up"||field.first=="target_mm"||field.first=="distance_mm"||field.first=="fov_deg","Unknown snapshot camera field: "+field.first);
        const auto* direction=custom->find("direction"),*up=custom->find("up");need(direction&&up,"snapshot camera requires direction and up");
        requested.direction=readVector(*direction,"direction");requested.up=readVector(*up,"up");requested.fovDeg=35;
        need(requested.direction.lensq()>=1e-20&&requested.up.lensq()>=1e-20,"snapshot camera direction and up must be nonzero");
        need(requested.direction.normalized().cross(requested.up.normalized()).lensq()>=1e-10,"snapshot camera direction and up cannot be parallel");
        if(const auto* distance=custom->find("distance_mm")){need(distance->t==V::Num&&std::isfinite(distance->num)&&distance->num>0&&distance->num<=1e9,"snapshot camera distance_mm must be positive and finite");requested.distance=distance->num;requested.fixedDistance=true;}
        if(const auto* fov=custom->find("fov_deg"))requested.fovDeg=number(*fov,5,120,"snapshot camera fov_deg must be within 5..120");
    }else{need(view!="custom","snapshot view custom requires camera with direction and up");if(names.empty())single=&namedView(view);}
    // ---- which poses
    const auto* motionArg=args.find("motion"),*timeArg=args.find("motion_time_s"),*timesArg=args.find("times_s"),*framesArg=args.find("frames");std::vector<double> times;std::unique_ptr<display_pose::Motion> motion;
    need(motionArg||(!timeArg&&!timesArg&&!framesArg),"snapshot motion_time_s, times_s and frames require motion");
    if(motionArg){
        need(motionArg->t==V::Str,"snapshot motion must name a baked motion");need((timeArg!=nullptr)+(timesArg!=nullptr)+(framesArg!=nullptr)<=1,"snapshot accepts one of motion_time_s, times_s or frames");
        motion=std::make_unique<display_pose::Motion>(d,motionArg->str);const double end=motion->frames().duration;
        if(timeArg)times={number(*timeArg,0,600,"snapshot motion_time_s must be 0..600")};
        else if(timesArg){need(timesArg->t==V::Arr&&!timesArg->arr.empty()&&timesArg->arr.size()<=9,"snapshot times_s must list 1..9 times");for(const auto& t:timesArg->arr)times.push_back(number(t,0,600,"snapshot times_s must be 0..600 seconds"));}
        else{size_t count=6;if(framesArg){const double n=number(*framesArg,2,9,"snapshot frames must be an integer 2..9");need(n==std::floor(n),"snapshot frames must be an integer 2..9");count=(size_t)n;}for(size_t i=0;i<count;++i)times.push_back(end*(double)i/(double)(count-1));}
        need(times.size()==1||names.empty(),"snapshot shows several views or several motion times, not both; choose one view for the times");
    }
    // ---- which bodies
    const auto bodyOf=[&](u64 feature)->const Body*{for(const auto& body:d.evalBodies)if(body.id==feature)return &body;return nullptr;};
    auto selected=[&](std::vector<AssemblyPlacement> all){
        std::vector<AssemblyPlacement> chosen;bool placed=false;
        for(auto& p:all){if(selection.useNode){if(p.node!=selection.node||(selection.copy>=0&&p.copy!=selection.copy))continue;placed=true;}if(p.visible&&bodyOf(p.feature))chosen.push_back(std::move(p));}
        need(!selection.useNode||placed,"Assembly copy is not placed");return chosen;};
    std::vector<AssemblyPlacement> base;
    if(selection.feature){need(!motion,"snapshot motion shows assembly occurrences; select node or omit id");const auto* feature=d.find(selection.feature);if(bodyOf(selection.feature))base.push_back({0,selection.feature,feature?feature->name:std::string(),Mat4{},true,0});}
    else{need(!selection.useNode||!d.assembly.empty(),"No assembly instance selected");base=display_pose::rest(d);}
    if(!selection.feature&&!motion)base=selected(std::move(base));
    // ---- panels
    std::vector<Panel> panels;V cableEvidence;
    auto camera=[&](const NamedView& named){scene_render::Camera c;c.direction=named.direction;c.up=named.up;c.orthographic=named.across>=0;return c;};
    if(names.empty())for(size_t i=0;i<std::max<size_t>(1,times.size());++i){Panel p;p.named=single;p.camera=single?camera(*single):requested;panels.push_back(std::move(p));}
    else for(const auto& name:names){Panel p;p.named=&namedView(name);p.camera=camera(*p.named);panels.push_back(std::move(p));}
    V instants=V::makeArr();
    for(size_t i=0;i<panels.size();++i){auto& p=panels[i];p.placements=base;
        if(motion&&(i==0||names.empty())){p.time=times[std::min(i,times.size()-1)];p.frame=motion->frameAt(p.time);V cables;motion->pose(p.placements,p.frame);p.cables=motion->cables(d,p.placements,cables);
            V row=V::makeObj();row.set("time_s",V::makeNum(p.time));row.set("frame",V::makeNum((double)p.frame));row.set("frame_time_s",V::makeNum((double)p.frame/motion->frames().fps));if(!cables.isNull())row.set("cables",cables);const V exploded=motion->explode(d,p.placements,p.frame);if(!exploded.isNull())row.set("exploded",exploded);instants.arr.push_back(row);p.placements=selected(std::move(p.placements));}
        else if(motion){p.placements=panels[0].placements;p.cables=panels[0].cables;p.time=panels[0].time;p.frame=panels[0].frame;}
        if(p.named)p.label=p.named->caption;if(motion){p.label+=(p.label.empty()?"t=":"  t=")+fixed(p.time,2)+" s";}}
    // ---- one scene per distinct pose; every panel shares the bounds, so scale and framing are comparable
    const bool posed=motion&&names.empty();std::vector<scene_render::Scene> scenes(posed?panels.size():1);AABB bounds;size_t held=0;
    for(size_t i=0;i<scenes.size();++i){scenes[i].hardSampledWalls=true;for(const auto& p:panels[i].placements)if(const auto* body=bodyOf(p.feature)){const auto cable=panels[i].cables.find(p.feature);scenes[i].add(d,*body,p,appearance,cable==panels[i].cables.end()?nullptr:&cable->second);}
        held+=scenes[i].triangles.size();need(held<=2000000,"VISUALIZE_CAPACITY: these instants hold more than 2000000 display triangles together; ask for fewer frames or select one node");
        if(scenes[i].bounds.valid()){bounds.grow(scenes[i].bounds.mn);bounds.grow(scenes[i].bounds.mx);}}
    need(!scenes[0].triangles.empty()&&bounds.valid(),"No mesh for requested selection");
    const Vec3 extent=bounds.mx-bounds.mn;const double extents[3]={extent.x,extent.y,extent.z};
    if(custom){requested.target=bounds.center();if(const auto* target=custom->find("target_mm"))requested.target=readVector(*target,"target_mm");}
    // ---- section
    int sectionAxis=-1;double sectionOffset=0;
    if(const auto* section=args.find("section")){need(section->t==V::Obj,"snapshot section must be an object with axis x, y or z");for(const auto& field:section->obj)need(field.first=="axis"||field.first=="offset_mm","Unknown snapshot section field: "+field.first);
        const auto* axis=section->find("axis");need(axis&&axis->t==V::Str&&(axis->str=="x"||axis->str=="y"||axis->str=="z"),"snapshot section needs axis x, y or z");sectionAxis=axis->str[0]-'x';const Vec3 center=bounds.center();const double centers[3]={center.x,center.y,center.z};
        sectionOffset=centers[sectionAxis];if(const auto* offset=section->find("offset_mm"))sectionOffset=number(*offset,-1e9,1e9,"snapshot section offset_mm must be finite");
        const double low[3]={bounds.mn.x,bounds.mn.y,bounds.mn.z},high[3]={bounds.mx.x,bounds.mx.y,bounds.mx.z};need(sectionOffset>low[sectionAxis]&&sectionOffset<high[sectionAxis],"snapshot section offset_mm must cut the shown geometry: "+axis->str+" spans "+size(low[sectionAxis])+" to "+size(high[sectionAxis])+" mm");}
    // ---- colours by part
    const auto* colors=args.find("part_colors");need(!colors||colors->t==V::Bool,"snapshot part_colors must be boolean");const bool tinted=colors&&colors->b;
    std::vector<std::pair<std::string,Vec3>> legend;std::map<std::pair<u64,u64>,size_t> tintOf;auto key=[](const scene_render::Owner& o){return std::make_pair(o.node,o.node?0:o.feature);};
    if(tinted)for(const auto& scene:scenes)for(const auto& owner:scene.owners)if(tintOf.emplace(key(owner),legend.size()).second)legend.push_back({owner.name.empty()?"#"+std::to_string(owner.feature):owner.name,tintOfPart(legend.size())});
    // ---- layout
    const bool sheet=panels.size()>1;const int W=sheet?1440:inlineImage?1024:1280,H=sheet?900:inlineImage?640:800,legendW=tinted?std::min(W/4,240):0;
    const int columns=panels.size()==1?1:panels.size()<=4?2:3,rows=(int)((panels.size()+(size_t)columns-1)/(size_t)columns);const int gap=sheet?2:0,cellW=(W-legendW-gap*(columns-1))/columns,cellH=(H-gap*(rows-1))/rows;
    double pixelsPerMm=0;
    // The half towards the viewer is removed, so every view shows the cut face.
    auto sectionNormal=[&](const scene_render::Camera& c){Vec3 normal{sectionAxis==0?1.:0.,sectionAxis==1?1.:0.,sectionAxis==2?1.:0.};return c.direction.dot(normal)>=-1e-9?normal:-normal;};
    auto kept=[&](const scene_render::Camera& c){AABB box=bounds;if(sectionAxis<0)return box;const Vec3 normal=sectionNormal(c);double* low[3]={&box.mn.x,&box.mn.y,&box.mn.z},*high[3]={&box.mx.x,&box.mx.y,&box.mx.z};(normal.x+normal.y+normal.z>0?*high[sectionAxis]:*low[sectionAxis])=sectionOffset;return box;};
    for(size_t i=0;i<panels.size();++i){auto& p=panels[i];p.w=cellW;p.h=cellH;p.x=(int)(i%(size_t)columns)*(cellW+gap);p.y=(int)(i/(size_t)columns)*(cellH+gap);if(custom)p.camera=requested;else p.camera.target=kept(p.camera).center();
        const scene_render::Region region{0,sheet?18.:0.,(double)cellW,(double)cellH,.92};if(!p.camera.orthographic&&!p.camera.fixedDistance&&!(custom&&custom->find("target_mm")))fitPoints(p.camera,scenes,cellH,region,sectionAxis<0?AABB{}:kept(p.camera));
        p.camera=scene_render::fitCamera(p.camera,custom?bounds:kept(p.camera),cellW,cellH,region);if(p.camera.orthographic)pixelsPerMm=pixelsPerMm>0?std::min(pixelsPerMm,p.camera.pixelsPerMm):p.camera.pixelsPerMm;}
    image.w=W;image.h=H;image.px.assign((size_t)W*H*3,150);
    // ---- draw
    std::map<std::pair<u64,int>,size_t> seen;std::map<std::pair<u64,int>,std::string> ownerNames;V panelRows=V::makeArr();size_t triangles=0;
    for(const auto& scene:scenes){triangles=std::max(triangles,scene.triangles.size());for(const auto& owner:scene.owners){const auto id=std::make_pair(owner.node?owner.node:owner.feature,owner.copy);seen.emplace(id,0);ownerNames[id]=owner.name;}}
    const u8 caption[3]={38,44,52},paper[3]={246,247,249};
    for(size_t i=0;i<panels.size();++i){auto& p=panels[i];const auto& scene=scenes[posed?i:0];if(p.camera.orthographic)p.camera.pixelsPerMm=pixelsPerMm;
        scene_render::Style style;style.lighting="inspect";style.samples=4;style.faceEdges=true;style.occlusion=.45;
        if(tinted)for(const auto& owner:scene.owners)style.tints.push_back(legend[tintOf.at(key(owner))].second);
        if(sectionAxis>=0){const Vec3 normal=sectionNormal(p.camera);style.section={true,normal,sectionOffset*(normal.x+normal.y+normal.z)};}
        const scene_render::Region region{0,sheet?18.:0.,(double)p.w,(double)p.h,.92};
        auto frame=scene_render::render(scene,p.camera,p.w,p.h,region,style);
        for(size_t k=0;k<frame.drawn.size();++k)if(frame.drawn[k]){const auto& o=scene.owners[k];++seen[{o.node?o.node:o.feature,o.copy}];}
        std::string note;if(p.named&&p.named->across>=0){const char* axes="XYZ";note=std::string(1,axes[p.named->across])+" "+size(extents[p.named->across])+"  "+axes[p.named->vertical]+" "+size(extents[p.named->vertical])+" mm";}
        else if(!motion)note=size(extent.x)+" x "+size(extent.y)+" x "+size(extent.z)+" mm";
        if(sheet){drawVisualizeText(frame.image,p.label,8,6,2,caption);drawVisualizeText(frame.image,note,p.w-8-visualizeTextWidth(note,1),9,1,caption);}
        for(int y=0;y<p.h;++y)std::copy_n(&frame.image.px[(size_t)y*p.w*3],(size_t)p.w*3,&image.px[((size_t)(p.y+y)*W+p.x)*3]);
        V row=V::makeObj(),box=V::makeArr();if(p.named)row.set("view",V::makeStr(p.named->name));if(motion)row.set("time_s",V::makeNum(p.time));for(int v:{p.x,p.y,p.w,p.h})box.arr.push_back(V::makeNum(v));row.set("rect_px",box);row.set("projection",V::makeStr(p.camera.orthographic?"orthographic":"perspective"));if(p.camera.orthographic)row.set("mm_per_px",V::makeNum(1/p.camera.pixelsPerMm));panelRows.arr.push_back(row);p.camera=frame.camera;}
    if(tinted){fill(image,W-legendW,0,legendW,H,paper);const size_t capacity=(size_t)(H-16)/18,shown=legend.size()<=capacity?legend.size():capacity-1;V colorsOut=V::makeArr();
        for(size_t i=0;i<shown;++i){const int y=10+(int)i*18;const u8 rgb[3]={(u8)(legend[i].second.x*255),(u8)(legend[i].second.y*255),(u8)(legend[i].second.z*255)};fill(image,W-legendW+10,y,12,12,rgb);std::string text;const size_t chars=(size_t)(legendW-36)/6;for(char c:legend[i].first)text+=(c>=32&&c<127)?c:'?';if(text.size()>chars)text=text.substr(0,chars-2)+"..";drawVisualizeText(image,text,W-legendW+28,y+3,1,caption);}
        if(shown<legend.size())drawVisualizeText(image,"+"+std::to_string(legend.size()-shown)+" more",W-legendW+28,10+(int)shown*18+3,1,caption);
        for(const auto& item:legend){V row=V::makeArr();char hex[8];std::snprintf(hex,sizeof hex,"#%02X%02X%02X",(int)(item.second.x*255),(int)(item.second.y*255),(int)(item.second.z*255));row.arr={V::makeStr(item.first),V::makeStr(hex)};if(colorsOut.arr.size()<64)colorsOut.arr.push_back(row);}
        evidence.set("part_colors",colorsOut);if(legend.size()>kDistinctTints)evidence.set("part_colors_repeat_after",V::makeNum((double)kDistinctTints));evidence.set("part_colors_note",V::makeStr("Identification colours of this image only; the authored appearance is unchanged."));}
    // ---- evidence
    evidence.set("revision",V::makeNum((double)revision));evidence.set("current_revision",V::makeNum((double)revision));evidence.set("view",V::makeStr(view));evidence.set("width",V::makeNum(W));evidence.set("height",V::makeNum(H));evidence.set("authority",V::makeStr("display_mesh"));evidence.set("capture_source",V::makeStr("software_snapshot"));
    if(sheet)evidence.set("panels",panelRows);
    else{const auto& c=panels[0].camera;V state=V::makeObj();state.set("target_mm",vector(c.target));state.set("direction_target_to_eye",vector(c.direction));state.set("up",vector(c.up));state.set("distance_mm",V::makeNum(c.distance));state.set("fov_deg",V::makeNum(c.fovDeg));state.set("projection",V::makeStr(c.orthographic?"orthographic":"perspective"));if(c.orthographic)state.set("mm_per_px",V::makeNum(1/c.pixelsPerMm));evidence.set("view_state",state);}
    evidence.set("display_size_mm",vector(extent));evidence.set("occurrences",V::makeNum((double)seen.size()));evidence.set("triangles",V::makeNum((double)triangles));
    if(seen.size()>1){V hidden=V::makeArr();size_t count=0;for(const auto& [id,pixels]:seen)if(!pixels&&++count<=24)hidden.arr.push_back(V::makeStr(ownerNames[id].empty()?"#"+std::to_string(id.first):ownerNames[id]));if(count){evidence.set("not_visible_here",hidden);evidence.set("not_visible_count",V::makeNum((double)count));}}
    if(sectionAxis>=0){V section=V::makeObj();section.set("axis",V::makeStr(std::string(1,(char)('x'+sectionAxis))));section.set("offset_mm",V::makeNum(sectionOffset));section.set("shown",V::makeStr("The half towards the viewer is removed. Flat orange is cut solid material; a mesh or open surface has no cut face."));evidence.set("section",section);}
    if(motion){V row=V::makeObj();row.set("name",*motionArg);row.set("duration_s",V::makeNum(motion->frames().duration));row.set("fps",V::makeNum(motion->frames().fps));row.set("pose",V::makeStr("nearest earlier baked frame; float32 display pose"));row.set("instants",instants);row.set("frames",motion->source());evidence.set("motion",row);}
    evidence.set("appearance",V::makeStr("authored_body_and_face_color_opacity_emission"));evidence.set("emission_sample",V::makeStr("steady"));evidence.set("transparency",V::makeStr("sorted_triangles"));evidence.set("textures_and_stamps",V::makeBool(!tinted));evidence.set("media_time_s",V::makeNum(appearance.mediaTimeS));evidence.set("appearance_surfaces",surfaces);
    evidence.set("appearance_scope",V::makeStr("triplanar_textures_procedural_patterns_surface_stamps_no_bump_no_plane_stamps"));evidence.set("shading",V::makeStr("smooth_vertex_normals_except_legacy_extrude_sketch_cut_notched_tube"));
    evidence.set("lines",V::makeStr("part outlines, silhouettes, sharp corners and B-rep face boundaries (faint where faces are tangent)"));
    std::set<u64> definitions;for(const auto& scene:scenes)for(const auto& owner:scene.owners)definitions.insert(owner.feature);out.features.assign(definitions.begin(),definitions.end());out.view=view;return out;
}
}
