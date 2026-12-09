// 090B sculpting and deformation mesh edits. Included inside mesh_model.cpp's
// private namespace after mesh_031b.inl. Every op is a deterministic function
// of the input triangles and its recipe, keeps the mesh authoritative (no
// exact geometry is claimed) and rejects instead of repairing.
constexpr size_t kSculptStrokes = 64;

std::vector<Vec3> sculptPoints(const Mesh& mesh){
    std::vector<Vec3> points(mesh.vertCount());
    for(size_t i=0;i<points.size();++i)points[i]=at(mesh,(u32)i);
    return points;
}

void sculptCheckPoint(const Vec3& p,const char* op){
    if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z)||std::max({std::abs(p.x),std::abs(p.y),std::abs(p.z)})>1e6)
        throw std::runtime_error(std::string(op)+" puts a vertex outside the finite 1e6 mm coordinate range");
}

// Stores moved points. Only a vertex the op actually moves is range-checked:
// an input that already lies outside the range is not blamed on the op.
void sculptStore(Mesh& mesh,const std::vector<Vec3>& points,const char* op){
    for(size_t i=0;i<points.size();++i){
        const Vec3& p=points[i];
        const f32 x=(f32)p.x,y=(f32)p.y,z=(f32)p.z;
        if(x==mesh.pos[3*i]&&y==mesh.pos[3*i+1]&&z==mesh.pos[3*i+2])continue;
        sculptCheckPoint(p,op);
        mesh.pos[3*i]=x;mesh.pos[3*i+1]=y;mesh.pos[3*i+2]=z;
    }
}

// Largest displacement as stored (after rounding to single precision).
double sculptMoved(const Mesh& mesh,const std::vector<Vec3>& start){
    double moved=0;for(size_t i=0;i<start.size();++i)moved=std::max(moved,(at(mesh,(u32)i)-start[i]).len());
    return moved;
}

bool sculptFlag(const Feature& feature,const ExprEnv& env,const char* key,bool fallback,const char* op){
    const double value=meshParameter(feature,env,key,fallback?1:0,0,1);
    if(value!=0&&value!=1)throw std::runtime_error(std::string(op)+" p."+key+" must be 0 or 1");
    return value==1;
}

// Signed volume of each connected component (by shared indices).
std::vector<double> sculptComponentVolumes(const Mesh& mesh,const std::vector<u32>& component,size_t count){
    std::vector<double> volume(count,0);
    for(size_t t=0;t+2<mesh.idx.size();t+=3){
        const Vec3 a=at(mesh,mesh.idx[t]),b=at(mesh,mesh.idx[t+1]),c=at(mesh,mesh.idx[t+2]);
        volume[component[mesh.idx[t]]]+=a.dot(b.cross(c))/6.0;
    }
    return volume;
}

size_t sculptComponents(const Mesh& mesh,std::vector<u32>& component){
    std::vector<u32> parent(mesh.vertCount());for(u32 i=0;i<parent.size();++i)parent[i]=i;
    auto root=[&](u32 v){while(parent[v]!=v){parent[v]=parent[parent[v]];v=parent[v];}return v;};
    for(size_t t=0;t+2<mesh.idx.size();t+=3){const u32 a=root(mesh.idx[t]);for(int k=1;k<3;++k){const u32 b=root(mesh.idx[t+k]);if(a!=b)parent[b]=a;}}
    component.assign(parent.size(),0);std::map<u32,u32> number;
    for(u32 i=0;i<parent.size();++i){const u32 r=root(i);const auto found=number.emplace(r,(u32)number.size());component[i]=found.first->second;}
    return number.size();
}

std::vector<std::vector<u32>> sculptNeighbors(const Mesh& mesh){
    std::vector<std::vector<u32>> neighbors(mesh.vertCount());
    for(size_t t=0;t<mesh.idx.size();t+=3)for(int k=0;k<3;++k){
        const u32 a=mesh.idx[t+k],b=mesh.idx[t+(k+1)%3];
        neighbors[a].push_back(b);neighbors[b].push_back(a);
    }
    for(auto& list:neighbors){std::sort(list.begin(),list.end());list.erase(std::unique(list.begin(),list.end()),list.end());}
    return neighbors;
}

std::vector<char> sculptBoundary(const Mesh& mesh){
    std::vector<char> boundary(mesh.vertCount(),0);
    for(const auto& edge:meshDirectedEdges(mesh))if(edge.second.size()==1){boundary[edge.first.first]=1;boundary[edge.first.second]=1;}
    return boundary;
}

// Angle-weighted vertex normals. Area weighting lets one large face outvote
// the others at a sharp corner (a tetrahedron's corner normal then lies in a
// face plane), so an offset along it would land on the surface itself.
std::vector<Vec3> sculptNormals(const Mesh& mesh,const std::vector<Vec3>& points){
    std::vector<Vec3> normals(points.size());
    for(size_t t=0;t<mesh.idx.size();t+=3){
        const u32 corner[3]={mesh.idx[t],mesh.idx[t+1],mesh.idx[t+2]};
        const Vec3 face=(points[corner[1]]-points[corner[0]]).cross(points[corner[2]]-points[corner[0]]);
        const double area=face.len();
        if(area<=1e-300)continue;
        const Vec3 unit=face/area;
        for(int k=0;k<3;++k){
            const Vec3 e1=points[corner[(k+1)%3]]-points[corner[k]],e2=points[corner[(k+2)%3]]-points[corner[k]];
            normals[corner[k]]+=unit*std::atan2(e1.cross(e2).len(),e1.dot(e2));
        }
    }
    for(auto& n:normals){const double length=n.len();n=length>1e-300?n/length:Vec3{0,0,0};}
    return normals;
}

Vec3 sculptVector(const V& object,const char* key,const char* context){
    const V* value=object.find(key);
    if(!value||value->t!=V::Arr||value->arr.size()!=3)throw std::runtime_error(std::string(context)+" needs "+key+" as [x,y,z]");
    double c[3];
    for(int i=0;i<3;++i){
        const V& item=value->arr[(size_t)i];
        if(item.t!=V::Num||!std::isfinite(item.num)||std::abs(item.num)>1e6)throw std::runtime_error(std::string(context)+" "+key+" must be finite numbers within 1e6 mm");
        c[i]=item.num;
    }
    return {c[0],c[1],c[2]};
}

double sculptNumber(const V& object,const char* key,const char* context,double low,double high){
    const V* value=object.find(key);
    if(!value||value->t!=V::Num||!std::isfinite(value->num)||value->num<low||value->num>high)
        throw std::runtime_error(std::string(context)+" "+key+" is missing or outside its supported range");
    return value->num;
}

int sculptAxis(const V& spec,const char* key,const char* context,int fallback=-1){
    const V* value=spec.find(key);
    if(!value){if(fallback>=0)return fallback;throw std::runtime_error(std::string(context)+" needs "+key+": x, y or z");}
    if(value->t==V::Str){if(value->str=="x")return 0;if(value->str=="y")return 1;if(value->str=="z")return 2;}
    throw std::runtime_error(std::string(context)+" "+key+" must be x, y or z");
}

double& sculptCoord(Vec3& p,int axis){return axis==0?p.x:axis==1?p.y:p.z;}
double sculptCoord(const Vec3& p,int axis){return axis==0?p.x:axis==1?p.y:p.z;}

// Weight of a vertex at t = distance / radius in [0, 1).
double sculptFalloff(const std::string& kind,double t){
    if(kind=="constant")return 1;
    if(kind=="linear")return 1-t;
    if(kind=="sharp")return (1-t)*(1-t);
    const double u=1-t*t;return u*u; // smooth
}

Vec3 sculptRotate(Vec3 v,Vec3 axis,double radians){
    const double c=std::cos(radians),s=std::sin(radians);
    return v*c+axis.cross(v)*s+axis*(axis.dot(v)*(1-c));
}

struct SculptStroke {
    std::string brush,falloff="smooth";
    Vec3 center,direction;
    bool hasDirection=false;
    double radius=0,strength=0;
    int iterations=1;
};

SculptStroke sculptStroke(const V& row,size_t index){
    const std::string context="sculpt stroke "+std::to_string(index);
    if(row.t!=V::Obj)throw std::runtime_error(context+" must be an object");
    SculptStroke stroke;
    for(const auto& field:row.obj)
        if(field.first!="brush"&&field.first!="center"&&field.first!="radius"&&field.first!="strength"&&field.first!="direction"&&field.first!="falloff"&&field.first!="iterations")
            throw std::runtime_error(context+" has unknown field: "+field.first);
    const V* brush=row.find("brush");
    if(!brush||brush->t!=V::Str)throw std::runtime_error(context+" needs a brush");
    stroke.brush=brush->str;
    static const char* brushes[]={"grab","draw","inflate","smooth","flatten","pinch","crease","twist"};
    if(std::find_if(std::begin(brushes),std::end(brushes),[&](const char* name){return stroke.brush==name;})==std::end(brushes))
        throw std::runtime_error(context+" brush must be grab, draw, inflate, smooth, flatten, pinch, crease or twist");
    stroke.center=sculptVector(row,"center",context.c_str());
    stroke.radius=sculptNumber(row,"radius",context.c_str(),1e-6,1e6);
    const bool unit=stroke.brush=="grab"||stroke.brush=="smooth"||stroke.brush=="flatten"||stroke.brush=="pinch";
    if(unit)stroke.strength=sculptNumber(row,"strength",context.c_str(),1e-6,1);                  // share of the full effect
    else if(stroke.brush=="twist")stroke.strength=sculptNumber(row,"strength",context.c_str(),-360,360); // degrees at the centre
    else stroke.strength=sculptNumber(row,"strength",context.c_str(),-1e4,1e4);                   // millimetres at the centre
    if(!unit&&std::abs(stroke.strength)<1e-9)throw std::runtime_error(context+" strength must be nonzero");
    if(stroke.brush=="crease"&&stroke.strength<0)throw std::runtime_error(context+" crease strength is a depth in mm and must be positive");
    if(row.find("direction")){
        stroke.direction=sculptVector(row,"direction",context.c_str());stroke.hasDirection=true;
        if(stroke.direction.len()<=1e-9)throw std::runtime_error(context+" direction must be nonzero");
        if(stroke.brush!="grab"&&stroke.brush!="draw"&&stroke.brush!="twist")throw std::runtime_error(context+" direction applies to grab, draw and twist only");
    }else if(stroke.brush=="grab")throw std::runtime_error(context+" grab needs direction: the displacement in mm at the brush centre");
    if(const V* falloff=row.find("falloff")){
        if(falloff->t!=V::Str||(falloff->str!="smooth"&&falloff->str!="linear"&&falloff->str!="sharp"&&falloff->str!="constant"))
            throw std::runtime_error(context+" falloff must be smooth, linear, sharp or constant");
        stroke.falloff=falloff->str;
    }
    if(const V* iterations=row.find("iterations")){
        if(stroke.brush!="smooth")throw std::runtime_error(context+" iterations applies to the smooth brush only");
        if(iterations->t!=V::Num||iterations->num<1||iterations->num>16||iterations->num!=std::floor(iterations->num))throw std::runtime_error(context+" iterations must be an integer in 1..16");
        stroke.iterations=(int)iterations->num;
    }
    return stroke;
}

// One brush dab. Returns the number of vertices inside the brush sphere.
size_t sculptApply(const Mesh& mesh,std::vector<Vec3>& points,const std::vector<std::vector<u32>>& neighbors,const SculptStroke& stroke,std::vector<double>* weights=nullptr){
    std::vector<std::pair<u32,double>> touched;
    for(u32 i=0;i<points.size();++i){
        const double distance=(points[i]-stroke.center).len();
        if(distance<stroke.radius)touched.push_back({i,sculptFalloff(stroke.falloff,distance/stroke.radius)});
    }
    if(weights){weights->assign(points.size(),0);for(const auto& item:touched)(*weights)[item.first]=item.second;}
    if(touched.empty())return 0;
    const bool needsNormals=stroke.brush=="draw"||stroke.brush=="inflate"||stroke.brush=="flatten"||stroke.brush=="crease"||stroke.brush=="twist";
    std::vector<Vec3> normals;
    Vec3 brushNormal,centroid;double weightSum=0;
    if(needsNormals){
        normals=sculptNormals(mesh,points);
        for(const auto& item:touched){brushNormal+=normals[item.first]*item.second;centroid+=points[item.first]*item.second;weightSum+=item.second;}
        if(weightSum>1e-300)centroid=centroid/weightSum;
        if(stroke.hasDirection&&stroke.brush!="grab")brushNormal=stroke.direction;
        if(brushNormal.len()<=1e-12)throw std::runtime_error("sculpt "+stroke.brush+" brush has no measurable surface direction there; give direction");
        brushNormal=brushNormal.normalized();
    }
    if(stroke.brush=="grab"){
        for(const auto& item:touched)points[item.first]+=stroke.direction*(stroke.strength*item.second);
    }else if(stroke.brush=="draw"){
        for(const auto& item:touched)points[item.first]+=brushNormal*(stroke.strength*item.second);
    }else if(stroke.brush=="inflate"){
        for(const auto& item:touched)points[item.first]+=normals[item.first]*(stroke.strength*item.second);
    }else if(stroke.brush=="smooth"){
        std::vector<Vec3> next(touched.size());
        for(int pass=0;pass<stroke.iterations;++pass){
            for(size_t k=0;k<touched.size();++k){
                const u32 vertex=touched[k].first;next[k]=points[vertex];
                if(neighbors[vertex].empty())continue;
                Vec3 average;for(u32 other:neighbors[vertex])average+=points[other];
                average=average/(double)neighbors[vertex].size();
                next[k]=points[vertex]+(average-points[vertex])*(stroke.strength*touched[k].second);
            }
            for(size_t k=0;k<touched.size();++k)points[touched[k].first]=next[k];
        }
    }else if(stroke.brush=="flatten"){
        for(const auto& item:touched)points[item.first]-=brushNormal*((points[item.first]-centroid).dot(brushNormal)*stroke.strength*item.second);
    }else if(stroke.brush=="pinch"){
        // Never past 95 % of the way: a vertex is not collapsed onto the centre.
        for(const auto& item:touched)points[item.first]+=(stroke.center-points[item.first])*std::min(0.95,stroke.strength*item.second);
    }else if(stroke.brush=="crease"){
        for(const auto& item:touched){
            const Vec3 toward=stroke.center-points[item.first];
            const Vec3 tangential=toward-brushNormal*toward.dot(brushNormal);
            points[item.first]+=tangential*(0.5*item.second)-brushNormal*(stroke.strength*item.second);
        }
    }else{ // twist
        for(const auto& item:touched)
            points[item.first]=stroke.center+sculptRotate(points[item.first]-stroke.center,brushNormal,stroke.strength*item.second*3.14159265358979323846/180.0);
    }
    return touched.size();
}

Mesh sculptStrokes(Mesh mesh,const Feature& feature,const ExprEnv& env,V& report){
    const V* strokes=feature.nativeSpec.find("strokes");
    if(!strokes||strokes->t!=V::Arr||strokes->arr.empty()||strokes->arr.size()>kSculptStrokes)throw std::runtime_error("sculpt needs native.strokes: 1..64 brush strokes");
    const int symmetry=feature.nativeSpec.find("symmetry")?sculptAxis(feature.nativeSpec,"symmetry","sculpt"):-1;
    const double origin=meshParameter(feature,env,"symmetry_origin",0,-1e6,1e6);
    if(symmetry<0&&feature.p.count("symmetry_origin"))throw std::runtime_error("sculpt symmetry_origin needs native.symmetry: x, y or z");
    std::vector<Vec3> points=sculptPoints(mesh);
    const std::vector<Vec3> start=points;
    const auto neighbors=sculptNeighbors(mesh);
    V affected=V::makeArr();size_t onPlane=0;
    for(size_t s=0;s<strokes->arr.size();++s){
        const SculptStroke stroke=sculptStroke(strokes->arr[s],s);
        size_t count=0;
        if(symmetry<0)count=sculptApply(mesh,points,neighbors,stroke);
        else{
            // The stroke and its mirror image are both computed from the same
            // positions and blended by their falloff weights, so the result is
            // symmetric whenever the input is, a vertex reached by one sphere
            // gets that sphere's full effect, and spheres that overlap near the
            // plane do not add up. A stroke on the plane is its own mirror
            // image: grabbing across the plane averages to no motion.
            SculptStroke mirrored=stroke;
            const double offset=sculptCoord(stroke.center,symmetry)-origin;
            sculptCoord(mirrored.center,symmetry)=origin-offset;
            if(mirrored.hasDirection)sculptCoord(mirrored.direction,symmetry)=-sculptCoord(mirrored.direction,symmetry);
            if(mirrored.brush=="twist")mirrored.strength=-mirrored.strength;
            if(std::abs(offset)<=stroke.radius*1e-6)++onPlane;
            std::vector<Vec3> first=points,second=points;std::vector<double> w1,w2;
            sculptApply(mesh,first,neighbors,stroke,&w1);sculptApply(mesh,second,neighbors,mirrored,&w2);
            for(size_t i=0;i<points.size();++i){
                const double w=w1[i]+w2[i];if(w<=0)continue;
                ++count;points[i]+=((first[i]-points[i])*w1[i]+(second[i]-points[i])*w2[i])/w;
            }
        }
        if(!count)throw std::runtime_error("sculpt stroke "+std::to_string(s)+" touches no vertex: no vertex lies within radius of center");
        affected.arr.push_back(number((double)count));
    }
    sculptStore(mesh,points,"sculpt");
    const double moved=sculptMoved(mesh,start);
    if(moved<=0)throw std::runtime_error("sculpt strokes move no vertex at single precision");
    report.set("sculpt_model",V::makeStr("sphere_falloff_brush_strokes"));
    report.set("strokes",number((double)strokes->arr.size()));
    report.set("affected_vertices_per_stroke",std::move(affected));
    report.set("maximum_vertex_displacement_mm",number(moved));
    report.set("topology_preserved",V::makeBool(true));
    if(symmetry>=0){
        report.set("symmetry_axis",V::makeStr(symmetry==0?"x":symmetry==1?"y":"z"));
        report.set("symmetry_origin_mm",number(origin));
        report.set("strokes_on_symmetry_plane",number((double)onPlane));
    }
    return mesh;
}

Mesh sculptSubdivide(Mesh mesh,const Feature& feature,const ExprEnv& env,V& report){
    std::string scheme="midpoint";
    if(const V* value=feature.nativeSpec.find("scheme")){
        if(value->t!=V::Str||(value->str!="midpoint"&&value->str!="loop"))throw std::runtime_error("subdivide scheme must be midpoint or loop");
        scheme=value->str;
    }
    const double levels=meshParameter(feature,env,"levels",1,1,3);
    if(levels!=std::floor(levels))throw std::runtime_error("subdivide levels must be an integer in 1..3");
    for(int level=0;level<(int)levels;++level){
        if(mesh.triCount()*4>kOperationTriangles)throw std::runtime_error("subdivide exceeds 12000 output triangles; use fewer levels or simplify first");
        const auto edges=meshDirectedEdges(mesh);
        if(mesh.vertCount()+edges.size()>kMeshModelMaxVertices)throw std::runtime_error("subdivide exceeds 12288 output vertices; use fewer levels or simplify first");
        const std::vector<Vec3> points=sculptPoints(mesh);
        std::vector<Vec3> moved=points;
        std::map<MeshEdge,u32> midpoint;
        std::vector<Vec3> added;added.reserve(edges.size());
        if(scheme=="loop"){
            // Opposite vertices of every edge, and each vertex's boundary neighbours.
            std::map<MeshEdge,std::vector<u32>> opposite;
            for(size_t t=0;t<mesh.triCount();++t)for(int k=0;k<3;++k)
                opposite[std::minmax(mesh.idx[3*t+k],mesh.idx[3*t+(k+1)%3])].push_back(mesh.idx[3*t+(k+2)%3]);
            const auto neighbors=sculptNeighbors(mesh);
            std::vector<std::vector<u32>> rim(points.size());
            for(const auto& edge:edges)if(edge.second.size()==1){rim[edge.first.first].push_back(edge.first.second);rim[edge.first.second].push_back(edge.first.first);}
            for(size_t i=0;i<points.size();++i){
                if(!rim[i].empty()){
                    if(rim[i].size()!=2)throw std::runtime_error("subdivide loop scheme needs simple boundary loops");
                    moved[i]=points[i]*0.75+(points[rim[i][0]]+points[rim[i][1]])*0.125;
                }else if(!neighbors[i].empty()){
                    const double n=(double)neighbors[i].size(),beta=n==3?3.0/16.0:3.0/(8.0*n);
                    Vec3 sum;for(u32 other:neighbors[i])sum+=points[other];
                    moved[i]=points[i]*(1-n*beta)+sum*beta;
                }
            }
            for(const auto& edge:edges){
                const Vec3 a=points[edge.first.first],b=points[edge.first.second];
                const auto& across=opposite[edge.first];
                added.push_back(across.size()==2?(a+b)*0.375+(points[across[0]]+points[across[1]])*0.125:(a+b)*0.5);
            }
        }else for(const auto& edge:edges)added.push_back((points[edge.first.first]+points[edge.first.second])*0.5);
        u32 next=(u32)mesh.vertCount();
        for(const auto& edge:edges)midpoint[edge.first]=next++;
        sculptStore(mesh,moved,"subdivide");
        for(const Vec3& p:added){
            if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z))throw std::runtime_error("subdivide produced a non-finite vertex");
            mesh.addVertex(p);
        }
        std::vector<u32> triangles;triangles.reserve(mesh.idx.size()*4);
        for(size_t t=0;t<mesh.triCount();++t){
            const u32 a=mesh.idx[3*t],b=mesh.idx[3*t+1],c=mesh.idx[3*t+2];
            const u32 ab=midpoint.at(std::minmax(a,b)),bc=midpoint.at(std::minmax(b,c)),ca=midpoint.at(std::minmax(c,a));
            triangles.insert(triangles.end(),{a,ab,ca,ab,b,bc,ca,bc,c,ab,bc,ca});
        }
        mesh.idx=std::move(triangles);
    }
    report.set("subdivision_scheme",V::makeStr(scheme));
    report.set("levels",number(levels));
    report.set("shape_preserved",V::makeBool(scheme=="midpoint"));
    return mesh;
}

Mesh sculptDeform(Mesh mesh,const Feature& feature,const ExprEnv& env,V& report){
    const V* modeValue=feature.nativeSpec.find("mode");
    if(!modeValue||modeValue->t!=V::Str||(modeValue->str!="twist"&&modeValue->str!="taper"&&modeValue->str!="bend"&&modeValue->str!="stretch"))
        throw std::runtime_error("deform mode must be twist, taper, bend or stretch");
    const std::string mode=modeValue->str;
    const int axis=sculptAxis(feature.nativeSpec,"axis","deform");
    std::vector<Vec3> points=sculptPoints(mesh);
    AABB bounds;for(const Vec3& p:points)bounds.grow(p);
    const Vec3 pivot=bounds.center();
    const double low=sculptCoord(bounds.mn,axis),high=sculptCoord(bounds.mx,axis);
    // Arguments a mode does not use are refused by name rather than ignored.
    static const std::map<std::string,std::set<std::string>> used{
        {"twist",{"angle","from","to"}},{"taper",{"factor","from","to"}},{"stretch",{"factor","from","preserve_volume"}},{"bend",{"angle","from","to"}}};
    for(const auto& parameter:feature.p)if(!used.at(mode).count(parameter.first))throw std::runtime_error("deform "+mode+" does not apply p."+parameter.first);
    if(mode!="bend"&&feature.nativeSpec.find("toward"))throw std::runtime_error("deform "+mode+" does not apply native.toward");
    if(!(high-low>1e-9))throw std::runtime_error("deform needs a mesh with extent along its axis");
    const double from=meshParameter(feature,env,"from",low,-1e6,1e6),to=meshParameter(feature,env,"to",high,-1e6,1e6);
    if(mode!="stretch"&&!(to-from>1e-9))throw std::runtime_error("deform needs from < to along its axis");
    const double length=to-from;
    const int u=(axis+1)%3,v=(axis+2)%3;
    const double pi=3.14159265358979323846;
    Vec3 unit{0,0,0};sculptCoord(unit,axis)=1;
    if(mode=="twist"){
        const double angle=meshParameter(feature,env,"angle",0,-720,720,true);
        if(std::abs(angle)<1e-9)throw std::runtime_error("deform twist angle must be nonzero");
        for(Vec3& p:points){
            const double t=std::clamp((sculptCoord(p,axis)-from)/length,0.,1.);
            p=pivot+sculptRotate(p-pivot,unit,angle*t*pi/180.0);
        }
        report.set("angle_deg",number(angle));
    }else if(mode=="taper"){
        const double factor=meshParameter(feature,env,"factor",1,0.01,100,true);
        if(std::abs(factor-1)<1e-12)throw std::runtime_error("deform taper factor must differ from 1");
        for(Vec3& p:points){
            const double t=std::clamp((sculptCoord(p,axis)-from)/length,0.,1.),scale=1+(factor-1)*t;
            sculptCoord(p,u)=sculptCoord(pivot,u)+(sculptCoord(p,u)-sculptCoord(pivot,u))*scale;
            sculptCoord(p,v)=sculptCoord(pivot,v)+(sculptCoord(p,v)-sculptCoord(pivot,v))*scale;
        }
        report.set("factor",number(factor));
    }else if(mode=="stretch"){
        const double factor=meshParameter(feature,env,"factor",1,0.01,100,true);
        if(std::abs(factor-1)<1e-12)throw std::runtime_error("deform stretch factor must differ from 1");
        const bool preserve=sculptFlag(feature,env,"preserve_volume",false,"deform stretch");
        const double cross=preserve?1.0/std::sqrt(factor):1.0;
        for(Vec3& p:points){
            sculptCoord(p,axis)=from+(sculptCoord(p,axis)-from)*factor;
            sculptCoord(p,u)=sculptCoord(pivot,u)+(sculptCoord(p,u)-sculptCoord(pivot,u))*cross;
            sculptCoord(p,v)=sculptCoord(pivot,v)+(sculptCoord(p,v)-sculptCoord(pivot,v))*cross;
        }
        report.set("factor",number(factor));report.set("preserve_volume",V::makeBool(preserve));
    }else{ // bend
        const double angle=meshParameter(feature,env,"angle",0,-359,359,true);
        if(std::abs(angle)<1e-9)throw std::runtime_error("deform bend angle must be nonzero");
        const int toward=sculptAxis(feature.nativeSpec,"toward","deform bend",u);
        if(toward==axis)throw std::runtime_error("deform bend toward must be perpendicular to axis");
        const double theta=angle*pi/180.0,curvature=theta/length,radius=1.0/curvature;
        const double center=sculptCoord(pivot,toward);
        for(Vec3& p:points){
            const double s=sculptCoord(p,axis),r=sculptCoord(p,toward)-center;
            if(s<=from)continue;
            // The section must stay on the outer side of the bend's centre line.
            if((radius-r)*radius<=0)throw std::runtime_error("deform bend radius "+std::to_string(std::abs(radius))+" mm is smaller than the section; use a smaller angle or a longer range");
            if(s<to){
                const double phi=curvature*(s-from),rho=radius-r;
                sculptCoord(p,axis)=from+rho*std::sin(phi);
                sculptCoord(p,toward)=center+radius-rho*std::cos(phi);
            }else{
                const double extra=s-to;
                sculptCoord(p,axis)=from+radius*std::sin(theta)+extra*std::cos(theta)-r*std::sin(theta);
                sculptCoord(p,toward)=center+radius*(1-std::cos(theta))+extra*std::sin(theta)+r*std::cos(theta);
            }
        }
        report.set("angle_deg",number(angle));report.set("bend_radius_mm",number(std::abs(radius)));
        report.set("toward_axis",V::makeStr(toward==0?"x":toward==1?"y":"z"));
    }
    sculptStore(mesh,points,"deform");
    report.set("deformation_model",V::makeStr("global_"+mode));
    report.set("axis",V::makeStr(axis==0?"x":axis==1?"y":"z"));
    report.set("from_mm",number(from));report.set("to_mm",number(to));
    report.set("topology_preserved",V::makeBool(true));
    return mesh;
}

Mesh sculptMirror(Mesh mesh,const Feature& feature,const ExprEnv& env,V& report){
    const int axis=sculptAxis(feature.nativeSpec,"plane","mirror");
    double sign=1;
    if(const V* side=feature.nativeSpec.find("side")){
        if(side->t!=V::Str||(side->str!="positive"&&side->str!="negative"))throw std::runtime_error("mirror side must be positive or negative");
        sign=side->str=="positive"?1:-1;
    }
    const double origin=meshParameter(feature,env,"origin",0,-1e6,1e6),tolerance=meshParameter(feature,env,"weld_tolerance",1e-4,1e-9,1);
    const size_t vertices=mesh.vertCount(),triangles=mesh.triCount();
    std::vector<u32> twin(vertices);size_t shared=0;
    for(u32 i=0;i<vertices;++i){
        Vec3 p=at(mesh,i);const double offset=(sculptCoord(p,axis)-origin)*sign;
        if(offset<-tolerance)throw std::runtime_error("mirror source crosses the plane: every vertex must lie on its "+std::string(sign>0?"positive":"negative")+" side within weld_tolerance");
        if(offset<=tolerance){twin[i]=i;++shared;mesh.pos[3*i+(size_t)axis]=(f32)origin;}
        else twin[i]=(u32)(vertices+(i-shared));
    }
    if(vertices*2-shared>kMeshModelMaxVertices||triangles*2>kOperationTriangles)throw std::runtime_error("mirror exceeds 12288 vertices or 12000 triangles");
    for(u32 i=0;i<vertices;++i)if(twin[i]!=i){Vec3 p=at(mesh,i);sculptCoord(p,axis)=2*origin-sculptCoord(p,axis);sculptCheckPoint(p,"mirror");mesh.addVertex(p);}
    for(size_t t=0;t<triangles;++t){
        const u32 a=mesh.idx[3*t],b=mesh.idx[3*t+1],c=mesh.idx[3*t+2];
        if(twin[a]==a&&twin[b]==b&&twin[c]==c)throw std::runtime_error("mirror source has a triangle lying in the mirror plane; remove it first");
        mesh.addTri3(twin[a],twin[c],twin[b]);
    }
    report.set("mirror_model",V::makeStr("plane_reflection_with_shared_plane_vertices"));
    report.set("plane_axis",V::makeStr(axis==0?"x":axis==1?"y":"z"));
    report.set("origin_mm",number(origin));report.set("weld_tolerance_mm",number(tolerance));
    report.set("shared_plane_vertices",number((double)shared));report.set("mirrored_vertices",number((double)(vertices-shared)));
    return mesh;
}

Mesh sculptRelax(Mesh mesh,const Feature& feature,const ExprEnv& env,V& report){
    const double iterations=meshParameter(feature,env,"iterations",5,1,32),strength=meshParameter(feature,env,"strength",0.5,1e-6,1);
    const double featureAngle=meshParameter(feature,env,"feature_angle",30,1,180);
    if(iterations!=std::floor(iterations))throw std::runtime_error("relax iterations must be an integer in 1..32");
    std::vector<Vec3> points=sculptPoints(mesh);const std::vector<Vec3> start=points;
    const auto neighbors=sculptNeighbors(mesh);auto pinned=sculptBoundary(mesh);
    // Vertices where two of their faces meet at more than feature_angle stay
    // where they are, so sharp edges and corners keep their place.
    {
        std::vector<std::vector<Vec3>> faces(points.size());
        for(size_t t=0;t+2<mesh.idx.size();t+=3){
            const Vec3 n=(points[mesh.idx[t+1]]-points[mesh.idx[t]]).cross(points[mesh.idx[t+2]]-points[mesh.idx[t]]);
            const double length=n.len();if(length<=1e-300)continue;
            for(int k=0;k<3;++k)faces[mesh.idx[t+k]].push_back(n/length);
        }
        const double limit=std::cos(featureAngle*3.14159265358979323846/180.0);
        for(size_t i=0;i<points.size();++i)if(!pinned[i])
            for(size_t a=0;a<faces[i].size()&&!pinned[i];++a)for(size_t b=a+1;b<faces[i].size();++b)if(faces[i][a].dot(faces[i][b])<limit-1e-12){pinned[i]=1;break;}
    }
    size_t held=0;for(char flag:pinned)held+=flag!=0;
    std::vector<Vec3> next(points.size());
    for(int pass=0;pass<(int)iterations;++pass){
        const auto normals=sculptNormals(mesh,points);
        for(size_t i=0;i<points.size();++i){
            next[i]=points[i];
            if(pinned[i]||neighbors[i].empty())continue;
            Vec3 average;for(u32 other:neighbors[i])average+=points[other];
            const Vec3 delta=average/(double)neighbors[i].size()-points[i];
            // Along the surface only: the vertex slides, the shape stays.
            next[i]=points[i]+(delta-normals[i]*delta.dot(normals[i]))*strength;
        }
        points.swap(next);
    }
    sculptStore(mesh,points,"relax");
    report.set("relax_model",V::makeStr("tangential_laplacian_boundary_and_feature_pinned"));
    report.set("iterations",number(iterations));report.set("strength",number(strength));
    report.set("feature_angle_deg",number(featureAngle));report.set("pinned_vertices",number((double)held));
    report.set("maximum_vertex_displacement_mm",number(sculptMoved(mesh,start)));report.set("topology_preserved",V::makeBool(true));
    return mesh;
}

// Deterministic lattice value in [-1, 1]: integer mixing only, the same on every platform.
double sculptLattice(long long x,long long y,long long z,unsigned long long seed){
    unsigned long long h=seed*0x9E3779B97F4A7C15ull;
    for(unsigned long long value:{(unsigned long long)x,(unsigned long long)y,(unsigned long long)z}){
        h^=value+0x9E3779B97F4A7C15ull+(h<<6)+(h>>2);
        h^=h>>30;h*=0xBF58476D1CE4E5B9ull;h^=h>>27;h*=0x94D049BB133111EBull;h^=h>>31;
    }
    return (double)(h>>11)/(double)(1ull<<53)*2.0-1.0;
}

double sculptValueNoise(Vec3 p,unsigned long long seed){
    const double fx=std::floor(p.x),fy=std::floor(p.y),fz=std::floor(p.z);
    const long long x=(long long)fx,y=(long long)fy,z=(long long)fz;
    auto fade=[](double t){return t*t*(3-2*t);};
    const double tx=fade(p.x-fx),ty=fade(p.y-fy),tz=fade(p.z-fz);
    auto lerp=[](double a,double b,double t){return a+(b-a)*t;};
    double corner[2][2][2];
    for(int i=0;i<2;++i)for(int j=0;j<2;++j)for(int k=0;k<2;++k)corner[i][j][k]=sculptLattice(x+i,y+j,z+k,seed);
    return lerp(lerp(lerp(corner[0][0][0],corner[1][0][0],tx),lerp(corner[0][1][0],corner[1][1][0],tx),ty),
                lerp(lerp(corner[0][0][1],corner[1][0][1],tx),lerp(corner[0][1][1],corner[1][1][1],tx),ty),tz);
}

Mesh sculptNoise(Mesh mesh,const Feature& feature,const ExprEnv& env,V& report){
    const double amplitude=meshParameter(feature,env,"amplitude",0,1e-6,1e3,true),scale=meshParameter(feature,env,"scale",0,1e-3,1e6,true);
    const double seed=meshParameter(feature,env,"seed",0,0,2147483647),octaves=meshParameter(feature,env,"octaves",1,1,4);
    if(seed!=std::floor(seed)||octaves!=std::floor(octaves))throw std::runtime_error("noise seed and octaves must be integers");
    const bool pin=sculptFlag(feature,env,"pin_boundary",true,"noise");
    std::vector<Vec3> points=sculptPoints(mesh);const std::vector<Vec3> start=points;
    const auto normals=sculptNormals(mesh,points);const auto boundary=sculptBoundary(mesh);
    double moved=0;
    for(size_t i=0;i<points.size();++i){
        if(pin&&boundary[i])continue;
        double value=0,weight=0,gain=1,frequency=1;
        for(int octave=0;octave<(int)octaves;++octave){
            value+=gain*sculptValueNoise(points[i]*(frequency/scale),(unsigned long long)seed+(unsigned long long)octave*1013ull);
            weight+=gain;gain*=0.5;frequency*=2;
        }
        points[i]+=normals[i]*(amplitude*value/weight);
    }
    sculptStore(mesh,points,"noise");moved=sculptMoved(mesh,start);
    report.set("noise_model",V::makeStr("seeded_value_noise_along_vertex_normals"));
    report.set("amplitude_mm",number(amplitude));report.set("scale_mm",number(scale));report.set("seed",number(seed));report.set("octaves",number(octaves));
    report.set("pin_boundary",V::makeBool(pin));report.set("maximum_vertex_displacement_mm",number(moved));report.set("topology_preserved",V::makeBool(true));
    return mesh;
}

Mesh sculptSolidify(Mesh mesh,const Feature& feature,const ExprEnv& env,V& report,bool wasClosed){
    const double thickness=meshParameter(feature,env,"thickness",0,-1e4,1e4,true);
    if(std::abs(thickness)<1e-6)throw std::runtime_error("solidify thickness must be nonzero");
    const size_t vertices=mesh.vertCount(),triangles=mesh.triCount();
    const auto edges=meshDirectedEdges(mesh);
    size_t rim=0;for(const auto& edge:edges)rim+=edge.second.size()==1;
    if(vertices*2>kMeshModelMaxVertices||triangles*2+rim*2>kOperationTriangles)throw std::runtime_error("solidify exceeds 12288 vertices or 12000 triangles");
    const std::vector<Vec3> points=sculptPoints(mesh);
    const auto normals=sculptNormals(mesh,points);
    double sourceVolume=0;
    if(wasClosed){
        for(size_t t=0;t<triangles;++t)sourceVolume+=points[mesh.idx[3*t]].dot(points[mesh.idx[3*t+1]].cross(points[mesh.idx[3*t+2]]))/6.0;
        if(sourceVolume<=0)throw std::runtime_error("solidify needs a closed input wound outward (positive volume); this one is inside out");
    }
    std::vector<char> used(vertices,0);for(u32 index:mesh.idx)used[index]=1;
    std::vector<Vec3> offset(vertices);
    for(size_t i=0;i<vertices;++i){
        // An unreferenced vertex gets an unreferenced copy.
        if(used[i]&&normals[i].len()<=0.5)throw std::runtime_error("solidify needs a measurable normal at every vertex of a triangle");
        offset[i]=used[i]?points[i]+normals[i]*thickness:points[i];
        sculptCheckPoint(offset[i],"solidify");
    }
    // An offset larger than the local radius of curvature turns triangles over
    // without making them cross (a cube offset inward past its centre becomes a
    // smaller reflected cube). Each offset triangle must face as its source does.
    double offsetVolume=0;
    for(size_t t=0;t<triangles;++t){
        const u32 a=mesh.idx[3*t],b=mesh.idx[3*t+1],c=mesh.idx[3*t+2];
        const Vec3 before=(points[b]-points[a]).cross(points[c]-points[a]),after=(offset[b]-offset[a]).cross(offset[c]-offset[a]);
        if(before.dot(after)<=0)throw std::runtime_error("solidify thickness exceeds the local radius of curvature at triangle "+std::to_string(t)+": the offset sheet turns over there; use a smaller thickness");
        offsetVolume+=offset[a].dot(offset[b].cross(offset[c]))/6.0;
    }
    if(wasClosed&&(offsetVolume<=0||(thickness<0?offsetVolume>=sourceVolume:offsetVolume<=sourceVolume)))
        throw std::runtime_error("solidify offset shell of a closed input does not lie wholly on the thickness side; use a smaller thickness");
    for(const Vec3& p:offset)mesh.addVertex(p);
    const u32 shift=(u32)vertices;
    const std::vector<u32> source=mesh.idx;mesh.idx.clear();
    // The sheet further along its normals keeps its winding; the other one faces back.
    for(size_t t=0;t<triangles;++t){
        const u32 a=source[3*t],b=source[3*t+1],c=source[3*t+2];
        if(thickness>0){mesh.addTri3(a+shift,b+shift,c+shift);mesh.addTri3(a,c,b);}
        else{mesh.addTri3(a,b,c);mesh.addTri3(a+shift,c+shift,b+shift);}
    }
    for(const auto& edge:edges){
        if(edge.second.size()!=1)continue;
        const u32 a=edge.second.front().first,b=edge.second.front().second;
        const u32 fa=thickness>0?a+shift:a,fb=thickness>0?b+shift:b,ba=thickness>0?a:a+shift,bb=thickness>0?b:b+shift;
        mesh.addTri3(fb,fa,ba);mesh.addTri3(fb,ba,bb);
    }
    report.set("solidify_model",V::makeStr("vertex_normal_offset_with_boundary_walls"));
    report.set("thickness_mm",number(thickness));report.set("thickness_is_along_vertex_normals",V::makeBool(true));
    report.set("input_boundary_edges",number((double)rim));report.set("wall_triangles",number((double)rim*2));
    report.set("input_was_closed",V::makeBool(wasClosed));
    return mesh;
}

bool isSculptMeshEdit(const std::string& op){return op=="sculpt"||op=="subdivide"||op=="deform"||op=="mirror"||op=="relax"||op=="noise"||op=="solidify";}

Mesh sculptMeshEdit(Mesh mesh,const Feature& feature,const ExprEnv& env,V& report){
    const std::string op=feature.nativeSpec.find("op")->str;
    std::set<std::string> fields{"op","source_topology","require_closed"};
    std::set<std::string> parameters{"sample"};
    if(op=="sculpt"){fields.insert("strokes");fields.insert("symmetry");parameters.insert("symmetry_origin");}
    if(op=="subdivide"){fields.insert("scheme");parameters.insert("levels");}
    if(op=="deform"){fields.insert("mode");fields.insert("axis");fields.insert("toward");for(const char* name:{"angle","factor","from","to","preserve_volume"})parameters.insert(name);}
    if(op=="mirror"){fields.insert("plane");fields.insert("side");parameters.insert("origin");parameters.insert("weld_tolerance");}
    if(op=="relax"){parameters.insert("iterations");parameters.insert("strength");parameters.insert("feature_angle");}
    if(op=="noise"){for(const char* name:{"amplitude","scale","seed","octaves","pin_boundary"})parameters.insert(name);}
    if(op=="solidify")parameters.insert("thickness");
    for(const auto& field:feature.nativeSpec.obj)if(!fields.count(field.first))throw std::runtime_error("Unknown "+op+" mesh field: "+field.first);
    for(const auto& parameter:feature.p)if(!parameters.count(parameter.first))throw std::runtime_error("Unknown "+op+" mesh parameter: "+parameter.first);
    const auto before=analyzeMesh(mesh);
    requireFiniteManifold(before,"Sculpt mesh edit input");requireSingleVertexFans(mesh);requireNoMeshCrossings(mesh,"Sculpt mesh edit input");
    bool requireClosed=before.closedOriented()||op=="solidify";
    if(const auto* closed=feature.nativeSpec.find("require_closed")){if(closed->t!=V::Bool)throw std::runtime_error("require_closed must be boolean");requireClosed=requireClosed||closed->b;}
    // The total volume of several shells can keep its sign while one shell turns
    // inside out. Ops that keep the topology are checked shell by shell.
    const bool keepsTopology=op=="sculpt"||op=="deform"||op=="relax"||op=="noise";
    std::vector<u32> component;std::vector<double> shellVolumes;
    if(keepsTopology&&before.closedOriented()){const size_t shells=sculptComponents(mesh,component);shellVolumes=sculptComponentVolumes(mesh,component,shells);}
    if(op=="sculpt")mesh=sculptStrokes(std::move(mesh),feature,env,report);
    else if(op=="subdivide")mesh=sculptSubdivide(std::move(mesh),feature,env,report);
    else if(op=="deform")mesh=sculptDeform(std::move(mesh),feature,env,report);
    else if(op=="mirror")mesh=sculptMirror(std::move(mesh),feature,env,report);
    else if(op=="relax")mesh=sculptRelax(std::move(mesh),feature,env,report);
    else if(op=="noise")mesh=sculptNoise(std::move(mesh),feature,env,report);
    else mesh=sculptSolidify(std::move(mesh),feature,env,report,before.closedOriented());
    mesh.computeNormals();
    const auto after=analyzeMesh(mesh);
    requireFiniteManifold(after,"Sculpt mesh edit result");requireSingleVertexFans(mesh);
    if(requireClosed&&!after.closedOriented())throw std::runtime_error("Sculpt mesh edit did not produce the required closed oriented mesh");
    if(before.closedOriented()&&before.signedVolume*after.signedVolume<=0)throw std::runtime_error("Sculpt mesh edit collapsed or reversed the enclosed volume");
    if(!shellVolumes.empty()){
        const auto now=sculptComponentVolumes(mesh,component,shellVolumes.size());
        for(size_t k=0;k<now.size();++k)if(shellVolumes[k]*now[k]<=0)throw std::runtime_error("Sculpt mesh edit turned closed shell "+std::to_string(k)+" inside out or collapsed it");
    }
    requireNoMeshCrossings(mesh,"Sculpt mesh edit result",&report);
    report.set("residual_boundary_edges",number((double)after.boundaryEdges));
    return mesh;
}
