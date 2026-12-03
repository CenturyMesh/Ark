#pragma once
#include "ark/brep.hpp"

namespace ark {
// Re-evaluate the analytic circular sampling used by the Studio display.
// The canonical body's tessellation, B-rep and pick triangles stay independent.
bool curvedDisplayRecipe(const Body& body);
Mesh refinedAnalyticDisplayMesh(const Body& body,unsigned level);
}
