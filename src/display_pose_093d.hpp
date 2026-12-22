#pragma once
#include "ark/assembly.hpp"
#include "ark/motion_graph.hpp"
#include <map>
#include <string>
#include <vector>
// 093D: where each visible body stands in an image, at rest or at a recorded
// motion time. Shared by visualize_render and the snapshot tool.
namespace ark::display_pose {
// Solved placements, or every result body at the origin in a document without an assembly.
std::vector<AssemblyPlacement> rest(const Document&);
// A current, verified bake. Construction throws MOTION_NOT_FOUND,
// MOTION_NOT_BAKED or VISUALIZE_MOTION_STALE instead of showing another motion.
class Motion {
public:
    Motion(Document&,const std::string& name);
    const BakedMotionFrames& frames() const{return frames_;}
    arkjson::Value source() const{return source_.json();}
    size_t frameAt(double seconds) const; // nearest earlier recorded frame
    void pose(std::vector<AssemblyPlacement>&,size_t frame) const;
    // Cables with an end on a moving occurrence, swept again between their ends
    // at this pose. A cable that cannot be routed there is reported, not hidden:
    // it keeps its rest shape and evidence names the reason.
    std::map<u64,Mesh> cables(const Document&,const std::vector<AssemblyPlacement>& posed,arkjson::Value& evidence) const;
    // Display offsets of exploded views this motion drives, after pose and
    // cables. Rows {channel, explode_view, factor}; null when it drives none.
    arkjson::Value explode(const Document&,std::vector<AssemblyPlacement>&,size_t frame) const;
private:
    std::string name_;BakedMotionFrames frames_;BakedMotionFramesSource source_;std::vector<u64> cables_;
};
}
