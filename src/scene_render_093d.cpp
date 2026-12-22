#include "scene_render_093d.hpp"
#include "ark/assembly.hpp"
#include "ark/snapshot_032d.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <stdexcept>
namespace ark::scene_render {
namespace {
using V=arkjson::Value;
double srgbToLinear(double v){v=std::clamp(v,0.,1.);return v<=.04045?v/12.92:std::pow((v+.055)/1.055,2.4);}
double linearToSrgb(double v){v=std::max(v,0.);v=v*(1+v/4)/(1+v);return v<=.0031308?12.92*v:1.055*std::pow(v,1/2.4)-.055;}
struct Look {Vec3 dir[3],tint[3];double power[3]{},ambient=.4,rim=.2,outline=.3;bool creases=false;};
Look lookPreset(const std::string& name,Vec3 right,Vec3 up,Vec3 back){
    auto L=[&](double a,double b,double c){return (right*a+up*b+back*c).normalized();};Look k;k.tint[0]={1,.97,.92};k.tint[1]={.86,.92,1};k.tint[2]={1,1,1};
    if(name=="soft"){k.dir[0]=L(-.3,.8,.6);k.dir[1]=L(.6,.3,.7);k.dir[2]=L(0,.5,-.8);k.power[0]=.95;k.power[1]=.70;k.power[2]=.25;k.ambient=.62;k.rim=.10;k.outline=.18;}
    else if(name=="dramatic"){k.dir[0]=L(-.9,.55,.25);k.dir[1]=L(.6,-.2,.4);k.dir[2]=L(.55,.5,-.7);k.power[0]=2.3;k.power[1]=.12;k.power[2]=1.3;k.ambient=.10;k.rim=.35;k.outline=.30;}
    else if(name=="technical"){k.dir[0]=L(-.4,.7,.6);k.dir[1]=L(.5,.3,.7);k.dir[2]=L(0,.6,-.7);k.power[0]=.85;k.power[1]=.55;k.power[2]=0;k.ambient=.55;k.rim=0;k.outline=1;k.creases=true;}
    // Even light from the viewer's side: every visible face keeps a readable tone.
    else if(name=="inspect"){k.dir[0]=L(-.45,.75,.65);k.dir[1]=L(.75,.10,.55);k.dir[2]=L(0,.4,-.9);k.power[0]=1.15;k.power[1]=.40;k.power[2]=.15;k.ambient=.46;k.rim=.04;k.outline=.85;}
    else{k.dir[0]=L(-.5,.8,.6);k.dir[1]=L(.7,.2,.5);k.dir[2]=L(0,.4,-.9);k.power[0]=1.45;k.power[1]=.45;k.power[2]=.65;k.ambient=.32;k.rim=.18;k.outline=.30;}
    return k;
}
// The producer's B-rep face of each display triangle; empty for sampled meshes.
std::vector<int> facePatches(const Body& body,const Mesh& mesh){
    const auto* metadata=body.nativeData.meshMetadata();const auto* spans=metadata?metadata->find("face_spans"):nullptr;
    if(!spans||spans->t!=V::Arr)return {};
    std::vector<int> out(mesh.triCount(),-1);
    for(size_t i=0;i<spans->arr.size();++i){const auto& span=spans->arr[i];if(span.t!=V::Arr||span.arr.size()!=2||span.arr[0].t!=V::Num||span.arr[1].t!=V::Num)return {};
        const double first=span.arr[0].num,count=span.arr[1].num;if(!(first>=0)||!(count>=0)||first+count>(double)out.size())return {};
        std::fill(out.begin()+(std::ptrdiff_t)first,out.begin()+(std::ptrdiff_t)(first+count),(int)i);}
    return out;
}
}
void Scene::clear(){triangles.clear();materials.clear();owners.clear();bounds=AABB{};}
bool Scene::add(const Document& d,const Body& body,const AssemblyPlacement& p,SnapshotAppearanceOptions044B& appearance,const Mesh* override_){
    const Mesh* mesh=override_;
    if(!mesh){auto found=meshes_.find(p.feature);if(found==meshes_.end())found=meshes_.emplace(p.feature,body.tessellate(d.tessOpt)).first;mesh=&found->second;}
    const Mesh& m=*mesh;if(!m.triCount())return false;
    if(triangles.size()+m.triCount()>2000000)throw std::runtime_error("VISUALIZE_CAPACITY: more than 2000000 display triangles; hide occurrences or render a smaller selection");
    const auto* feature=d.find(p.feature);const Appearance look=feature?resolvedAppearance(d,*feature):Appearance{};
    std::vector<SnapshotMaterial> own;const std::vector<SnapshotMaterial>* style=nullptr;const std::vector<int>* patch=nullptr;
    if(override_){SnapshotMaterial base;base.color=look.baseColor;base.opacity=look.opacity;base.emission=look.emissionColor;base.emissionIntensity=look.emissionIntensity;own.assign(m.triCount(),base);style=&own;}
    else{
        auto found=styles_.find(p.feature);if(found==styles_.end())found=styles_.emplace(p.feature,snapshotBodyMaterials(d,body,m,&appearance)).first;style=&found->second;
        auto faces=patches_.find(p.feature);if(faces==patches_.end())faces=patches_.emplace(p.feature,facePatches(body,m)).first;if(faces->second.size()==m.triCount())patch=&faces->second;
    }
    const size_t first=materials.size();materials.insert(materials.end(),style->begin(),style->end());placeSnapshotMaterials044B(materials,first,p.world);
    const bool normals=m.nrm.size()==m.pos.size();
    // Studio draws these sampled or welded planar meshes as hard surfaces: their
    // averaged normals would bend flat walls.
    const bool hard=hardSampledWalls&&feature&&(feature->type==FeatureType::Extrude||feature->type==FeatureType::SketchCut||feature->type==FeatureType::NotchedTube);
    const auto* report=body.nativeData.find("report");const auto* solids=report?report->find("solids"):nullptr;
    owners.push_back({p.node,p.feature,p.copy,p.name,solids?solids->t==V::Num&&solids->num>=1:!body.kind.empty()});
    for(size_t t=0;t<m.triCount();++t){Triangle tri;for(int k=0;k<3;++k){const size_t v=(size_t)m.idx[t*3+k]*3;tri.p[k]=p.world.transformPoint({m.pos[v],m.pos[v+1],m.pos[v+2]});if(normals)tri.n[k]=p.world.transformDir({m.nrm[v],m.nrm[v+1],m.nrm[v+2]}).normalized();bounds.grow(tri.p[k]);}
        tri.face=(tri.p[1]-tri.p[0]).cross(tri.p[2]-tri.p[0]);if(tri.face.lensq()<1e-24)continue;tri.face=tri.face.normalized();
        // Smooth normals averaged across a sharp CAD edge (box corners) fall back to the face normal per vertex.
        for(auto& n:tri.n)if(hard||!normals||n.lensq()<.5||std::fabs(n.dot(tri.face))<.866)n=tri.face;else if(n.dot(tri.face)<0)n=-n;
        tri.owner=(int)owners.size()-1;tri.material=first+t;tri.patch=patch?(*patch)[t]:-1;tri.metallic=(float)look.metallic;tri.roughness=(float)std::clamp(look.roughness,.05,1.);triangles.push_back(tri);}
    return true;
}
Camera fitCamera(Camera camera,const AABB& bounds,int width,int height,const Region& region){
    if(!(camera.direction.lensq()>1e-20)||!(camera.up.lensq()>1e-20))throw std::runtime_error("VISUALIZE_INVALID: camera direction and up must be nonzero");
    camera.direction=camera.direction.normalized();if(!(camera.direction.cross(camera.up.normalized()).lensq()>1e-10))throw std::runtime_error("VISUALIZE_INVALID: camera direction and up cannot be parallel");
    const Vec3 right=camera.up.cross(camera.direction).normalized(),up=camera.direction.cross(right),forward=-camera.direction;
    const double halfW=(region.x1-region.x0)/2*region.margin,halfH=(region.y1-region.y0)/2*region.margin,fy=(height/2.)/std::tan(camera.fovDeg*K_PI/360);(void)width;
    double need=0,maxX=1e-9,maxY=1e-9,nearest=1e300;for(int corner=0;corner<8;++corner){const Vec3 c{corner&1?bounds.mx.x:bounds.mn.x,corner&2?bounds.mx.y:bounds.mn.y,corner&4?bounds.mx.z:bounds.mn.z};const Vec3 rel=c-camera.target;const double x=rel.dot(right),y=rel.dot(up),z=rel.dot(forward);
        need=std::max({need,fy*std::fabs(x)/halfW-z,fy*std::fabs(y)/halfH-z});maxX=std::max(maxX,std::fabs(x));maxY=std::max(maxY,std::fabs(y));nearest=std::min(nearest,z);}
    if(!camera.fixedDistance)camera.distance=std::max(need,-nearest+bounds.diagonal()*.05+1e-3);
    if(camera.orthographic){if(!(camera.pixelsPerMm>0))camera.pixelsPerMm=std::min(halfW/maxX,halfH/maxY);if(!camera.fixedDistance)camera.distance=bounds.diagonal()*2+1;}
    else camera.pixelsPerMm=0;
    camera.up=up;return camera;
}
Frame render(const Scene& scene,const Camera& camera,int W,int H,const Region& region,const Style& style){
    Frame out;out.camera=camera;const auto& tris=scene.triangles;std::vector<std::atomic<bool>> touched(scene.owners.size());const auto& materials=scene.materials;const int samples=style.samples;
    const Vec3 direction=camera.direction,up=camera.up,right=up.cross(direction).normalized(),forward=-direction;const bool ortho=camera.orthographic;
    const double cx=(region.x0+region.x1)/2,cy=(region.y0+region.y1)/2,fy=(H/2.)/std::tan(camera.fovDeg*K_PI/360),orthoScale=camera.pixelsPerMm;
    const Vec3 eye=camera.target+direction*camera.distance;const double nearPlane=ortho?-1e300:std::max(1e-6,camera.distance*1e-4);
    auto project=[&](Vec3 p,double& x,double& y,double& z){const Vec3 rel=p-eye;z=rel.dot(forward);if(!ortho&&z<=nearPlane)return false;if(ortho){x=cx+orthoScale*rel.dot(right);y=cy-orthoScale*rel.dot(up);}else{x=cx+fy*rel.dot(right)/z;y=cy-fy*rel.dot(up)/z;}return true;};
    // Progressive supersampling: jittered passes over one deferred G-buffer, averaged in display space.
    const Look look=lookPreset(style.lighting,right,up,direction);const bool dark=style.background=="dark",white=style.background=="white";
    const Vec3 bgTop=dark?Vec3{.115,.140,.155}:white?Vec3{1,1,1}:Vec3{.93,.94,.96},bgBottom=dark?Vec3{.070,.086,.096}:white?Vec3{1,1,1}:Vec3{.80,.83,.87};
    const size_t pixels=(size_t)W*H;std::vector<int> triAt(pixels);out.owner.assign(pixels,-1);std::vector<float> depth(pixels),w0(pixels),w1(pixels);std::vector<double> accum(pixels*3,0.);std::vector<Vec3> color(pixels),lined;std::vector<float> occlusion;
    // Screen positions do not depend on the sample jitter, so each triangle is projected once.
    struct Screen {double x[3],y[3],z[3],area=0;int firstRow=0,lastRow=-1;};std::vector<Screen> screen(tris.size());
    parallel_for(0,(i64)tris.size(),4096,[&](i64 begin,i64 end){for(size_t t=(size_t)begin;t<(size_t)end;++t){auto& s=screen[t];bool visible=true;for(int k=0;k<3&&visible;++k)visible=project(tris[t].p[k],s.x[k],s.y[k],s.z[k]);if(!visible)continue;
        s.area=(s.x[1]-s.x[0])*(s.y[2]-s.y[0])-(s.x[2]-s.x[0])*(s.y[1]-s.y[0]);if(std::fabs(s.area)<1e-12)continue;
        const double top=std::max(0.,std::floor(std::min({s.y[0],s.y[1],s.y[2]})-1)),bottom=std::min(H-1.,std::ceil(std::max({s.y[0],s.y[1],s.y[2]})+1));if(top<=bottom){s.firstRow=(int)top;s.lastRow=(int)bottom;}}});
    std::vector<size_t> opaque,translucent;for(size_t t=0;t<tris.size();++t)if(screen[t].lastRow>=0)(materials[tris[t].material].opacity>=1?opaque:translucent).push_back(t);
    const Section& section=style.section;const Vec3 cut=section.active?section.normal.normalized():Vec3{};
    // Rows [rowBegin,rowEnd) of one triangle. A pixel belongs to one band and every
    // band visits the triangles in the same order, so banding does not change pixels.
    auto raster=[&](size_t t,double jx,double jy,int rowBegin,int rowEnd,auto&& write){const auto& s=screen[t];const double* sx=s.x;const double* sy=s.y;const double* sz=s.z;const double area=s.area;
        const double left=std::max(0.,std::floor(std::min({sx[0],sx[1],sx[2]})-1)),rightmost=std::min(W-1.,std::ceil(std::max({sx[0],sx[1],sx[2]})+1));if(left>rightmost)return;
        const int minX=(int)left,maxX=(int)rightmost,minY=std::max(rowBegin,s.firstRow),maxY=std::min(rowEnd-1,s.lastRow);
        for(int y=minY;y<=maxY;++y)for(int x=minX;x<=maxX;++x){const double px=x+.5+jx,py=y+.5+jy,e0=((sx[1]-px)*(sy[2]-py)-(sx[2]-px)*(sy[1]-py))/area,e1=((sx[2]-px)*(sy[0]-py)-(sx[0]-px)*(sy[2]-py))/area,e2=1-e0-e1;if(e0<-1e-9||e1<-1e-9||e2<-1e-9)continue;
            double z,a,b;if(ortho){z=e0*sz[0]+e1*sz[1]+e2*sz[2];a=e0;b=e1;}else{const double iz=e0/sz[0]+e1/sz[1]+e2/sz[2];z=1/iz;a=e0/sz[0]*z;b=e1/sz[1]*z;}
            if(section.active){const auto& p=tris[t].p;if((p[0]*a+p[1]*b+p[2]*(1-a-b)).dot(cut)>section.offset)continue;}
            write(x,y,z,a,b);}};
    auto viewDir=[&](Vec3 P){return ortho?direction:(eye-P).normalized();};
    // Behind a section the first inner wall seen is material: it is drawn flat, as the cut face.
    auto cutFace=[&](size_t t,double a,double b){const auto& tri=tris[t];if(!section.active||!scene.owners[(size_t)tri.owner].closed)return false;return tri.face.dot(viewDir(tri.p[0]*a+tri.p[1]*b+tri.p[2]*(1-a-b)))<0;};
    auto shade=[&](size_t t,double a,double b,Vec3& result)->double{const auto& tri=tris[t];const auto& m=materials[tri.material];const double c=1-a-b;const Vec3 P=tri.p[0]*a+tri.p[1]*b+tri.p[2]*c;Vec3 N=(tri.n[0]*a+tri.n[1]*b+tri.n[2]*c).normalized();
        const Vec3 Vd=viewDir(P);Vec3 face=tri.face;
        if(section.active&&scene.owners[(size_t)tri.owner].closed&&face.dot(Vd)<0){result={.86,.42,.30};return 1;}
        if(face.dot(Vd)<0)face=-face;if(N.lensq()<.5)N=face;if(N.dot(face)<0)N=-N;if(N.dot(Vd)<0)N=(N-Vd*(2*N.dot(Vd))).normalized();
        const Vec3 own=style.tints.empty()?m.color:style.tints[(size_t)tri.owner];
        const Vec3 srgb=m.shader&&style.tints.empty()?m.shader->shade(P,N,m.color):own;const Vec3 base{srgbToLinear(srgb.x),srgbToLinear(srgb.y),srgbToLinear(srgb.z)};const double metal=tri.metallic,rough=tri.roughness;
        const Vec3 f0=Vec3{.04,.04,.04}*(1-metal)+base*metal;const double shin=std::clamp(2/(rough*rough*rough*rough+1e-4)-2,2.,2048.);const double hemi=N.z*.5+.5;
        Vec3 lit=Vec3{base.x*(.55+.45*hemi),base.y*(.53+.47*hemi),base.z*(.50+.50*hemi)}*(look.ambient*(1-.6*metal));
        for(int k=0;k<3;++k){if(look.power[k]<=0)continue;const Vec3 L=look.dir[k];const double ndl=std::max(N.dot(L),0.);if(ndl<=0)continue;const Vec3 Hh=(L+Vd).normalized();const double spec=std::pow(std::max(N.dot(Hh),0.),shin)*(shin+8)/(8*K_PI)*.25;
            const Vec3 term=base*((1-metal)*ndl)+f0*(spec*ndl);lit+=Vec3{term.x*look.tint[k].x,term.y*look.tint[k].y,term.z*look.tint[k].z}*look.power[k];}
        lit+=Vec3{1,1,1}*(std::pow(1-std::max(N.dot(Vd),0.),3)*look.rim);lit+=m.emission*std::max(m.emissionIntensity,0.);
        result={linearToSrgb(lit.x),linearToSrgb(lit.y),linearToSrgb(lit.z)};return std::clamp(m.opacity,0.,1.);};
    const int grid=(int)std::lround(std::sqrt((double)samples));const Vec3 ink{.07,.08,.09};
    const i64 bandRows=std::max<i64>(4,1+(H-1)/(2*(i64)std::max(1u,ThreadPool::get().workers())));
    auto rows=[&](auto&& body){parallel_for(0,H,bandRows,[&](i64 begin,i64 end){body((int)begin,(int)end);});};
    // Darkness of the line between pixels i and j (0: no line), and the pixel it is drawn on.
    auto edge=[&](size_t i,size_t j,size_t& at)->double{const int a=triAt[i],b=triAt[j];if(a<0&&b<0)return 0;const int oa=a<0?-1:tris[(size_t)a].owner,ob=b<0?-1:tris[(size_t)b].owner;double alpha=oa!=ob?look.outline:0;
        if(!(alpha>0)&&a>=0&&b>=0){
            const bool cutA=cutFace((size_t)a,w0[i],w1[i]),cutB=cutFace((size_t)b,w0[j],w1[j]);if(cutA&&cutB)return 0; // one flat cut face: what lies behind it is not visible
            if(cutA!=cutB)alpha=look.outline;else
            if(std::fabs(depth[i]-depth[j])>.02*std::max(depth[i],depth[j])||(look.creases&&a!=b&&tris[(size_t)a].face.dot(tris[(size_t)b].face)<std::cos(35*K_PI/180)))alpha=look.outline*.7;
            else if(style.faceEdges&&a!=b){const auto& ta=tris[(size_t)a];const auto& tb=tris[(size_t)b];
                const Vec3 na=(ta.n[0]*w0[i]+ta.n[1]*w1[i]+ta.n[2]*(1-w0[i]-w1[i])).normalized(),nb=(tb.n[0]*w0[j]+tb.n[1]*w1[j]+tb.n[2]*(1-w0[j]-w1[j])).normalized();const double c=na.dot(nb);
                if(c<std::cos(25*K_PI/180))alpha=look.outline*.75;                                      // sharp corner
                else if(ta.patch>=0&&ta.patch!=tb.patch)alpha=c<std::cos(8*K_PI/180)?look.outline*.5:look.outline*.22;}} // B-rep face boundary; faint where tangent
        if(!(alpha>0))return 0;
        at=a<0?j:b<0?i:depth[i]<=depth[j]?i:j;return alpha;};
    for(int pass=0;pass<samples;++pass){const double jx=grid>1?((pass%grid)+.5)/grid-.5:0,jy=grid>1?((pass/grid)+.5)/grid-.5:0;
        std::fill(triAt.begin(),triAt.end(),-1);std::fill(depth.begin(),depth.end(),std::numeric_limits<float>::infinity());
        rows([&](int begin,int end){for(size_t t:opaque)if(screen[t].lastRow>=begin&&screen[t].firstRow<end)raster(t,jx,jy,begin,end,[&](int x,int y,double z,double a,double b){const size_t i=(size_t)y*W+x;
                // Coincident faces of two parts: the first part keeps the pixel, so the shared plane reads as one surface instead of noise.
                if(style.faceEdges&&triAt[i]>=0&&tris[(size_t)triAt[i]].owner!=tris[t].owner&&std::fabs(z-depth[i])<=2e-5*std::fabs(depth[i])){
                    // In a section the cut material of one part lies in front of the wall it touches.
                    if(!cutFace(t,a,b)||cutFace((size_t)triAt[i],w0[i],w1[i]))return;}
                else if(!(z<depth[i]))return;
                {depth[i]=(float)z;triAt[i]=(int)t;w0[i]=(float)a;w1[i]=(float)b;}});
            for(int y=begin;y<end;++y){const double v=(double)y/std::max(H-1,1);const Vec3 bg=bgTop*(1-v)+bgBottom*v;for(int x=0;x<W;++x){const size_t i=(size_t)y*W+x;if(triAt[i]<0)color[i]=bg;else shade((size_t)triAt[i],w0[i],w1[i],color[i]);}}});
        if(style.occlusion>0){
            // Screen-space occlusion from the first pass: how much of the hemisphere above
            // each visible point is blocked by nearby drawn surfaces.
            if(pass==0){occlusion.assign(pixels,0.f);const double reach=std::max(scene.bounds.diagonal()*.035,1e-6);
                auto point=[&](int x,int y,double z){const double ux=(x+.5+jx-cx),uy=(cy-(y+.5+jy));return ortho?eye+right*(ux/orthoScale)+up*(uy/orthoScale)+forward*z:eye+(right*(ux/fy)+up*(uy/fy)+forward)*z;};
                rows([&](int begin,int end){static const double angles[8]={.2,.985,1.771,2.556,3.342,4.127,4.912,5.698};
                    for(int y=begin;y<end;++y)for(int x=0;x<W;++x){const size_t i=(size_t)y*W+x;const int t=triAt[i];if(t<0||cutFace((size_t)t,w0[i],w1[i]))continue;const auto& tri=tris[(size_t)t];const double z=depth[i];const Vec3 P=point(x,y,z);Vec3 N=(tri.n[0]*w0[i]+tri.n[1]*w1[i]+tri.n[2]*(1-w0[i]-w1[i])).normalized();if(N.dot(viewDir(P))<0)N=-N;
                        const double radius=std::clamp(reach*(ortho?orthoScale:fy/std::max(z,1e-9)),3.,48.);double sum=0;
                        for(double angle:angles){double best=0;const double dx=std::cos(angle),dy=std::sin(angle);
                            for(double step:{.2,.45,.7,1.}){const int sx=x+(int)std::lround(dx*radius*step),sy=y+(int)std::lround(dy*radius*step);if(sx<0||sy<0||sx>=W||sy>=H)break;const size_t j=(size_t)sy*W+sx;if(triAt[j]<0)continue;const Vec3 d=point(sx,sy,depth[j])-P;const double length=d.len();if(length<1e-9||length>reach*1.6)continue;
                                best=std::max(best,(d.dot(N)/length-.12)*(1-length/(reach*1.6)));}
                            sum+=best;}
                        occlusion[i]=(float)std::clamp(sum/8*2.2,0.,1.);}});}
            rows([&](int begin,int end){for(int y=begin;y<end;++y)for(int x=0;x<W;++x){const size_t i=(size_t)y*W+x;if(triAt[i]>=0&&occlusion[i]>0)color[i]=color[i]*(1-style.occlusion*occlusion[i]);}});
        }
        if(look.outline>0){
            // Each pixel gathers its own lines, in the order of a serial right/down sweep.
            lined=color;rows([&](int begin,int end){for(int y=begin;y<end;++y)for(int x=0;x<W;++x){const size_t i=(size_t)y*W+x;size_t at=0;auto draw=[&](size_t from,size_t to){const double alpha=edge(from,to,at);if(alpha>0&&at==i)lined[i]=lined[i]*(1-alpha)+ink*alpha;};
                if(y>0)draw(i-W,i);if(x>0)draw(i-1,i);if(x+1<W)draw(i,i+1);if(y+1<H)draw(i,i+W);}});
            color.swap(lined);}
        if(!translucent.empty()){std::vector<std::pair<double,size_t>> order;for(size_t t:translucent){const Vec3 c=(tris[t].p[0]+tris[t].p[1]+tris[t].p[2])/3.;order.push_back({(c-eye).dot(forward),t});}std::sort(order.begin(),order.end(),[](const auto& a,const auto& b){return a.first>b.first;});
            rows([&](int begin,int end){for(const auto& [z,t]:order)if(screen[t].lastRow>=begin&&screen[t].firstRow<end)raster(t,jx,jy,begin,end,[&](int x,int y,double zz,double a,double b){const size_t i=(size_t)y*W+x;if(zz>=depth[i])return;Vec3 c;const double alpha=shade(t,a,b,c);color[i]=color[i]*(1-alpha)+c*alpha;if(alpha>0)touched[(size_t)tris[t].owner].store(true,std::memory_order_relaxed);});});}
        if(pass==0)for(size_t i=0;i<pixels;++i)out.owner[i]=triAt[i]<0?-1:tris[(size_t)triAt[i]].owner;
        for(size_t i=0;i<pixels;++i){accum[i*3]+=color[i].x;accum[i*3+1]+=color[i].y;accum[i*3+2]+=color[i].z;}}
    out.drawn.assign(scene.owners.size(),false);for(size_t i=0;i<touched.size();++i)out.drawn[i]=touched[i].load();for(int owner:out.owner)if(owner>=0)out.drawn[(size_t)owner]=true;
    Image& image=out.image;image.w=W;image.h=H;image.px.resize(pixels*3);for(size_t i=0;i<pixels*3;++i)image.px[i]=(u8)std::clamp(std::lround(accum[i]/samples*255),0l,255l);
    return out;
}
}
