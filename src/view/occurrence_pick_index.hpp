#pragma once
#include "ark/core.hpp"

namespace ark::studio {

// Broad phase for the currently displayed occurrence poses. Invalid or dynamic
// bounds are always narrow-tested. Results retain the viewport's pick order.
class OccurrencePickIndex {
    struct Node { AABB bounds; size_t begin=0, end=0, left=0, right=0,parent=SIZE_MAX; };
    std::vector<AABB> boxes_;
    std::vector<size_t> order_, always_, leaves_;
    std::vector<Node> nodes_;

    static bool usable(const AABB& b) {
        return b.valid() && std::isfinite(b.mn.x) && std::isfinite(b.mn.y) && std::isfinite(b.mn.z)
                         && std::isfinite(b.mx.x) && std::isfinite(b.mx.y) && std::isfinite(b.mx.z);
    }
    static bool intersects(const Ray& r,const AABB& b) {
        f64 enter=0, leave=std::numeric_limits<f64>::infinity();
        auto slab=[&](f64 o,f64 d,f64 lo,f64 hi) {
            if(d==0) return o>=lo && o<=hi;
            f64 a=(lo-o)/d, z=(hi-o)/d;
            if(a>z) std::swap(a,z);
            enter=std::max(enter,a);leave=std::min(leave,z);
            return enter<=leave;
        };
        return slab(r.o.x,r.d.x,b.mn.x,b.mx.x) && slab(r.o.y,r.d.y,b.mn.y,b.mx.y)
            && slab(r.o.z,r.d.z,b.mn.z,b.mx.z);
    }
    size_t build(size_t begin,size_t end,size_t parent=SIZE_MAX) {
        const size_t index=nodes_.size();
        nodes_.push_back({});
        AABB bounds;
        for(size_t j=begin;j<end;++j) bounds.grow(boxes_[order_[j]]);
        nodes_[index]={bounds,begin,end,0,0,parent};
        if(end-begin<=8) {
            for(size_t j=begin;j<end;++j)leaves_[order_[j]]=index;
            return index;
        }
        const Vec3 e=bounds.extent();
        const int axis=e.x>=e.y && e.x>=e.z?0:e.y>=e.z?1:2;
        auto centre=[&](size_t i){const Vec3 p=boxes_[i].center();return axis==0?p.x:axis==1?p.y:p.z;};
        const size_t mid=begin+(end-begin)/2;
        std::nth_element(order_.begin()+begin,order_.begin()+mid,order_.begin()+end,
            [&](size_t i,size_t j){const auto a=centre(i),b=centre(j);return a==b?i<j:a<b;});
        const auto left=build(begin,mid,index),right=build(mid,end,index);
        nodes_[index].left=left;nodes_[index].right=right;
        return index;
    }
    void visit(size_t index,const Ray& ray,std::vector<size_t>& found) const {
        const auto& node=nodes_[index];
        if(!intersects(ray,node.bounds)) return;
        if(node.left) {visit(node.left,ray,found);visit(node.right,ray,found);return;}
        for(size_t j=node.begin;j<node.end;++j) {
            const size_t i=order_[j];
            if(intersects(ray,boxes_[i])) found.push_back(i);
        }
    }
    void refitNode(size_t index){
        auto& n=nodes_[index];n.bounds={};
        if(n.left){n.bounds.grow(nodes_[n.left].bounds);n.bounds.grow(nodes_[n.right].bounds);}
        else for(size_t j=n.begin;j<n.end;++j)n.bounds.grow(boxes_[order_[j]]);
    }
public:
    static bool equalBounds(const AABB& a,const AABB& b){
        return a.mn.x==b.mn.x && a.mn.y==b.mn.y && a.mn.z==b.mn.z &&
               a.mx.x==b.mx.x && a.mx.y==b.mx.y && a.mx.z==b.mx.z;
    }
    // The existing inverse transform returns identity for singular matrices.
    // Leave those and non-affine placements to the original narrow phase.
    static AABB worldBounds(const AABB& local,const Mat4& world) {
        if(!usable(local) || world.m[3]!=0 || world.m[7]!=0 || world.m[11]!=0 || world.m[15]!=1)
            return {};
        const auto det=world.determinant();
        const double maxBasis=std::max({world.transformDir({1,0,0}).len(),world.transformDir({0,1,0}).len(),world.transformDir({0,0,1}).len()});
        if(!std::isfinite(det)||std::abs(det)<=K_EPS*std::max(1.,maxBasis*maxBasis*maxBasis)) return {};
        auto bounds=local.transformed(world);
        if(!usable(bounds)) return {};
        const auto pad=[](f64 lo,f64 hi){return 1e-8 + 1e-12*std::max(std::abs(lo),std::abs(hi));};
        const Vec3 epsilon{pad(bounds.mn.x,bounds.mx.x),pad(bounds.mn.y,bounds.mx.y),pad(bounds.mn.z,bounds.mx.z)};
        bounds.mn=bounds.mn-epsilon;bounds.mx=bounds.mx+epsilon;
        return bounds;
    }
    template<class Bounds>
    void update(size_t count,bool topologyChanged,Bounds bounds) {
        bool rebuild=topologyChanged || boxes_.size()!=count;
        boxes_.resize(count);
        std::vector<size_t> changed;
        for(size_t i=0;i<count;++i) {
            const auto next=bounds(i,boxes_[i]);
            if(!rebuild && equalBounds(next,boxes_[i]))continue;
            rebuild|=usable(next)!=usable(boxes_[i]);
            if(!rebuild && leaves_[i]!=SIZE_MAX)changed.push_back(leaves_[i]);
            boxes_[i]=next;
        }
        if(rebuild) {
            order_.clear();always_.clear();nodes_.clear();leaves_.assign(count,SIZE_MAX);
            for(size_t i=0;i<count;++i) (usable(boxes_[i])?order_:always_).push_back(i);
            if(!order_.empty()) build(0,order_.size());
        } else if(!changed.empty()) {
            if(changed.size()>nodes_.size()/4){
                for(size_t i=nodes_.size();i-->0;)refitNode(i);
            }else{
                std::vector<unsigned char> marked(nodes_.size());
                std::vector<size_t> path;
                for(size_t leaf:changed) for(size_t i=leaf;i!=SIZE_MAX && !marked[i];i=nodes_[i].parent){
                    marked[i]=1;path.push_back(i);
                }
                std::sort(path.begin(),path.end(),std::greater<size_t>());
                for(size_t i:path)refitNode(i);
            }
        }
    }
    size_t storageBytes() const {
        return boxes_.capacity()*sizeof(AABB)+(order_.capacity()+always_.capacity()+leaves_.capacity())*sizeof(size_t)+nodes_.capacity()*sizeof(Node);
    }
    void query(const Ray& ray,std::vector<size_t>& result) const {
        result=always_;
        if(!nodes_.empty())visit(0,ray,result);
        std::sort(result.begin(),result.end());
    }
};
}
