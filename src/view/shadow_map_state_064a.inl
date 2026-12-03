// The light framebuffer stores only depth. Keep the vertex-position expression
// identical to the normal/depth pass and share all occurrence/deformation draws.
struct ShadowDepthProgram088 {
    GLuint id=0;GLint view=-1,proj=-1,model=-1,models=-1,instanced=-1;
};
static ShadowDepthProgram088 g_shadowDepth088;
static bool g_keyShadowDepthOnly088=true; // diagnostic comparison uses the original normal/depth pass
static void initializeShadowDepth088(){
    constexpr auto vertex=R"(#version 330 core
layout(location=0) in vec3 P;
uniform mat4 view,proj,model,modelBatch[32]; uniform bool instanced;
void main(){mat4 world=instanced?modelBatch[gl_InstanceID]:model;vec4 v=view*world*vec4(P,1.);gl_Position=proj*v;}
)";
    constexpr auto fragment=R"(#version 330 core
void main(){}
)";
    const GLuint p=mkProg(vertex,fragment);
    GLint linked=0;glGetProgramiv(p,GL_LINK_STATUS,&linked);
    if(!linked){
        using DeleteProgram=void(APIENTRY*)(GLuint);
        if(auto drop=reinterpret_cast<DeleteProgram>(studio_shader_cache::address("glDeleteProgram")))drop(p);
        return;
    }
    g_shadowDepth088={p,glGetUniformLocation(p,"view"),glGetUniformLocation(p,"proj"),glGetUniformLocation(p,"model"),
                       glGetUniformLocation(p,"modelBatch[0]"),glGetUniformLocation(p,"instanced")};
}

// Display-only key-light visibility. Native solids remain authoritative.
static GLuint g_keyShadowFbo064=0,g_keyShadowDepth064=0;
static Mat4 g_keyShadowMatrix064;
static float g_keyShadowTexel064=0;
static bool g_keyShadowReady064=false;
static constexpr int kKeyShadowSize064=2048;
static void bindKeyShadow064(){
    glUniform1f(glGetUniformLocation(pSolid,"keyShadowStrength"),g_keyShadowReady064?g_contactShadowStrength:0.f);
    GLfloat matrix[16];for(int k=0;k<16;++k)matrix[k]=(GLfloat)g_keyShadowMatrix064.m[k];
    glUniformMatrix4fv(glGetUniformLocation(pSolid,"keyShadowMatrix"),1,GL_FALSE,matrix);
    glUniform1f(glGetUniformLocation(pSolid,"keyShadowTexelWorld"),g_keyShadowTexel064);
    glUniform1i(glGetUniformLocation(pSolid,"keyShadowMap"),3);
    glActiveTexture(GL_TEXTURE0+3);glBindTexture(GL_TEXTURE_2D,g_keyShadowDepth064);glActiveTexture(GL_TEXTURE0);
}
