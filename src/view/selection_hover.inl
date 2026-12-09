static GLuint selectionStrokeProgram(){static GLuint program=0;if(!program)program=mkProg(VS_FEATURE_EDGE,R"(#version 330 core
noperspective in vec2 local;flat in float segmentLength;uniform float width;uniform vec4 tint;out vec4 o;
void main(){vec2 p=vec2(local.x-clamp(local.x,0.,segmentLength),local.y);float coverage=1.-smoothstep(-.65,.65,length(p)-width*.5);if(coverage<.005)discard;o=vec4(tint.rgb,coverage*tint.a);})");return program;}
static void drawSelectedReferenceEdges(){
    if(g_selectionEdgeLines.empty())return;static GLuint vao=0,vbo=0;static u64 generation=~u64(0);static GLsizei count=0;if(!vao){glGenVertexArrays(1,&vao);glGenBuffers(1,&vbo);}
    if(generation!=g_selectionGeometrySerial){generation=g_selectionGeometrySerial;std::vector<float> vertices;static const float corners[6][2]={{0,-1},{1,-1},{1,1},{0,-1},{1,1},{0,1}};for(size_t at=0;at+5<g_selectionEdgeLines.size();at+=6)for(const auto& corner:corners){vertices.insert(vertices.end(),g_selectionEdgeLines.begin()+at,g_selectionEdgeLines.begin()+at+6);vertices.insert(vertices.end(),{corner[0],corner[1]});}count=(GLsizei)vertices.size()/8;glBindVertexArray(vao);glBindBuffer(GL_ARRAY_BUFFER,vbo);glBufferData(GL_ARRAY_BUFFER,(GLsizeiptr)(vertices.size()*sizeof(float)),vertices.empty()?nullptr:vertices.data(),GL_DYNAMIC_DRAW);glEnableVertexAttribArray(0);glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,32,nullptr);glEnableVertexAttribArray(1);glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,32,(void*)12);glEnableVertexAttribArray(2);glVertexAttribPointer(2,2,GL_FLOAT,GL_FALSE,32,(void*)24);}
    glViewport(viewX,winH-viewY-viewH,viewW,viewH);glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LEQUAL);glDepthMask(GL_FALSE);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);GLuint program=selectionStrokeProgram();glUseProgram(program);auto vp=cameraProjection()*cameraView();float matrix[16];for(int i=0;i<16;++i)matrix[i]=(float)vp.m[i];glUniformMatrix4fv(glGetUniformLocation(program,"vp"),1,GL_FALSE,matrix);auto identity=Mat4::identity();for(int i=0;i<16;++i)matrix[i]=(float)identity.m[i];glUniformMatrix4fv(glGetUniformLocation(program,"model"),1,GL_FALSE,matrix);glUniform2f(glGetUniformLocation(program,"viewport"),(float)viewW,(float)viewH);glUniform1f(glGetUniformLocation(program,"width"),3.f);glUniform4f(glGetUniformLocation(program,"tint"),.97f,.62f,.28f,.98f);glBindVertexArray(vao);glDrawArrays(GL_TRIANGLES,0,count);glDepthMask(GL_TRUE);glViewport(0,0,winW,winH);
}
// 090B: the Edge overlay owns these buffers only while it is drawn for the
// current scene. 192 bytes per mesh edge: never keep them past that. GL thread only.
static std::map<size_t,GPULines> g_meshPointerEdgeBuffers090B;
static std::set<size_t> g_meshPointerEdgeUploaded090B;
static u64 g_meshPointerEdgeSerial090B=~u64(0);
static void releaseMeshPointerEdgeBuffers090B(){
    for(auto& item:g_meshPointerEdgeBuffers090B){if(item.second.vbo)glDeleteBuffers(1,&item.second.vbo);if(item.second.vao)glDeleteVertexArrays(1,&item.second.vao);}
    g_meshPointerEdgeBuffers090B.clear();g_meshPointerEdgeUploaded090B.clear();g_meshPointerEdgeSerial090B=~u64(0);
}
// Scene rebuild, New/Open: every pointer overlay and derived adjacency leaves.
static void releaseMeshPointerOverlay090B(){releaseMeshPointerEdgeBuffers090B();releasePointerReferenceCaches090B();}
// Smart measurement and hover keep the adjacency alive while they still read it.
static void releaseIdleMeshPointerOverlay090B(){
    if(g_pickKind==2&&g_showEdges&&!g_allSheetsFlat&&!g_stockMode)return;
    if(!g_meshPointerEdgeBuffers090B.empty())releaseMeshPointerEdgeBuffers090B();
    if(g_pickKind!=1&&g_pickKind!=2&&(!g_meshPointerTopologies.empty()||g_projectedReferenceEdges.capacity())&&GetTickCount64()-g_pointerReferenceUsed090B>5000)releasePointerReferenceCaches090B();
}
static void drawMeshPointerEdges(){
    if(g_pickKind!=2||!g_showEdges||g_allSheetsFlat||g_stockMode){releaseIdleMeshPointerOverlay090B();return;}
    auto& buffers=g_meshPointerEdgeBuffers090B;auto& serial=g_meshPointerEdgeSerial090B;auto& uploaded=g_meshPointerEdgeUploaded090B;
    if(serial!=g_displayMeshSerial){serial=g_displayMeshSerial;uploaded.clear();}
    glViewport(viewX,winH-viewY-viewH,viewW,viewH);glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LEQUAL);glDepthMask(GL_FALSE);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glUseProgram(pFeatureEdge);auto vp=cameraProjection()*cameraView();float matrix[16];for(int i=0;i<16;++i)matrix[i]=(float)vp.m[i];glUniformMatrix4fv(glGetUniformLocation(pFeatureEdge,"vp"),1,GL_FALSE,matrix);glUniform2f(glGetUniformLocation(pFeatureEdge,"viewport"),(float)viewW,(float)viewH);glUniform1f(glGetUniformLocation(pFeatureEdge,"width"),.85f);
    for(size_t body=0;body<g_bodyIds.size();++body){if(!displayInstance(body)||!meshPointerBody(body))continue;size_t part=g_instancePart[body];if(part>=g_cpuMeshes.size()||part>=g_partPicks.size()||std::any_of(g_partPicks[part].edgeNames.begin(),g_partPicks[part].edgeNames.end(),[](const std::string& name){return !name.empty();}))continue;auto& buffer=buffers[part];
        if(!uploaded.count(part)){uploaded.insert(part);if(!buffer.vao){glGenVertexArrays(1,&buffer.vao);glGenBuffers(1,&buffer.vbo);}std::vector<float> vertices;static const float corners[6][2]={{0,-1},{1,-1},{1,1},{0,-1},{1,1},{0,1}};const auto& mesh=g_cpuMeshes[part];const auto& pointerEdges=meshPointerTopology(part).edges;vertices.reserve(pointerEdges.size()*48);for(const auto& edge:pointerEdges){auto a=directMeshPoint(mesh,edge.first),b=directMeshPoint(mesh,edge.second);for(const auto& corner:corners)vertices.insert(vertices.end(),{(float)a.x,(float)a.y,(float)a.z,(float)b.x,(float)b.y,(float)b.z,corner[0],corner[1]});}buffer.verts=(int)vertices.size()/8;glBindVertexArray(buffer.vao);glBindBuffer(GL_ARRAY_BUFFER,buffer.vbo);glBufferData(GL_ARRAY_BUFFER,(GLsizeiptr)(vertices.size()*sizeof(float)),vertices.empty()?nullptr:vertices.data(),GL_STATIC_DRAW);glEnableVertexAttribArray(0);glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,32,nullptr);glEnableVertexAttribArray(1);glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,32,(void*)12);glEnableVertexAttribArray(2);glVertexAttribPointer(2,2,GL_FLOAT,GL_FALSE,32,(void*)24);}
        for(int i=0;i<16;++i)matrix[i]=(float)g_instanceWorld[body].m[i];glUniformMatrix4fv(glGetUniformLocation(pFeatureEdge,"model"),1,GL_FALSE,matrix);glBindVertexArray(buffer.vao);glDrawArrays(GL_TRIANGLES,0,buffer.verts);
    }glDepthMask(GL_TRUE);glViewport(0,0,winW,winH);
}
static void drawSelectionHover(){
    if(g_hoverReferenceFill.empty()&&g_hoverReferenceLines.empty())return;
    static GLuint vao=0,vbo=0,lineVao=0,lineVbo=0,lineProgram=0;static u64 generation=0;static GLsizei fillCount=0,lineCount=0;
    if(!vao){glGenVertexArrays(1,&vao);glGenBuffers(1,&vbo);glGenVertexArrays(1,&lineVao);glGenBuffers(1,&lineVbo);lineProgram=selectionStrokeProgram();}
    if(generation!=g_hoverReferenceGeneration){
        generation=g_hoverReferenceGeneration;fillCount=(GLsizei)g_hoverReferenceFill.size()/3;glBindVertexArray(vao);glBindBuffer(GL_ARRAY_BUFFER,vbo);glBufferData(GL_ARRAY_BUFFER,(GLsizeiptr)(g_hoverReferenceFill.size()*sizeof(float)),g_hoverReferenceFill.empty()?nullptr:g_hoverReferenceFill.data(),GL_DYNAMIC_DRAW);glEnableVertexAttribArray(0);glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,12,nullptr);
        std::vector<float> vertices;static const float corners[6][2]={{0,-1},{1,-1},{1,1},{0,-1},{1,1},{0,1}};for(size_t at=0;at+5<g_hoverReferenceLines.size();at+=6)for(const auto& corner:corners){vertices.insert(vertices.end(),g_hoverReferenceLines.begin()+at,g_hoverReferenceLines.begin()+at+6);vertices.insert(vertices.end(),{corner[0],corner[1]});}lineCount=(GLsizei)vertices.size()/8;glBindVertexArray(lineVao);glBindBuffer(GL_ARRAY_BUFFER,lineVbo);glBufferData(GL_ARRAY_BUFFER,(GLsizeiptr)(vertices.size()*sizeof(float)),vertices.empty()?nullptr:vertices.data(),GL_DYNAMIC_DRAW);glEnableVertexAttribArray(0);glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,32,nullptr);glEnableVertexAttribArray(1);glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,32,(void*)12);glEnableVertexAttribArray(2);glVertexAttribPointer(2,2,GL_FLOAT,GL_FALSE,32,(void*)24);
    }
    glViewport(viewX,winH-viewY-viewH,viewW,viewH);glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LEQUAL);glDepthMask(GL_FALSE);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);auto vp=cameraProjection()*cameraView();float matrix[16];for(int i=0;i<16;++i)matrix[i]=(float)vp.m[i];
    if(fillCount){glUseProgram(pSketch);glUniformMatrix4fv(glGetUniformLocation(pSketch,"vp"),1,GL_FALSE,matrix);glUniform4f(glGetUniformLocation(pSketch,"tint"),.22f,.92f,1.f,.15f);glBindVertexArray(vao);glEnable(GL_POLYGON_OFFSET_FILL);glPolygonOffset(-1,-1);glDrawArrays(GL_TRIANGLES,0,fillCount);glDisable(GL_POLYGON_OFFSET_FILL);}
    if(lineCount){glUseProgram(lineProgram);glUniformMatrix4fv(glGetUniformLocation(lineProgram,"vp"),1,GL_FALSE,matrix);auto identity=Mat4::identity();for(int i=0;i<16;++i)matrix[i]=(float)identity.m[i];glUniformMatrix4fv(glGetUniformLocation(lineProgram,"model"),1,GL_FALSE,matrix);glUniform2f(glGetUniformLocation(lineProgram,"viewport"),(float)viewW,(float)viewH);glUniform1f(glGetUniformLocation(lineProgram,"width"),2.4f);glUniform4f(glGetUniformLocation(lineProgram,"tint"),.22f,.92f,1.f,.94f);glBindVertexArray(lineVao);glDrawArrays(GL_TRIANGLES,0,lineCount);}
    glDepthMask(GL_TRUE);glViewport(0,0,winW,winH);
}
