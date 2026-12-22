#pragma once
#include "ark/json.hpp"
#include "ark/mesh.hpp"
#include <memory>
#include <vector>

namespace ark {
// Read-only collision evidence on the supplied indexed triangle meshes.
// Bounded BVH traversal, fixed 1e-6 mm contact tolerance, explicit rigid frames.
// Boundary intersection and closed-oriented containment remain separate facts.
arkjson::Value inspectMeshCollision(const Mesh& a,const Mat4& aWorld,
                                    const Mesh& b,const Mat4& bWorld);
// 093D: triangles of one part in world coordinates, for screening many pairs.
// Degenerate display triangles are skipped. An optional subset selects one lump.
class PlacedTriangles {
public:
    // closed: a known answer for the same triangles, so many placements of one
    // part establish it once.
    PlacedTriangles(const Mesh&,const Mat4& world,const std::vector<u32>* triangles=nullptr,const bool* closed=nullptr);
    bool closed() const;
    bool empty() const;AABB bounds() const;
    struct Data;const Data& data() const{return *data_;}
private:
    std::shared_ptr<const Data> data_;
};
// Distance between two triangle sets; 0 when they touch or cross. The search
// stops at the first distance not above `enough`.
double placedTriangleGap(const PlacedTriangles&,const PlacedTriangles&,double enough);
// How far the sampled surface of either set reaches inside the other (closed
// meshes only): vertices, edge midpoints and triangle centres. A lower bound.
double placedTriangleDepth(const PlacedTriangles&,const PlacedTriangles&);
}
