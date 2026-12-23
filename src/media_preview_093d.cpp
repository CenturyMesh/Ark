#include "media_preview_093d.hpp"
#include "ark/appearance_024b.hpp"
#include "ark/exploded_view.hpp"
#include "ark/media_044b.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
namespace ark {
namespace {
struct Picture {unsigned w=0,h=0;std::vector<unsigned char> rgba;std::string caption;};
// Area-averaged reduction; pictures are never enlarged. Transparent pixels show a checker.
void place(Image& out,const Picture& picture,int x0,int y0,int width,int height){
    const double scale=std::min({1.,(double)width/picture.w,(double)height/picture.h});const int w=std::max(1,(int)std::lround(picture.w*scale)),h=std::max(1,(int)std::lround(picture.h*scale));const int left=x0+(width-w)/2,top=y0+(height-h)/2;
    for(int y=0;y<h;++y)for(int x=0;x<w;++x){
        const unsigned sx0=(unsigned)((double)x*picture.w/w),sy0=(unsigned)((double)y*picture.h/h),sx1=std::min(picture.w,std::max(sx0+1,(unsigned)std::ceil((x+1.)*picture.w/w))),sy1=std::min(picture.h,std::max(sy0+1,(unsigned)std::ceil((y+1.)*picture.h/h)));
        const double paper=((x/8+y/8)&1)?235:210;double sum[3]={0,0,0};for(unsigned sy=sy0;sy<sy1;++sy)for(unsigned sx=sx0;sx<sx1;++sx){const unsigned char* p=&picture.rgba[((size_t)sy*picture.w+sx)*4];const double a=p[3]/255.;for(int k=0;k<3;++k)sum[k]+=p[k]*a+paper*(1-a);}
        const double n=(double)(sx1-sx0)*(sy1-sy0);u8* q=&out.px[((size_t)(top+y)*out.w+left+x)*3];for(int k=0;k<3;++k)q[k]=(u8)std::clamp(std::lround(sum[k]/n),0l,255l);}
}
std::string seconds(double t){char text[32];std::snprintf(text,sizeof text,"t=%.2f s",t);return text;}
}
Image mediaPreview093D(const ImageAsset& asset,const std::string& path,const std::string& documentDirectory){
    constexpr size_t instants=6;std::vector<Picture> pictures;
    if(asset.mimeType=="image/gif"){
        auto media=decodeGif044B(mediaAssetBytes044B(asset));const size_t count=std::min(instants,media.frames.size());
        for(size_t i=0;i<count;++i){const size_t frame=count>1?i*(media.frames.size()-1)/(count-1):0;double t=0;for(size_t k=0;k<frame&&k<media.delaysS.size();++k)t+=media.delaysS[k];pictures.push_back({media.width,media.height,std::move(media.frames[frame]),seconds(t)});}
    }else if(asset.mimeType=="video/mp4"){
        std::string status,file=path;if(file.empty())file=resolvedVideoPath044B(asset,documentDirectory,status);if(file.empty())throw std::runtime_error("The clip cannot be read: "+status);
        const auto info=probeVideo044B(file);const double last=std::max(0.,info.durationS-(info.fps>0?1./info.fps:.04));for(size_t i=0;i<instants;++i){const double t=last*(double)i/(instants-1);auto frame=videoFrameAt044B(file,t,640);pictures.push_back({frame.width,frame.height,std::move(frame.rgba),seconds(t)});}
    }else pictures.push_back({asset.width,asset.height,decodeImageAssetRGBA(asset),{}});
    if(pictures.empty()||!pictures[0].w||!pictures[0].h)throw std::runtime_error("The image has no pixels to show");
    Image out;const int columns=pictures.size()==1?1:pictures.size()<=4?2:3,rows=(int)((pictures.size()+(size_t)columns-1)/(size_t)columns);
    if(pictures.size()==1){const double scale=std::min({1.,1024./pictures[0].w,1024./pictures[0].h});out.w=std::max(1,(int)std::lround(pictures[0].w*scale));out.h=std::max(1,(int)std::lround(pictures[0].h*scale));}
    else{const double scale=std::min({1.,420./pictures[0].w,300./pictures[0].h});out.w=columns*((int)std::lround(pictures[0].w*scale)+8)+8;out.h=rows*((int)std::lround(pictures[0].h*scale)+24)+8;}
    out.px.assign((size_t)out.w*out.h*3,248);const u8 ink[3]={38,44,52};
    if(pictures.size()==1)place(out,pictures[0],0,0,out.w,out.h);
    else for(size_t i=0;i<pictures.size();++i){const int w=(out.w-8)/columns,h=(out.h-8)/rows,x=8+(int)(i%(size_t)columns)*w,y=8+(int)(i/(size_t)columns)*h;drawVisualizeText(out,pictures[i].caption,x,y+2,1,ink);place(out,pictures[i],x,y+14,w-8,h-24);}
    return out;
}
}
