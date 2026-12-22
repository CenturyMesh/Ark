#pragma once
#include "ark/io.hpp"
#include "ark/media_044b.hpp"
#include "ark/model.hpp"
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>
// 093D: one software renderer for visualize_render and the snapshot tool. It
// draws display triangles of placed bodies; it never evaluates or measures CAD.
namespace ark::scene_render {
struct Triangle {Vec3 p[3],n[3],face;int owner=-1;size_t material=0;int patch=-1;float metallic=0,roughness=.55f;};
struct Owner {u64 node=0,feature=0;int copy=0;std::string name;bool closed=false;}; // closed: a solid, so a section can show its cut face
// Display triangles of placed bodies with their authored appearance.
class Scene {
public:
    // Draws sampled extrusions, sketch cuts and notched tubes with flat walls, as
    // Studio does. visualize_render keeps its earlier shading of those bodies.
    bool hardSampledWalls=false;
    std::vector<Triangle> triangles;std::vector<SnapshotMaterial> materials;std::vector<Owner> owners;AABB bounds;
    // override_ replaces the display mesh of a body at this pose (a cable that
    // follows its ends). Returns false when the body has no display triangles.
    bool add(const Document&,const Body&,const AssemblyPlacement&,SnapshotAppearanceOptions044B&,const Mesh* override_=nullptr);
    void clear();
private:
    std::unordered_map<u64,Mesh> meshes_;std::unordered_map<u64,std::vector<SnapshotMaterial>> styles_;std::unordered_map<u64,std::vector<int>> patches_;
};
struct Camera {Vec3 direction{1,-1,.8},up{0,0,1},target;double distance=0,fovDeg=30;bool fixedDistance=false,orthographic=false;double pixelsPerMm=0;};
// The part of the image the model is fitted into.
struct Region {double x0=0,y0=0,x1=0,y1=0,margin=.9;};
struct Section {bool active=false;Vec3 normal{1,0,0};double offset=0;}; // material on the positive side of the plane is removed
struct Style {
    std::string lighting="studio",background="light";int samples=4;
    bool faceEdges=false;    // line between B-rep faces that meet at an angle
    double occlusion=0;      // 0..1 darkening of concave corners and narrow gaps
    std::vector<Vec3> tints; // per owner display colour; empty keeps the authored appearance
    Section section;
};
// owner: the opaque part at each pixel (-1 none); drawn: parts with at least one pixel, translucent ones included.
struct Frame {Image image;std::vector<int> owner;std::vector<bool> drawn;Camera camera;};
// Validates and orthonormalises the camera, then fits it to box unless its
// distance (or, orthographic, its scale) is fixed.
Camera fitCamera(Camera,const AABB& box,int width,int height,const Region&);
Frame render(const Scene&,const Camera& fitted,int width,int height,const Region&,const Style&);
}
