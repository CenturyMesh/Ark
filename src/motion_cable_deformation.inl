// Display-only deformation of an already accepted, round native cable mesh.
namespace cable_skin {
constexpr size_t steps=16;
constexpr size_t maxAnchors=34;
constexpr size_t maxStations=1+(maxAnchors-1)*steps;

void need(bool valid,const char* message){if(!valid)throw std::runtime_error(message);}
const V& field(const V& object,const char* key){
    const auto* value=object.find(key);need(value!=nullptr,"incomplete native cable evidence");return *value;
}
Vec3 point(const V& row){
    need(row.t==V::Arr&&row.arr.size()==3,"invalid cable coordinate");
    for(const auto& item:row.arr)need(item.t==V::Num&&std::isfinite(item.num),"invalid cable coordinate");
    return {row.arr[0].num,row.arr[1].num,row.arr[2].num};
}
bool rigid(const Mat4& m){
    for(auto x:m.m)if(!std::isfinite(x)||std::abs(x)>1e8)return false;
    const Vec3 x=m.transformDir({1,0,0}),y=m.transformDir({0,1,0}),z=m.transformDir({0,0,1});
    return std::abs(m.m[3])+std::abs(m.m[7])+std::abs(m.m[11])+std::abs(m.m[15]-1)<1e-8 &&
           std::abs(x.lensq()-1)<1e-7&&std::abs(y.lensq()-1)<1e-7&&std::abs(z.lensq()-1)<1e-7&&
           std::abs(x.dot(y))<1e-7&&std::abs(y.dot(z))<1e-7&&std::abs(z.dot(x))<1e-7&&x.cross(y).dot(z)>.999999;
}
bool same(const Mat4& a,const Mat4& b,double epsilon){
    for(int i=0;i<16;++i)if(!std::isfinite(a.m[i])||!std::isfinite(b.m[i])||std::abs(a.m[i]-b.m[i])>epsilon)return false;
    return true;
}
Quat rotation(const Mat4& m){
    const auto& a=m.m;Quat q;
    const double trace=a[0]+a[5]+a[10];
    if(trace>0){const double s=2*std::sqrt(trace+1);q={s/4,(a[6]-a[9])/s,(a[8]-a[2])/s,(a[1]-a[4])/s};}
    else if(a[0]>=a[5]&&a[0]>=a[10]){const double s=2*std::sqrt(1+a[0]-a[5]-a[10]);q={(a[6]-a[9])/s,s/4,(a[4]+a[1])/s,(a[8]+a[2])/s};}
    else if(a[5]>=a[10]){const double s=2*std::sqrt(1+a[5]-a[0]-a[10]);q={(a[8]-a[2])/s,(a[4]+a[1])/s,s/4,(a[9]+a[6])/s};}
    else {const double s=2*std::sqrt(1+a[10]-a[0]-a[5]);q={(a[1]-a[4])/s,(a[8]+a[2])/s,(a[9]+a[6])/s,s/4};}
    q.normalize();return q;
}
Quat blend(Quat a,Quat b,double t){
    if(a.w*b.w+a.x*b.x+a.y*b.y+a.z*b.z<0)b={-b.w,-b.x,-b.y,-b.z};
    Quat result{a.w+(b.w-a.w)*t,a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.z+(b.z-a.z)*t};
    result.normalize();return result;
}
Quat align(Vec3 a,Vec3 b){
    const double dot=std::clamp(a.dot(b),-1.,1.);
    if(dot<-.9999999){
        const auto axis=a.cross(std::abs(a.x)<.7?Vec3{1,0,0}:Vec3{0,1,0}).normalized();
        return {0,axis.x,axis.y,axis.z};
    }
    const auto axis=a.cross(b);Quat q{1+dot,axis.x,axis.y,axis.z};q.normalize();return q;
}
Mat4 atStation(Quat rotation,Vec3 rest,Vec3 moved){
    Mat4 m;
    const Vec3 x=rotation.rotate({1,0,0}),y=rotation.rotate({0,1,0}),z=rotation.rotate({0,0,1});
    m.m[0]=x.x;m.m[1]=x.y;m.m[2]=x.z;m.m[4]=y.x;m.m[5]=y.y;m.m[6]=y.z;m.m[8]=z.x;m.m[9]=z.y;m.m[10]=z.z;
    const auto shift=moved-m.transformDir(rest);m.m[12]=shift.x;m.m[13]=shift.y;m.m[14]=shift.z;return m;
}

// The accepted native spline interpolates the anchors at cumulative chord
// parameters. Solve its display centreline in O(anchor count). Clamped end
// derivatives come from the first/last four points (or the available points).
// Bind compares this result with the producer's stored B-spline at each station.
struct AnchorSpline {
    size_t count=0;
    std::array<Vec3,maxAnchors> points, derivatives;
    std::array<double,maxAnchors> parameters{};
    Vec3 endDerivative(size_t first,size_t length,size_t at)const{
        double weights[4]{};
        for(size_t j=0;j<length;++j){
            double denominator=1;
            for(size_t k=0;k<length;++k)if(k!=j)denominator*=parameters[first+j]-parameters[first+k];
            weights[j]=1/denominator;
        }
        Vec3 derivative{};
        for(size_t j=0;j<length;++j)if(j!=at){
            const double coeff=weights[j]/(weights[at]*(parameters[first+at]-parameters[first+j]));
            derivative=derivative+(points[first+j]-points[first+at])*coeff;
        }
        return derivative;
    }
    bool prepare(){
        if(count<2||count>maxAnchors)return false;
        for(size_t i=1;i<count;++i){
            for(size_t j=0;j<i;++j)if((points[i]-points[j]).lensq()<1e-8)return false;
            parameters[i]=parameters[i-1]+(points[i]-points[i-1]).len();
        }
        if(parameters[count-1]>100000)return false;
        const size_t side=std::min<size_t>(4,count);
        derivatives[0]=endDerivative(0,side,0);
        derivatives[count-1]=endDerivative(count-side,side,side-1);
        std::array<double,maxAnchors> upper{};
        for(size_t i=1;i+1<count;++i){
            const double h0=parameters[i]-parameters[i-1],h1=parameters[i+1]-parameters[i];
            const double pivot=2*(h0+h1)-h1*upper[i-1];
            upper[i]=h0/pivot;
            const Vec3 rhs=((points[i]-points[i-1])*(h1/h0)+(points[i+1]-points[i])*(h0/h1))*3;
            derivatives[i]=(rhs-derivatives[i-1]*h1)/pivot;
        }
        for(size_t i=count-2;i>0;--i)derivatives[i]=derivatives[i]-derivatives[i+1]*upper[i];
        return true;
    }
    void at(size_t i,double t,Vec3& point,Vec3& tangent)const{
        const double t2=t*t,t3=t2*t,h=parameters[i+1]-parameters[i];
        const Vec3 delta=points[i+1]-points[i],a=derivatives[i]*h,b=derivatives[i+1]*h;
        point=points[i]+delta*(3*t2-2*t3)+a*(t3-2*t2+t)+b*(t3-t2);
        tangent=delta*(6*t-6*t2)+a*(3*t2-4*t+1)+b*(3*t2-2*t);
    }
};

struct Spine {
    struct Branch {AABB box;size_t first,last,left=0,right=0;};
    std::vector<Vec3> points;
    std::vector<double> parameter;
    NurbsCurve curve;
    std::vector<Branch> branches;
    size_t build(size_t first,size_t last){
        Branch b{};b.first=first;b.last=last;
        for(size_t i=first;i<=last;++i)b.box.grow(points[i]);
        const size_t index=branches.size();branches.push_back(b);
        if(last-first>6){
            const auto middle=first+(last-first)/2;
            const size_t left=build(first,middle),right=build(middle,last);
            branches[index].left=left;branches[index].right=right;
        }
        return index;
    }
    static double distanceSquared(const AABB& b,Vec3 p){
        auto axis=[](double n,double a,double c){return n<a?a-n:n>c?n-c:0.;};
        return Vec3{axis(p.x,b.mn.x,b.mx.x),axis(p.y,b.mn.y,b.mx.y),axis(p.z,b.mn.z,b.mx.z)}.lensq();
    }
    void nearest(size_t index,Vec3 p,double& best,double& at)const{
        const auto& b=branches[index];
        if(b.left){
            const double left=distanceSquared(branches[b.left].box,p),right=distanceSquared(branches[b.right].box,p);
            if(left<right){if(left<best)nearest(b.left,p,best,at);if(right<best)nearest(b.right,p,best,at);}
            else{if(right<best)nearest(b.right,p,best,at);if(left<best)nearest(b.left,p,best,at);}
            return;
        }
        for(size_t i=b.first;i<b.last;++i){
            const Vec3 v=points[i+1]-points[i];const double t=std::clamp((p-points[i]).dot(v)/v.lensq(),0.,1.);
            const double distance=(p-points[i]-v*t).lensq();
            if(distance<best){best=distance;at=parameter[i]+t*(parameter[i+1]-parameter[i]);}
        }
    }
    double locate(Vec3 p)const{double best=std::numeric_limits<double>::infinity(),at=0;nearest(0,p,best,at);return at;}

};
Spine readSpine(const V& value){
    need(field(value,"kind").asStr()=="nonrational_bspline","unsupported native spline");
    const auto& degree=field(value,"degree");need(degree.t==V::Num&&degree.num>=1&&degree.num<=3&&degree.num==std::floor(degree.num),"unsupported native spline degree");
    NurbsCurve curve;curve.p=static_cast<int>(degree.num);
    const auto& poles=field(value,"poles_mm"),&knots=field(value,"knots"),&mults=field(value,"multiplicities");
    need(poles.t==V::Arr&&poles.arr.size()>=static_cast<size_t>(curve.p+1)&&poles.arr.size()<=102&&knots.t==V::Arr&&knots.arr.size()>=2&&knots.arr.size()<=maxAnchors&&mults.t==V::Arr&&mults.arr.size()==knots.arr.size(),"unsupported native spline dimensions");
    for(const auto& pole:poles.arr)curve.P.push_back(point(pole));
    for(size_t k=0;k<knots.arr.size();++k){
        const auto& t=knots.arr[k],&n=mults.arr[k];
        need(t.t==V::Num&&std::isfinite(t.num)&&(!k||t.num>knots.arr[k-1].num)&&n.t==V::Num&&n.num==std::floor(n.num)&&n.num>=1&&n.num<=curve.p+1,"invalid native spline knots");
        curve.U.insert(curve.U.end(),static_cast<size_t>(n.num),t.num);
    }
    need(curve.U.size()==curve.P.size()+curve.p+1&&curve.tmin()==knots.arr.front().num&&curve.tmax()==knots.arr.back().num,"unclamped native spline");
    Spine s;s.curve=std::move(curve);
    auto append=[&](double t){
        const auto p=s.curve.eval(t);
        if(!s.points.empty()&&(p-s.points.back()).len()<=1e-9)return;
        s.points.push_back(p);s.parameter.push_back(t);
    };
    append(s.curve.tmin());
    for(size_t k=1;k<knots.arr.size();++k)for(size_t j=1;j<=steps;++j){
        const double a=knots.arr[k-1].num,b=knots.arr[k].num;append(j==steps?b:a+(b-a)*j/steps);
    }
    need(s.points.size()>=2,"empty native centerline");s.build(0,s.points.size()-1);return s;
}
}

struct MotionCableDeformation::Data {
    struct Carrier {u64 node,feature;int copy;Mat4 rest,inverse;};
    struct Weight {std::uint16_t station;float t;};
    MeshSnapshot rest;
    u64 feature=0;
    std::vector<Carrier> carriers;
    std::vector<std::uint8_t> anchors;
    std::vector<Vec3> centres,tangents;
    std::vector<Weight> weights;
};

std::optional<MotionCableDeformation> bindMotionCableDeformation(const Document& d,u64 featureId,const Mesh& mesh,
    const std::vector<AssemblyPlacement>& pose,std::string& reason){
    using namespace cable_skin;
    try{
        const auto* f=d.find(featureId);
        need(f&&f->type==FeatureType::CableRoute&&!f->suppressed,"cable is not an active route");
        const auto& spec=f->nativeSpec;
        need(field(spec,"route_mode").asStr()=="spline"&&!spec.find("profile")&&!spec.find("start_tangent")&&!spec.find("end_tangent")&&!spec.find("roll"),"requires native profile, tangents or roll");
        const auto* obstacles=spec.find("obstacles");
        need(!obstacles||(obstacles->t==V::Arr&&obstacles->arr.empty()),"obstacle route requires native evaluation");
        need(f->manufacturingProcess.isNull() && !spec.find("manufacturing") && !spec.find("twist"),"process-specific route requires native evaluation");
        for(const auto& item:pose)if(item.feature==featureId)
            need(same(item.world,Mat4::identity(),1e-10),"the cable occurrence has a separate world transform");
        const auto foundBody=std::find_if(d.evalBodies.begin(),d.evalBodies.end(),[&](const Body& b){return b.id==featureId;});
        const Body* body=foundBody==d.evalBodies.end()?nullptr:&*foundBody;
        need(body&&body->baked&&body->baked->pos==mesh.pos&&body->baked->idx==mesh.idx&&body->baked->nrm==mesh.nrm,"display mesh is not the native rest mesh");
        need(!mesh.idx.empty()&&!mesh.pos.empty()&&mesh.nrm.size()==mesh.pos.size(),"incomplete native display mesh");
        std::vector<const V*> source{&field(spec,"start")};
        if(const auto* via=spec.find("waypoints")){need(via->t==V::Arr&&via->arr.size()<=32,"invalid spline waypoints");for(const auto& row:via->arr)source.push_back(&row);}
        source.push_back(&field(spec,"end"));
        for(const auto* row:source)if(row->find("node")){const auto* ref=row->find("reference");need(!ref||ref->asStr()=="origin","semantic endpoint requires native evaluation");}
        const auto* report=body->nativeData.find("electronics");
        need(report&&field(*report,"route_mode").asStr()=="spline","missing native cable report");
        auto data=std::make_shared<MotionCableDeformation::Data>();
        // Reuse the producer's expression, occurrence, copy and dependency validation.
        Feature resolved=*f;const auto env=d.buildEnv();
        resolved.nativeSpec=resolveCableBindings031B(*f,env,d,&pose);
        const auto normalized=electronicsRequest(resolved,env);
        const auto& path=field(normalized,"path"),&nativePath=field(*report,"path");
        need(path.arr.size()==source.size()&&nativePath.arr.size()==source.size(),"native cable anchor mismatch");
        auto spine=readSpine(field(*report,"centerline"));
        AnchorSpline restSpline;restSpline.count=source.size();
        for(size_t i=0;i<source.size();++i){
            const Vec3 centre=point(path.arr[i]);
            need(centre.approx(point(nativePath.arr[i]),1e-6),"rest pose differs from the native sweep");
            restSpline.points[i]=centre;
            const auto* node=source[i]->find("node");
            const u64 id=node?static_cast<u64>(node->num):0;
            const int copy=source[i]->find("copy")?static_cast<int>(source[i]->find("copy")->num):0;
            size_t carrier=0;
            for(;carrier<data->carriers.size();++carrier)if(data->carriers[carrier].node==id&&data->carriers[carrier].copy==copy)break;
            if(carrier==data->carriers.size()){
                Mat4 rest;u64 owner=0;
                if(id){const auto at=std::find_if(pose.begin(),pose.end(),[&](const auto& p){return p.node==id&&p.copy==copy;});need(at!=pose.end()&&rigid(at->world),"nonrigid cable carrier");rest=at->world;owner=at->feature;}
                data->carriers.push_back({id,owner,copy,rest,rest.inverted()});
            }
            data->anchors.push_back(static_cast<std::uint8_t>(carrier));
        }
        need(std::any_of(data->carriers.begin(),data->carriers.end(),[](const auto& c){return c.node!=0;}),"cable has no moving bindings");
        need(restSpline.prepare(),"invalid native anchor parameters");
        std::vector<double> stations;
        const double domain=spine.curve.tmax()-spine.curve.tmin();
        for(size_t i=0;i<source.size();++i)
            stations.push_back(spine.curve.tmin()+domain*restSpline.parameters[i]/restSpline.parameters[source.size()-1]);
        const size_t stationCount=(source.size()-1)*steps+1;
        for(size_t k=0;k<stationCount;++k){
            const size_t a=std::min(k/steps,source.size()-2);const double t=double(k-a*steps)/steps;
            const double param=t==1?stations[a+1]:stations[a]+(stations[a+1]-stations[a])*t;
            const auto nativeCentre=spine.curve.eval(param);
            Vec3 centre,tangent;restSpline.at(a,t,centre,tangent);
            need(centre.approx(nativeCentre,1e-6)&&tangent.len()>1e-9,"native cable interpolation outside visual skin domain");
            data->centres.push_back(nativeCentre);data->tangents.push_back(tangent.normalized());
        }
        const auto& start=field(*report,"start_frame"),&end=field(*report,"end_frame");
        const Vec3 axis0=point(field(start,"tangent")),axis1=point(field(end,"tangent"));
        const double radius=field(field(*report,"cross_section"),"radius_mm").asNum();
        const double tol=std::max(2e-6,2e-7*std::max(data->centres.front().len(),data->centres.back().len()));
        auto onCap=[&](Vec3 p,Vec3 centre,Vec3 axis){const auto diff=p-centre;return std::abs(diff.dot(axis))<=tol&&diff.lensq()<=(radius+tol)*(radius+tol);};
        data->weights.reserve(mesh.vertCount());
        for(size_t v=0;v<mesh.pos.size();v+=3){
            const Vec3 p{mesh.pos[v],mesh.pos[v+1],mesh.pos[v+2]};
            if(onCap(p,data->centres.front(),axis0)){data->weights.push_back({0,0});continue;}
            if(onCap(p,data->centres.back(),axis1)){data->weights.push_back({static_cast<std::uint16_t>(data->centres.size()-2),1});continue;}
            const double s=spine.locate(p);
            auto it=std::upper_bound(stations.begin(),stations.end(),s);
            const size_t a=std::min(stations.size()-2,static_cast<size_t>(it-stations.begin()-1));
            const double continuous=std::clamp((s-stations[a])/(stations[a+1]-stations[a]),0.,1.)*steps;
            const auto lower=std::min(steps-1,static_cast<size_t>(continuous));
            data->weights.push_back({static_cast<std::uint16_t>(a*steps+lower),static_cast<float>(continuous-lower)});
        }
        data->rest=body->baked;data->feature=featureId;reason.clear();return MotionCableDeformation(std::move(data));
    }catch(const std::exception& e){reason=e.what();return std::nullopt;}
}

bool sampleMotionCableDeformation(const MotionCableDeformation& skin,const std::vector<AssemblyPlacement>& pose,Mesh& out){
    using namespace cable_skin;
    if(!skin.data_)return false;const auto& d=*skin.data_;
    const Mesh& rest=*d.rest;
    for(const auto& item:pose)if(item.feature==d.feature&&!same(item.world,Mat4::identity(),1e-10))return false;
    std::array<Mat4,maxAnchors> deltas;
    bool common=true,unchanged=true;
    for(size_t i=0;i<d.carriers.size();++i){
        const auto& carrier=d.carriers[i];if(carrier.node){
            const AssemblyPlacement* found=nullptr;
            for(const auto& p:pose)if(p.node==carrier.node&&p.copy==carrier.copy){if(found)return false;found=&p;}
            if(!found||found->feature!=carrier.feature||!rigid(found->world))return false;
            if(!same(found->world,carrier.rest,0)){deltas[i]=found->world*carrier.inverse;unchanged=false;}
        }
        if(i&&!same(deltas[0],deltas[i],1e-10))common=false;
    }
    for(size_t a=0;a<d.anchors.size();++a){
        const auto p=deltas[d.anchors[a]].transformPoint(d.centres[a*steps]);
        if(std::max({std::abs(p.x),std::abs(p.y),std::abs(p.z)})>10000)return false;
    }
    std::array<Mat4,maxStations> frames;
    if(!common){
        std::array<Quat,maxAnchors> rotations;
        for(size_t i=0;i<d.carriers.size();++i)rotations[i]=rotation(deltas[i]);
        AnchorSpline spline;spline.count=d.anchors.size();
        for(size_t a=0;a<spline.count;++a)spline.points[a]=deltas[d.anchors[a]].transformPoint(d.centres[a*steps]);
        if(!spline.prepare())return false;
        for(size_t k=0;k<d.centres.size();++k){
            if(k==0||k+1==d.centres.size()){frames[k]=deltas[d.anchors[k/steps]];continue;}
            const size_t a=k/steps,l=d.anchors[a],r=d.anchors[a+1];
            const double f=double(k%steps)/steps,w=f*f*(3-2*f);
            Vec3 centre,tangent;spline.at(a,f,centre,tangent);
            if(tangent.len()<1e-9)return false;
            auto q=blend(rotations[l],rotations[r],w);
            q=align(q.rotate(d.tangents[k]),tangent.normalized())*q;
            frames[k]=atStation(q,d.centres[k],centre);
        }
    }
    out.pos.reserve(rest.pos.size());out.nrm.reserve(rest.nrm.size());out.idx.reserve(rest.idx.size());
    if(out.idx!=rest.idx)out.idx=rest.idx;
    if(unchanged){out.pos=rest.pos;out.nrm=rest.nrm;return true;}
    out.pos.resize(rest.pos.size());out.nrm.resize(rest.nrm.size());
    for(size_t i=0;i<d.weights.size();++i){
        const size_t v=3*i;
        const Vec3 p{rest.pos[v],rest.pos[v+1],rest.pos[v+2]},n{rest.nrm[v],rest.nrm[v+1],rest.nrm[v+2]};
        Vec3 next,normal;
        if(common){next=deltas[0].transformPoint(p);normal=deltas[0].transformDir(n);}
        else{
            const auto weight=d.weights[i];const auto& a=frames[weight.station],&b=frames[weight.station+1];
            const double w=weight.t;next=a.transformPoint(p)*(1-w)+b.transformPoint(p)*w;
            normal=(a.transformDir(n)*(1-w)+b.transformDir(n)*w).normalized();
        }
        out.pos[v]=static_cast<float>(next.x);out.pos[v+1]=static_cast<float>(next.y);out.pos[v+2]=static_cast<float>(next.z);
        out.nrm[v]=static_cast<float>(normal.x);out.nrm[v+1]=static_cast<float>(normal.y);out.nrm[v+2]=static_cast<float>(normal.z);
    }
    return true;
}
