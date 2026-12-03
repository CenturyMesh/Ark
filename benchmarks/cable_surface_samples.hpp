#pragma once
#include "ark/mesh.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace ark::benchmark {
// One-way distances from deterministic display-vertex samples to the entire
// native display triangle mesh. This is a visual comparison, not a bilateral
// surface bound, clearance measurement or manufacturing validation.
struct SampledCableDistance {size_t samples=0;double rmsMm=0,maximumMm=0;};
inline SampledCableDistance compareCableSurfaceSamples(const Mesh& displayed,const Mesh& native){
    if(!displayed.vertCount()||!native.triCount()||native.idx.size()%3)
        throw std::runtime_error("Incomplete cable comparison mesh");
    for(auto index:native.idx)if(index>=native.vertCount())throw std::runtime_error("Invalid cable comparison triangle");
    auto vertex=[](const Mesh& mesh,size_t index){
        const auto v=index*3;return Vec3{mesh.pos[v],mesh.pos[v+1],mesh.pos[v+2]};
    };
    auto edge=[](Vec3 q,Vec3 a,Vec3 b){
        const auto v=b-a;const auto den=v.lensq();
        return (q-a-v*(den?std::clamp((q-a).dot(v)/den,0.,1.):0)).lensq();
    };
    SampledCableDistance result;double squared=0;
    const auto stride=std::max<size_t>(1,displayed.vertCount()/96);
    for(size_t v=0;v<displayed.vertCount();v+=stride){
        const auto p=vertex(displayed,v);double closest=std::numeric_limits<double>::infinity();
        for(size_t t=0;t<native.idx.size();t+=3){
            const auto a=vertex(native,native.idx[t]),b=vertex(native,native.idx[t+1]),c=vertex(native,native.idx[t+2]);
            const auto normal=(b-a).cross(c-a);
            if(normal.lensq()>1e-20 && (b-a).cross(p-a).dot(normal)>=0 &&
               (c-b).cross(p-b).dot(normal)>=0 && (a-c).cross(p-c).dot(normal)>=0){
                const double height=(p-a).dot(normal);closest=std::min(closest,height*height/normal.lensq());
            }else closest=std::min({closest,edge(p,a,b),edge(p,b,c),edge(p,c,a)});
        }
        if(!std::isfinite(closest))throw std::runtime_error("Non-finite cable comparison distance");
        squared+=closest;result.maximumMm=std::max(result.maximumMm,std::sqrt(closest));++result.samples;
    }
    result.rmsMm=std::sqrt(squared/result.samples);
    return result;
}
}
