#pragma once
#include "ark/motion_graph.hpp"
#include <atomic>
#include <map>
#include <memory>
#include <optional>
#include <set>
namespace ark {
// Derived display meshes from native cable sweeps at the recorded rigid frame
// poses. These are not authored geometry, continuous collision or fatigue evidence.
class MotionCableMesh {
    std::string bytes_;size_t positions_=0,indices_=0;bool compressed_=false;
public:
    explicit MotionCableMesh(const Mesh&);
    Mesh mesh() const;
    size_t bytes() const{return sizeof(*this)+bytes_.capacity()+1;}
};
// Derived visual skin for a round interpolating cable. Bind once to the
// native rest mesh and its validated occurrence pose. Sampling never reads
// the document or modifies geometry, solver state or manufacturing evidence.
class MotionCableDeformation {
    struct Data;
    std::shared_ptr<const Data> data_;
    explicit MotionCableDeformation(std::shared_ptr<const Data> data):data_(std::move(data)){}
    friend std::optional<MotionCableDeformation> bindMotionCableDeformation(const Document&,u64,const Mesh&,
        const std::vector<AssemblyPlacement>&,std::string&);
    friend bool sampleMotionCableDeformation(const MotionCableDeformation&,const std::vector<AssemblyPlacement>&,Mesh&);
};
std::optional<MotionCableDeformation> bindMotionCableDeformation(const Document&,u64 feature,const Mesh& restMesh,
    const std::vector<AssemblyPlacement>& restPose,std::string& reason);
bool sampleMotionCableDeformation(const MotionCableDeformation&,const std::vector<AssemblyPlacement>& pose,Mesh& output);
struct MotionCableDisplay {
    std::vector<u64> features;
    std::vector<std::shared_ptr<const MotionCableMesh>> meshes; // frame-major
    size_t frameCount=0,bytes=0,nativeRequests=0;
};
std::vector<u64> motionCableFeatures(const Document&,const BakedMotionFrames&);
// Evaluate only routes bound to changed occurrences, using the solved drag pose.
std::map<u64,Mesh> previewMovedCables(const Document&,const std::vector<AssemblyPlacement>&,
                                    const std::set<u64>& movedNodes);
// 093D: one cable swept between its ends at a pose; empty with the reason when
// no valid route exists there.
std::optional<Mesh> poseMovedCable(const Document&,u64 feature,const std::vector<AssemblyPlacement>&,std::string& reason);
MotionCableDisplay prepareMotionCableDisplay(Document&,const BakedMotionFrames&,
    const std::atomic_bool& cancelled,const std::function<void(size_t,size_t)>& progress={});
}
