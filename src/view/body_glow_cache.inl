// Only the selected representation owns welded silhouette adjacency. Rotating
// it invalidates its boundary; uploading unrelated cable vertices does neither.
struct BodyGlowTriangle {Vec3 normal,center;};
struct BodyGlowEdge {u32 a,b,first,second=UINT32_MAX,extra=UINT32_MAX;};
struct BodyGlowIncident {u32 face,next;};
struct BodyGlowTopology {
    std::vector<std::array<float,3>> points;
    std::vector<BodyGlowTriangle> triangles;
    std::vector<BodyGlowEdge> edges;
    std::vector<BodyGlowIncident> extra;
    std::vector<unsigned char> facing;
};
static u64 g_bodyGlowTopologyBuilds=0,g_bodyGlowBoundaryBuilds=0;
struct BodyGlowBoundaryCache {
    bool valid=false,ortho=false;
    Mat4 world;Vec3 eye,outward;std::vector<float> boundary;
};
struct SelectedGlowCache088 {
    size_t part=SIZE_MAX;
    u64 gpuSerial=0,detailSerial=0;
    BodyGlowTopology topology;
    BodyGlowBoundaryCache boundary;
};
static SelectedGlowCache088 g_selectedGlow088;

static BodyGlowTopology buildBodyGlow088(const Mesh& mesh) {
    BodyGlowTopology out;
    using Point=std::array<float,3>;
    struct Hash {
        size_t operator()(const Point& p)const{
            size_t h=0;
            for(float x:p){const auto n=std::hash<float>{}(x);h^=n+0x9e3779b9+(h<<6)+(h>>2);}
            return h;
        }
    };
    std::unordered_map<Point,u32,Hash> welded;
    std::vector<u32> vertices(mesh.vertCount());
    welded.reserve(vertices.size());out.points.reserve(vertices.size());
    for(size_t v=0;v<vertices.size();++v){
        const Point p{mesh.pos[v*3],mesh.pos[v*3+1],mesh.pos[v*3+2]};
        auto [it,inserted]=welded.emplace(p,static_cast<u32>(out.points.size()));
        if(inserted)out.points.push_back(p);
        vertices[v]=it->second;
    }
    std::unordered_map<u64,u32> edgeIDs;
    edgeIDs.reserve(mesh.idx.size()/2);out.edges.reserve(mesh.idx.size()/2);
    out.triangles.reserve(mesh.triCount());
    for(size_t at=0;at+2<mesh.idx.size();at+=3){
        u32 v[3];Vec3 p[3];bool valid=true;
        for(int k=0;k<3;++k){
            const auto idx=mesh.idx[at+k];
            if(idx>=vertices.size()){valid=false;break;}
            v[k]=vertices[idx];const auto& a=out.points[v[k]];p[k]={a[0],a[1],a[2]};
        }
        if(!valid)continue;
        const auto face=static_cast<u32>(out.triangles.size());
        out.triangles.push_back({(p[1]-p[0]).cross(p[2]-p[0]),(p[0]+p[1]+p[2])/3.});
        for(int k=0;k<3;++k){
            u32 a=v[k],b=v[(k+1)%3];if(out.points[b]<out.points[a])std::swap(a,b);
            const u64 key=(static_cast<u64>(a)<<32)|b;
            auto [it,inserted]=edgeIDs.emplace(key,static_cast<u32>(out.edges.size()));
            if(inserted)out.edges.push_back({a,b,face});
            else{
                auto& edge=out.edges[it->second];
                if(edge.second==UINT32_MAX)edge.second=face;
                else{out.extra.push_back({face,edge.extra});edge.extra=static_cast<u32>(out.extra.size()-1);}
            }
        }
    }
    // Preserve the established lexicographic boundary and pass draw order.
    std::sort(out.edges.begin(),out.edges.end(),[&](const BodyGlowEdge& a,const BodyGlowEdge& b){
        return a.a==b.a?out.points[a.b]<out.points[b.b]:out.points[a.a]<out.points[b.a];
    });
    out.facing.resize(out.triangles.size());
    return out;
}

static const std::vector<float>& cachedSelectedBodyBoundary(size_t body,const SurfaceFrame& frame){
    static const std::vector<float> empty;
    if(body>=g_instancePart.size()||body>=g_instanceWorld.size()||!displayInstance(body))return empty;
    const auto part=g_instancePart[body];
    if(part>=g_cpuMeshes.size()||part>=frame.parts.size())return empty;
    auto& owner=g_selectedGlow088;
    const auto& representation=frame.parts[part];
    if(owner.part!=part||owner.gpuSerial!=g_meshes[part].serial||owner.detailSerial!=representation.highlightSerial){
        owner.topology=buildBodyGlow088(representation.highlightMesh?*representation.highlightMesh:g_cpuMeshes[part]);
        owner.part=part;owner.gpuSerial=g_meshes[part].serial;owner.detailSerial=representation.highlightSerial;
        owner.boundary.valid=false;++g_bodyGlowTopologyBuilds;
    }
    const auto& world=g_instanceWorld[body];const auto eye=camEye(),outward=cameraFrame(yaw,pitch,cameraRoll).outward;
    auto& cached=owner.boundary;
    const auto equalPoint=[](Vec3 a,Vec3 b){return a.x==b.x&&a.y==b.y&&a.z==b.z;};
    if(cached.valid&&cached.ortho==g_cameraOrtho&&std::equal(world.m,world.m+16,cached.world.m)&&
       equalPoint(cached.eye,eye)&&equalPoint(cached.outward,outward))return cached.boundary;
    cached.boundary.clear();cached.valid=true;cached.world=world;cached.eye=eye;cached.outward=outward;cached.ortho=g_cameraOrtho;
    const auto inverse=world.inverted();const auto localEye=inverse.transformPoint(eye),localOutward=inverse.transformDir(outward);
    const double determinant=world.m[0]*(world.m[5]*world.m[10]-world.m[9]*world.m[6])-world.m[4]*(world.m[1]*world.m[10]-world.m[9]*world.m[2])+world.m[8]*(world.m[1]*world.m[6]-world.m[5]*world.m[2]);
    const double orientation=determinant<0?-1.:1.;
    auto& topology=owner.topology;
    for(size_t i=0;i<topology.facing.size();++i){
        const auto& triangle=topology.triangles[i];
        topology.facing[i]=orientation*triangle.normal.dot(g_cameraOrtho?localOutward:localEye-triangle.center)>=0;
    }
    for(const auto& edge:topology.edges){
        const auto front=topology.facing[edge.first];
        bool boundary=edge.second==UINT32_MAX||front!=topology.facing[edge.second];
        for(auto at=edge.extra;!boundary&&at!=UINT32_MAX;at=topology.extra[at].next)
            boundary=front!=topology.facing[topology.extra[at].face];
        if(!boundary)continue;
        for(u32 vertex:{edge.a,edge.b}){
            const auto& p=topology.points[vertex];const auto q=world.transformPoint({p[0],p[1],p[2]});
            cached.boundary.insert(cached.boundary.end(),{static_cast<float>(q.x),static_cast<float>(q.y),static_cast<float>(q.z)});
        }
    }
    ++g_bodyGlowBoundaryBuilds;return cached.boundary;
}
