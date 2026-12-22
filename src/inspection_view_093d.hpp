#pragma once
#include "ark/io.hpp"
#include "ark/model.hpp"
namespace ark {
// 093D: what the snapshot tool shows an agent. One image holds a single view, a
// sheet of standard views at one scale, or recorded instants of a motion.
// Display triangles only: sizes come from their bounds, never from the B-rep.
struct InspectionSelection {u64 feature=0,node=0;int copy=-1;bool useNode=false;};
struct InspectionResult {arkjson::Value evidence;std::vector<u64> features;std::string view;};
// Snapshot arguments this renderer reads: view, views, camera, section, motion,
// motion_time_s, times_s, frames, part_colors, media_time_s, expected_revision.
InspectionResult renderInspection(Document&,u64 revision,const arkjson::Value& args,const InspectionSelection&,bool inlineImage,Image&);
}
