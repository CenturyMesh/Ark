#include "ark/brep.hpp"
#include "ark/native_backend.hpp"
#include "ark/iteration_history.hpp"
#include "../src/native_mesh_wire_088a.hpp"
#include <future>
#include <iostream>
#include <stdexcept>

namespace {
using namespace ark;using V=arkjson::Value;
void check(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
size_t allocation(const V& v){size_t n=sizeof(V)+v.str.capacity()+1+v.arr.capacity()*sizeof(V)+v.obj.capacity()*sizeof(std::pair<std::string,V>);for(const auto& x:v.arr)n+=allocation(x)-sizeof(V);for(const auto& x:v.obj)n+=x.first.capacity()+1+allocation(x.second)-sizeof(V);return n;}
V fixture(){
    V result=V::makeObj(),mesh=V::makeObj(),pos=V::makeArr(),idx=V::makeArr(),spans=V::makeArr(),report=V::makeObj();
    for(int i=0;i<12000;++i){pos.arr.push_back(V::makeNum((i%3==0?0.:i%3==1?1.:0.)+i/3*1.0000000000000002));pos.arr.push_back(V::makeNum(i%3==2?1.:0.));pos.arr.push_back(V::makeNum(.12345678901234567));idx.arr.push_back(V::makeNum(i));}
    mesh.set("pos",pos);mesh.set("idx",idx);mesh.set("face_spans",spans);report.set("synthetic_metric",V::makeNum(10));report.set("retention_test_notes",V::makeStr(std::string(12000,'q')));result.set("mesh",mesh);result.set("report",report);result.set("synthetic_payload",V::makeBool(true));return result;
}
void wireRoundTrip(const V& source){
    using namespace native_mesh_wire;
    V authored=source, restored;
    std::string bytes;
    check(encode(authored,bytes),"Large native mesh did not negotiate binary channels");
    check(bytes.size()<source.dump().size(),"Typed channels failed to reduce the wire size");
    check(decode(bytes,restored)&&restored.dump()==source.dump(),"Native binary round trip changed fields, precision or order");
    Channels direct;
    V metadata;
    check(decode(bytes,metadata,&direct),"Direct native mesh decoding failed");
    check(metadata.find("mesh")->find("pos")->isNull()&&metadata.find("mesh")->find("idx")->isNull(),"Direct decode expanded a numeric JSON tree");
    check(direct.positions.size()==36000&&direct.indices.size()==12000,"Direct channel counts mismatch");
    std::string fromTyped;
    check(encode(metadata,fromTyped,&direct)&&fromTyped==bytes,"Direct worker arrays changed the canonical transport");
    V fallback=V::makeObj(), empty=V::makeObj();
    empty.set("pos",V::makeArr());empty.set("idx",V::makeArr());fallback.set("mesh",std::move(empty));
    const auto legacy=fallback.dump();
    check(!encode(fallback,fromTyped)&&fallback.dump()==legacy,"Empty legacy display mesh changed");
    check(decode(legacy,restored,&direct)&&restored.dump()==legacy&&direct.positions.empty(),"Legacy worker JSON compatibility failed");

    auto resign=[](std::string& data){
        data.resize(data.size()-64);
        data+=iterationSha256(data);
    };
    auto rejects=[&](const std::string& data){
        V out=V::makeStr("unchanged");
        Channels current;current.positions={12.5};current.indices={0};
        try{if(decode(data,out,&current))return false;}catch(const std::runtime_error&){}
        return out.t==V::Str&&out.str=="unchanged"&&current.positions==std::vector<double>{12.5}&&current.indices==std::vector<std::uint32_t>{0};
    };
    std::string corrupted=bytes;corrupted[25]^=1;
    check(rejects(corrupted),"Corrupt native mesh digest accepted");
    check(rejects(bytes.substr(0,bytes.size()-1))&&rejects(bytes+"x"),"Truncated or trailing native mesh payload accepted");
    corrupted=bytes;corrupted[8]=char(0xff);corrupted[9]=char(0xff);corrupted[10]=char(0xff);corrupted[11]=char(0xff);resign(corrupted);
    check(rejects(corrupted),"Oversized native mesh count accepted");
    corrupted=bytes;for(size_t i=0;i<8;++i)corrupted[20+i]=char(0xff);resign(corrupted);
    check(rejects(corrupted),"Non-finite mesh coordinate accepted");
    corrupted=bytes;for(size_t i=0;i<4;++i)corrupted[20+36000*8+i]=char(0xff);resign(corrupted);
    check(rejects(corrupted),"Invalid mesh index accepted");
    corrupted=bytes;const auto slot=corrupted.find("\"pos\":null",20+36000*8+12000*4);
    check(slot!=std::string::npos,"Mesh metadata fixture lacks position slot");
    corrupted.replace(slot,10,"\"pos\":true");resign(corrupted);
    check(rejects(corrupted),"Malformed metadata slot accepted");
}
void run(){
    const auto source=fixture();wireRoundTrip(source);const auto raw=allocation(source);NativePayload payload(source);const auto packed=payload.allocatedBytes();check(payload.packedMesh()&&packed*4<raw,"Lossless typed channels substantially compact the identical JSON mesh fixture");
    const auto a=nativeResultMesh(source),b=nativeResultMesh(payload);check(a.pos==b.pos&&a.idx==b.idx&&a.nrm==b.nrm,"Packed native display conversion preserves the existing float32 mesh exactly");check(payload.allocatedBytes()==packed,"Typed display conversion does not materialize JSON numeric arrays");
    for(int i=0;i<3;++i){auto copy=payload.copyValue();check(copy.dump()==source.dump(),"Independent cache reads preserve every original numeric value and metadata field");copy.set("report",V{});check(payload.allocatedBytes()==packed&&payload.find("report")->find("synthetic_metric")->num==10,"Independent reads neither retain expanded arrays nor mutate cached evidence");}
    Body first;first.nativeData=payload;first.baked=std::make_unique<Mesh>(b);Body second=first;
    check(first.nativeData.ownerIdentity()==second.nativeData.ownerIdentity()&&first.baked.get()==second.baked.get(),"Body copies share immutable native and mesh owners");
    second.nativeData.mutate([](V& value){V report=*value.find("report");report.set("synthetic_metric",V::makeNum(20));value.set("report",report);});
    check(first.nativeData.find("report")->find("synthetic_metric")->num==10&&second.nativeData.find("report")->find("synthetic_metric")->num==20,"Native edit detaches and preserves baseline evidence");check(payload.allocatedBytes()==packed,"Editing a copy does not expand the baseline payload");
    second.baked.mutate([](Mesh& mesh){mesh.pos[0]+=5;mesh.computeNormals();});check(first.baked->pos[0]!=second.baked->pos[0]&&first.baked.get()!=second.baked.get(),"Mesh edit detaches and preserves the original mesh");
    const auto* stable=&payload.value();std::vector<std::future<const V*>> jobs;for(int i=0;i<8;++i)jobs.push_back(std::async(std::launch::async,[&]{return &payload.value();}));for(auto& job:jobs)check(job.get()==stable,"Concurrent full reads share one immutable expansion");
    check(payload.dump()==source.dump(),"Lazy expansion preserves all original double coordinates, indices, metadata and JSON order");check(payload.maximumRetainedBytes()>=payload.allocatedBytes(),"Candidate accounting bounds the optional full JSON expansion");
    const auto expandedBytes=payload.allocatedBytes();const auto retained=payload.compacted();
    check(retained.ownerIdentity()!=payload.ownerIdentity()&&retained.allocatedBytes()<=packed&&payload.allocatedBytes()==expandedBytes,"Retention detaches only the expanded cache, preserving the source owner and charging packed allocations");
#ifdef _WIN32
    check(retained.allocatedBytes()+10000<packed,"Windows retained metadata uses the system lossless compressor without changing its values");
#endif
    std::vector<std::future<const V*>> metadataJobs;for(int i=0;i<8;++i)metadataJobs.push_back(std::async(std::launch::async,[&]{return &retained.metadata();}));const V* metadataOwner=nullptr;for(auto& job:metadataJobs){const auto* value=job.get();if(!metadataOwner)metadataOwner=value;check(value==metadataOwner,"Concurrent retained metadata reads decode once into one immutable owner");}
    check(nativeResultMesh(retained).pos==b.pos&&retained.dump()==source.dump(),"Recompacted retention preserves every float64 value, display channel, metadata field and JSON order");
    std::cout<<"geometry_storage raw_json_allocation_bytes="<<raw<<" packed_allocation_bytes="<<packed<<" body_copies=2 native_owners=1 mesh_owners=1\n";
    V malformed=source;V mesh=*malformed.find("mesh");V indices=*mesh.find("idx");indices.arr[0]=V::makeNum(-1);mesh.set("idx",indices);malformed.set("mesh",mesh);NativePayload invalid(malformed);bool rejected=false;try{(void)nativeResultMesh(invalid);}catch(...){rejected=true;}check(rejected,"Malformed indices remain rejected after storage compaction");
    V repeated=source;mesh=*source.find("mesh");mesh.obj.push_back({"pos",V::makeStr("invalid duplicate")});repeated.set("mesh",mesh);NativePayload duplicate(repeated);check(!duplicate.packedMesh()&&duplicate.dump()==repeated.dump(),"Packing does not normalize or lose duplicate-key Value inputs");
}
}
int main(){try{run();return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
