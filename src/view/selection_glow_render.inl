// Pixel-width geometry keeps the halo independent of the driver's line-width
// support. Cache the selected body's four layers together when they are small.
#include "body_glow_cache.inl"
struct GlowProjection088 {
    GLuint vao=0,vbo=0;bool valid=false;u64 boundary=0;
    Mat4 camera;int x=0,y=0,w=0,h=0,perPass=0;
};
static GlowProjection088 g_glowProjection088;
static void resetSelectedBodyGlow088(){
    g_selectedGlow088={};
    if(g_glowProjection088.vbo)glDeleteBuffers(1,&g_glowProjection088.vbo);
    if(g_glowProjection088.vao)glDeleteVertexArrays(1,&g_glowProjection088.vao);
    g_glowProjection088={};
}

static void drawSelectedFaceGlow(const SurfaceFrame& frame){
    static const std::vector<float> empty;
    const bool body=selBody>=0 && static_cast<size_t>(selBody)<g_instancePart.size() && displayInstance(selBody) && g_pickKind==0;
    const auto& outline=body?cachedSelectedBodyBoundary(selBody,frame):empty;
    const auto& faces=g_selectionFaceBoundary;
    if(outline.empty()&&faces.empty()){
        if(!body && (g_selectedGlow088.part!=SIZE_MAX || g_glowProjection088.vao))resetSelectedBodyGlow088();
        return;
    }
    auto& gpu=g_glowProjection088;
    if(!gpu.vao){glGenVertexArrays(1,&gpu.vao);glGenBuffers(1,&gpu.vbo);}
    glViewport(viewX,winH-viewY-viewH,viewW,viewH);glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LEQUAL);glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glUseProgram(pSketch);
    GLfloat identity[16]={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    glUniformMatrix4fv(glGetUniformLocation(pSketch,"vp"),1,GL_FALSE,identity);
    glBindVertexArray(gpu.vao);glBindBuffer(GL_ARRAY_BUFFER,gpu.vbo);glEnableVertexAttribArray(0);glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,12,nullptr);
    const auto camera=cameraProjection()*cameraView();
    Vec3 halo{1,.69,.25};
    if(selBody>=0&&static_cast<size_t>(selBody)<g_instancePart.size()){
        const auto& look=frame.parts[g_instancePart[selBody]].appearance;
        if(look.emissionIntensity>0)halo=look.emissionColor;
    }
    const float widths[]={17,11,6,2.4f},alpha[]={.055f,.10f,.22f,.97f};
    const GLint tint=glGetUniformLocation(pSketch,"tint");
    auto color=[&](int pass){glUniform4f(tint,static_cast<float>(halo.x),static_cast<float>(halo.y),static_cast<float>(halo.z),alpha[pass]);};
    const bool reusable=body&&faces.empty();
    if(!(reusable && gpu.valid && gpu.boundary==g_bodyGlowBoundaryBuilds &&
         gpu.x==viewX && gpu.y==viewY && gpu.w==viewW && gpu.h==viewH &&
         std::equal(camera.m,camera.m+16,gpu.camera.m))){
        struct Segment{float ax,ay,az,bx,by,bz,nx,ny;};
        auto project=[&](const float* p,float& x,float& y,float& z){
            const double w=camera.m[3]*p[0]+camera.m[7]*p[1]+camera.m[11]*p[2]+camera.m[15];
            if(w<=1e-6)return false;
            const auto clip=camera.transformPoint({p[0],p[1],p[2]});
            x=viewX+static_cast<float>((clip.x/w+1)*viewW*.5);y=viewY+static_cast<float>((1-clip.y/w)*viewH*.5);
            z=static_cast<float>(clip.z/w)-.000002f;return true;
        };
        auto segment=[&](const float* endpoints,Segment& s){
            if(!project(endpoints,s.ax,s.ay,s.az)||!project(endpoints+3,s.bx,s.by,s.bz))return false;
            const float dx=s.bx-s.ax,dy=s.by-s.ay,len=std::hypot(dx,dy);if(len<.01f)return false;
            s.nx=-dy/len;s.ny=dx/len;return true;
        };
        std::vector<float> vertices;
        auto put=[&](float x,float y,float z){vertices.insert(vertices.end(),{2*(x-viewX)/viewW-1,1-2*(y-viewY)/viewH,z});};
        auto quad=[&](const Segment& s,int pass){
            const float nx=s.nx*widths[pass]*.5f,ny=s.ny*widths[pass]*.5f;
            put(s.ax+nx,s.ay+ny,s.az);put(s.ax-nx,s.ay-ny,s.az);put(s.bx+nx,s.by+ny,s.bz);
            put(s.bx+nx,s.by+ny,s.bz);put(s.ax-nx,s.ay-ny,s.az);put(s.bx-nx,s.by-ny,s.bz);
        };
        const size_t total=(outline.size()+faces.size())/6;
        constexpr size_t limit=8*1024*1024/(4*18*sizeof(float));
        gpu.valid=false;
        if(total<=limit){
            std::vector<Segment> projected;projected.reserve(total);
            for(const auto* lines:{&faces,&outline})for(size_t i=0;i+5<lines->size();i+=6){
                Segment s;if(segment(lines->data()+i,s))projected.push_back(s);
            }
            vertices.reserve(projected.size()*4*18);
            for(int pass=0;pass<4;++pass)for(const auto& item:projected)quad(item,pass);
            glBufferData(GL_ARRAY_BUFFER,static_cast<GLsizeiptr>(vertices.size()*sizeof(float)),vertices.data(),GL_DYNAMIC_DRAW);
            gpu.perPass=static_cast<int>(projected.size()*6);gpu.valid=reusable;gpu.boundary=g_bodyGlowBoundaryBuilds;
            gpu.x=viewX;gpu.y=viewY;gpu.w=viewW;gpu.h=viewH;gpu.camera=camera;
        }else{
            // A disconnected mesh can have very many silhouette edges. Stream
            // bounded chunks in the same pass order instead of retaining four copies.
            constexpr size_t chunk=2048;
            vertices.reserve(chunk*18);
            auto flush=[&]{if(vertices.empty())return;
                glBufferData(GL_ARRAY_BUFFER,static_cast<GLsizeiptr>(vertices.size()*sizeof(float)),vertices.data(),GL_DYNAMIC_DRAW);
                glDrawArrays(GL_TRIANGLES,0,static_cast<GLsizei>(vertices.size()/3));vertices.clear();};
            for(int pass=0;pass<4;++pass){
                color(pass);
                for(const auto* lines:{&faces,&outline})for(size_t i=0;i+5<lines->size();i+=6){
                    Segment s;if(segment(lines->data()+i,s))quad(s,pass);
                    if(vertices.size()>=chunk*18)flush();
                }
                flush();
            }
            glDepthMask(GL_TRUE);glViewport(0,0,winW,winH);return;
        }
    }
    for(int pass=0;pass<4;++pass){color(pass);glDrawArrays(GL_TRIANGLES,pass*gpu.perPass,gpu.perPass);}
    glDepthMask(GL_TRUE);glViewport(0,0,winW,winH);
}
