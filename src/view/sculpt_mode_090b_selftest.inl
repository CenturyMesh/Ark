// 090B Studio sculpt mode, driven through the real window messages: cursor,
// preview, publication of one mesh_edit sculpt per drag, chaining, Undo/Redo,
// Esc, refused strokes and a refused publication, mirror symmetry, the exact
// body sampling confirmation, and the preview cost on a mesh near 262144
// triangles.
static int sculptModeSelfTest090B(HDC dc,const std::string& output){
    using V=arkjson::Value;using namespace sculpt090b;unsigned checks=0;int stage=0;
    auto check=[&](bool ok,const std::string& why){++checks;if(!ok)throw std::runtime_error(why);};
    struct Restore{~Restore(){g_dialogSmoke=0;g_dialogOverrides.clear();g_dialogOverrideQueue.clear();g_dialogShot.clear();if(g_sculpt090B.active)exitSculptMode090B("Sculpt self-test finished");}} restore;
    V receipt=V::makeObj();
    try{
        auto ms=[](std::chrono::steady_clock::time_point since){return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-since).count();};
        auto draw=[&]{target=tTarget;dist=tDist;yaw=tYaw;pitch=tPitch;g_swap=false;drawFrame(dc);glFinish();};
        auto pump=[&]{MSG msg;while(PeekMessage(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessage(&msg);}processSculpt090B();};
        auto settle=[&]{const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(90);
            while(g_sculpt090B.dragging&&!sculptWorker090B().idle(g_sculpt090B.gesture)&&std::chrono::steady_clock::now()<deadline)Sleep(1);
            pump();check(!g_sculpt090B.dragging||sculptWorker090B().idle(g_sculpt090B.gesture),"Sculpt preview did not settle");};
        auto capture=[&](const std::string& suffix){draw();check(glGetError()==GL_NO_ERROR,"Sculpt GL error");Image shot;shot.w=winW;shot.h=winH;shot.px.resize((size_t)winW*winH*3);std::vector<u8> raw(shot.px.size());glPixelStorei(GL_PACK_ALIGNMENT,1);glReadBuffer(GL_BACK);glReadPixels(0,0,winW,winH,GL_RGB,GL_UNSIGNED_BYTE,raw.data());for(int y=0;y<winH;++y)std::copy_n(raw.begin()+(size_t)(winH-1-y)*winW*3,(size_t)winW*3,shot.px.begin()+(size_t)y*winW*3);check(writePNG((output+suffix).c_str(),shot),"Sculpt capture failed");};
        auto click=[&](int action){draw();auto z=std::find_if(g_zones.begin(),g_zones.end(),[&](const Zone& q){return q.id==action;});check(z!=g_zones.end(),"Sculpt control missing "+std::to_string(action));const int x=(int)(z->x+z->w/2),y=(int)(z->y+z->h/2);
            SendMessage(g_window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,y));SendMessage(g_window,WM_LBUTTONUP,0,MAKELPARAM(x,y));};
        auto mouse=[&](UINT message,POINT at,WPARAM keys){SendMessage(g_window,message,keys,MAKELPARAM(at.x,at.y));};
        auto apply=[&](V commands){V args=V::makeObj();args.set("expected_revision",V::makeNum((double)g_session.revision));args.set("commands",commands);runTool("doc_apply",args);check(!g_error,g_status);};
        auto body=[&](u64 id)->const Body*{for(const auto& b:g_doc.evalBodies)if(b.id==id)return &b;return nullptr;};
        auto meshOf=[&](u64 id){const Body* b=body(id);check(b&&b->baked&&b->baked->triCount(),"Feature "+std::to_string(id)+" has no evaluated mesh");return *b->baked;};
        auto part=[&]{const int b=sculptBodyOf090B(g_sculpt090B.feature);check(b>=0,"Sculpt target is not displayed");return g_instancePart[(size_t)b];};
        auto onMesh=[&](POINT at){const auto hit=pickSurface(at.x,at.y);if(!hit.hit||hit.body!=sculptBodyOf090B(g_sculpt090B.feature))return false;for(const auto& z:g_zones)if(at.x>=z.x&&at.x<=z.x+z.w&&at.y>=z.y&&at.y<=z.y+z.h)return false;return true;};
        auto stroke=[&](POINT from,int dx,int dy,int steps,WPARAM keys){POINT at=from;for(int k=1;k<=steps;++k){POINT next{from.x+dx*k,from.y+dy*k};if(!onMesh(next))break;at=next;mouse(WM_MOUSEMOVE,at,MK_LBUTTON|keys);}return at;};
        auto lastFeature=[&]()->const Feature&{check(!g_doc.features.empty(),"No features");return g_doc.features.back();};
        auto strokesOf=[&](const Feature& f)->const V&{const V* rows=f.nativeSpec.find("strokes");check(rows&&rows->t==V::Arr,"Sculpt feature has no strokes");return *rows;};
        auto maxDeviation=[&](const std::vector<float>& a,const std::vector<float>& b){check(a.size()==b.size(),"Preview and result differ in size");double worst=0;for(size_t i=0;i<a.size();++i)worst=std::max(worst,(double)std::abs(a[i]-b[i]));return worst;};

        stage=1; // A closed cube of 972 triangles, wound outward, centred on the origin.
        V fresh=V::makeObj();fresh.set("expected_revision",V::makeNum((double)g_session.revision));runTool("doc_new",fresh);check(!g_error,g_status);
        g_toolsOpen=false;g_assistantDockOpen=false;g_showSketches=false;g_showDatumPlanes=false;g_grid=false;g_pickKind=0;g_explorerFeature=0;g_toolModule=1;layout();
        Mesh cube;{const int n=9;const double half=20;std::map<std::array<long long,3>,u32> shared;
            auto vertex=[&](Vec3 p){const std::array<long long,3> key{std::llround(p.x*1e6),std::llround(p.y*1e6),std::llround(p.z*1e6)};auto found=shared.find(key);if(found!=shared.end())return found->second;const u32 index=(u32)cube.vertCount();cube.addVertex(p);shared.emplace(key,index);return index;};
            const Vec3 axes[3]={{1,0,0},{0,1,0},{0,0,1}};
            for(int a=0;a<3;++a)for(int sign:{1,-1}){Vec3 u=axes[(a+1)%3],v=axes[(a+2)%3];if(sign<0)std::swap(u,v);const Vec3 normal=axes[a]*(double)sign;
                for(int i=0;i<n;++i)for(int j=0;j<n;++j){auto at=[&](int ii,int jj){return vertex(normal*half+u*(-half+2*half*ii/n)+v*(-half+2*half*jj/n));};
                    const u32 p00=at(i,j),p10=at(i+1,j),p11=at(i+1,j+1),p01=at(i,j+1);cube.addTri3(p00,p10,p11);cube.addTri3(p00,p11,p01);}}
            cube.computeNormals();}
        const auto cubeReport=analyzeMesh(cube);check(cubeReport.closedOriented()&&cubeReport.signedVolume>0&&cube.triCount()==972,"Cube fixture is not a closed outward mesh of 972 triangles");
        auto addCube=[&]{V command=V::makeObj();command.set("op",V::makeStr("feature.add"));command.set("type",V::makeStr("mesh_body"));command.set("name",V::makeStr("Sculpt cube"));command.set("mesh",meshToPayload(cube));V batch=V::makeArr();batch.arr.push_back(command);apply(batch);
            const u64 id=lastFeature().id;check(g_bodyIds.size()==1&&g_bodyIds[0]==id,"Cube body is not displayed");return id;};
        const u64 cubeId=addCube();
        selBody=0;tYaw=.62;tPitch=.5;frameScene();draw();
        interactiveAction(kEnter);check(!g_error&&g_sculpt090B.active&&g_sculpt090B.feature==cubeId&&g_toolModule==1,"Sculpt did not start on the selected mesh body: "+g_status);
        check(g_sculptSettings090B.radius>0&&g_sculptSettings090B.strength[kDraw]>0,"Sculpt brush defaults are not scaled to the mesh");

        stage=2; // Subdivide adds detail: one mesh_edit subdivide, midpoint scheme, current fingerprint.
        const std::string cubeTopology=meshTopologyFingerprint(meshOf(cubeId));
        click(kSubdivide);check(!g_error,g_status);
        const Feature& subdivided=lastFeature();const u64 detailId=subdivided.id;
        check(subdivided.type==FeatureType::MeshEdit&&subdivided.inputs==std::vector<u64>{cubeId}&&subdivided.nativeSpec.find("op")->str=="subdivide"&&subdivided.nativeSpec.find("scheme")->str=="midpoint"&&subdivided.nativeSpec.find("source_topology")->str==cubeTopology,"Subdivide recipe is not the midpoint mesh_edit of the current fingerprint");
        check(meshOf(detailId).triCount()==3888&&g_sculpt090B.feature==detailId&&sculptBodyOf090B(detailId)>=0,"Subdivide did not retarget the sculpt to 3888 triangles");
        frameScene();draw();

        stage=3; // The brush cursor follows the mesh under the pointer and hides off it.
        const POINT center{viewX+viewW/2,viewY+viewH/2};check(onMesh(center),"The mesh is not under the viewport centre");
        mouse(WM_MOUSEMOVE,center,0);const auto picked=pickSurface(center.x,center.y);
        check(g_sculpt090B.cursor.hit&&g_sculpt090B.cursor.body==picked.body&&(g_sculpt090B.cursor.local-picked.local).len()<1e-6,"Cursor does not sit where the pointer ray hits the mesh");
        const POINT off{viewX+12,viewY+viewH-14};check(pickSurface(off.x,off.y).body<0,"Off-mesh probe hits geometry");
        mouse(WM_MOUSEMOVE,off,0);check(!g_sculpt090B.cursor.hit,"Cursor stays visible when the ray misses the mesh");
        mouse(WM_MOUSEMOVE,center,0);capture(".sculpt-cursor.png");check(g_sculpt090B.cursor.hit,"Cursor lost after redraw");

        stage=4; // A draw drag: preview on a private display copy, then exactly one sculpt feature.
        click(kBrush0+kDraw);check(g_sculptSettings090B.brush==kDraw,"Draw brush not chosen");
        const size_t displayed=part();const auto before=g_cpuMeshes[displayed].pos;const GLuint exactVao=g_meshes[displayed].vao;
        const u64 revision=g_session.revision;const size_t features=g_doc.features.size();const std::string detailTopology=meshTopologyFingerprint(meshOf(detailId));
        mouse(WM_LBUTTONDOWN,center,MK_LBUTTON);check(g_sculpt090B.dragging&&g_sculpt090B.proposals.size()==1,"Press did not start a stroke with one dab");
        const Vec3 pressed=g_sculpt090B.cursor.local;
        POINT end=stroke(center,7,-2,24,0);settle();
        const size_t accepted=(size_t)std::count_if(g_sculpt090B.proposals.begin(),g_sculpt090B.proposals.end(),[](const SculptProposal090B& p){return p.state==1;});
        {// Consecutive dabs lie about a third of the radius apart.
            const auto& rows=g_sculpt090B.proposals;double longest=0;for(size_t i=1;i<rows.size();++i){const auto& a=rows[i-1].stroke.find("center")->arr;const auto& b=rows[i].stroke.find("center")->arr;longest=std::max(longest,(Vec3{a[0].num,a[1].num,a[2].num}-Vec3{b[0].num,b[1].num,b[2].num}).len());}
            check(rows.size()>=6&&accepted==rows.size()&&longest<=g_sculptSettings090B.radius*.5,"Drag was not sampled into accepted strokes about a third of the radius apart");}
        check(g_cpuMeshes[displayed].pos!=before&&g_meshes[displayed].vao==g_sculptDisplay090B.mine.vao&&g_meshes[displayed].vao!=exactVao,"Preview did not change the private display mesh");
        check(g_session.revision==revision&&g_doc.features.size()==features,"Preview changed the document");
        capture(".sculpt-preview.png");const auto previewed=g_cpuMeshes[displayed].pos;
        mouse(WM_LBUTTONUP,end,0);check(!g_error,g_status);
        check(g_session.revision==revision+1&&g_doc.features.size()==features+1,"Release did not publish exactly one feature");
        const Feature& first=lastFeature();const u64 firstId=first.id;const V& firstStrokes=strokesOf(first);
        check(first.type==FeatureType::MeshEdit&&first.nativeSpec.find("op")->str=="sculpt"&&first.inputs==std::vector<u64>{detailId},"Published feature is not a mesh_edit sculpt of the target");
        check(first.nativeSpec.find("source_topology")->str==detailTopology,"Sculpt fingerprint is not the input's topology fingerprint");
        check(firstStrokes.arr.size()==accepted&&g_sculpt090B.lastPublishedStrokes==accepted,"Published strokes differ from the previewed ones");
        for(const auto& row:firstStrokes.arr)check(row.find("brush")->str=="draw"&&row.find("radius")->num==g_sculptSettings090B.radius&&row.find("strength")->num==g_sculptSettings090B.strength[kDraw],"Published stroke lost its brush, radius or strength");
        {const auto& c=firstStrokes.arr[0].find("center")->arr;check((Vec3{c[0].num,c[1].num,c[2].num}-pressed).len()<1e-9,"First stroke is not centred where the press hit the mesh");}
        const double firstDeviation=maxDeviation(previewed,meshOf(firstId).pos);check(firstDeviation<1e-3,"Published mesh departs from the preview by "+std::to_string(firstDeviation)+" mm");
        check(g_sculpt090B.feature==firstId&&!g_sculptDisplay090B.active,"Sculpt did not retarget to its result or kept the preview display");
        capture(".sculpt-published.png");

        stage=5; // A second drag chains on the result; Ctrl inverts inflate.
        click(kBrush0+kInflate);const POINT second{center.x-70,center.y+30};check(onMesh(second),"Second stroke start is off the mesh");
        const std::string firstTopology=meshTopologyFingerprint(meshOf(firstId));check(firstTopology==detailTopology,"Sculpt changed the topology fingerprint");
        mouse(WM_LBUTTONDOWN,second,MK_LBUTTON|MK_CONTROL);end=stroke(second,-5,3,10,MK_CONTROL);settle();mouse(WM_LBUTTONUP,end,MK_CONTROL);check(!g_error,g_status);
        const Feature& chained=lastFeature();const u64 secondId=chained.id;
        check(g_session.revision==revision+2&&chained.inputs==std::vector<u64>{firstId}&&chained.nativeSpec.find("source_topology")->str==firstTopology,"Second drag does not chain on the first result with the same fingerprint");
        for(const auto& row:strokesOf(chained).arr)check(row.find("brush")->str=="inflate"&&row.find("strength")->num<0,"Ctrl did not invert inflate");

        stage=6; // Undo restores the first result and the sculpt follows it; Redo returns.
        uiAction(18);pump();check(!g_error&&g_doc.features.size()==features+1&&g_sculpt090B.active&&g_sculpt090B.feature==firstId,"Undo did not return the sculpt to the first result");
        check(g_cpuMeshes[part()].pos==meshOf(firstId).pos,"Undo did not restore the displayed mesh");
        uiAction(19);pump();check(!g_error&&g_doc.find(secondId)&&g_sculpt090B.feature==secondId,"Redo did not return the sculpt to the chained result");

        stage=7; // Shift smooths while held; Esc cancels the drag and restores the display.
        const size_t displayed7=part();const auto beforeEsc=g_cpuMeshes[displayed7].pos;const GLuint vaoEsc=g_meshes[displayed7].vao;const u64 revisionEsc=g_session.revision;
        mouse(WM_LBUTTONDOWN,center,MK_LBUTTON|MK_SHIFT);end=stroke(center,5,2,8,MK_SHIFT);settle();
        check(g_sculpt090B.dragging&&std::all_of(g_sculpt090B.proposals.begin(),g_sculpt090B.proposals.end(),[](const SculptProposal090B& p){return p.stroke.find("brush")->str=="smooth";}),"Shift did not sample smooth strokes");
        check(std::any_of(g_sculpt090B.proposals.begin(),g_sculpt090B.proposals.end(),[](const SculptProposal090B& p){return p.state==1;})&&g_cpuMeshes[displayed7].pos!=beforeEsc,"Smooth preview did not move the bumped region");
        SendMessage(g_window,WM_KEYDOWN,VK_ESCAPE,0);
        check(g_sculpt090B.active&&!g_sculpt090B.dragging&&!g_sculptDisplay090B.active&&g_meshes[displayed7].vao==vaoEsc&&g_cpuMeshes[displayed7].pos==beforeEsc,"Esc did not cancel the drag and restore the display");
        mouse(WM_LBUTTONUP,end,0);check(g_session.revision==revisionEsc&&g_doc.features.size()==features+2,"A cancelled drag published");

        stage=8; // Ctrl+crease raises a ridge (signed crease strength); Esc cancels it so later stages keep their mesh.
        click(kBrush0+kCrease);mouse(WM_LBUTTONDOWN,center,MK_LBUTTON|MK_CONTROL);end=stroke(center,4,4,6,MK_CONTROL);settle();
        check(!g_sculpt090B.proposals.empty()&&std::all_of(g_sculpt090B.proposals.begin(),g_sculpt090B.proposals.end(),[](const SculptProposal090B& p){return p.state==1&&p.stroke.find("brush")->str=="crease"&&p.stroke.find("strength")->num<0;}),"Ctrl+crease was not previewed as accepted negative-strength ridge strokes: "+g_sculpt090B.lastRefusal);
        check(g_cpuMeshes[displayed7].pos!=beforeEsc,"The ridge preview did not change the display");
        SendMessage(g_window,WM_KEYDOWN,VK_ESCAPE,0);mouse(WM_LBUTTONUP,end,0);
        check(!g_sculpt090B.dragging&&!g_sculptDisplay090B.active&&g_meshes[displayed7].vao==vaoEsc&&g_cpuMeshes[displayed7].pos==beforeEsc&&g_session.revision==revisionEsc,"Esc did not cancel the ridge drag unpublished");
        stage=81; // A stroke the engine refuses (zero strength) is left out: the preview does not change and nothing is published.
        click(kBrush0+kDraw);const double drawStrength=g_sculptSettings090B.strength[kDraw];
        g_dialogSmoke=3;g_dialogOverrides={drawingNumber(g_sculptSettings090B.radius),"0","smooth","off","0","1"};click(kValues);g_dialogSmoke=0;
        check(g_error&&g_sculptSettings090B.strength[kDraw]==drawStrength,"The Brush values dialog accepted a zero draw strength");g_error=false;
        g_sculptSettings090B.strength[kDraw]=0; // bypass the dialog so the engine's own refusal is exercised
        mouse(WM_LBUTTONDOWN,center,MK_LBUTTON);end=stroke(center,4,4,6,0);settle();
        check(!g_sculpt090B.proposals.empty()&&std::all_of(g_sculpt090B.proposals.begin(),g_sculpt090B.proposals.end(),[](const SculptProposal090B& p){return p.state==-1;})&&g_sculpt090B.lastRefusal.find("strength must be nonzero")!=std::string::npos,"Zero-strength strokes were not refused by the engine: "+g_sculpt090B.lastRefusal);
        check(g_cpuMeshes[displayed7].pos==beforeEsc,"A refused stroke changed the preview");
        mouse(WM_LBUTTONUP,end,0);check(g_error&&g_status.find("refused")!=std::string::npos&&g_session.revision==revisionEsc&&g_doc.features.size()==features+2&&!g_sculptDisplay090B.active&&g_meshes[displayed7].vao==vaoEsc&&g_cpuMeshes[displayed7].pos==beforeEsc,"Refused strokes published or kept the preview");
        const std::string strokeRefusal=g_status;g_sculptSettings090B.strength[kDraw]=drawStrength;g_error=false;

        stage=9; // A preview the evaluation refuses (the inverted shell turns inside out): display restored, nothing published.
        click(kBrush0+kInflate);const auto saved=g_sculptSettings090B;
        g_dialogSmoke=3;g_dialogOverrides={"100","60","constant","off","0","1"};click(kValues);g_dialogSmoke=0;check(!g_error,g_status);
        check(g_sculptSettings090B.radius==100&&g_sculptSettings090B.strength[kInflate]==60&&g_sculptSettings090B.falloff=="constant","Brush values dialog did not apply");
        mouse(WM_LBUTTONDOWN,center,MK_LBUTTON|MK_CONTROL);settle();check(g_cpuMeshes[displayed7].pos!=beforeEsc,"Inverted inflate did not preview");
        capture(".sculpt-refused-preview.png");
        mouse(WM_LBUTTONUP,center,MK_CONTROL);
        check(g_error&&g_status.find("Sculpt refused / nothing published")==0&&!g_sculpt090B.lastPublishError.empty(),"Refused publication is not reported: "+g_status);
        check(g_session.revision==revisionEsc&&g_doc.features.size()==features+2&&!g_sculptDisplay090B.active&&g_meshes[displayed7].vao==vaoEsc&&g_cpuMeshes[displayed7].pos==beforeEsc,"Refused publication left a change or the preview display");
        const std::string publicationRefusal=g_status;capture(".sculpt-refused.png");
        g_sculptSettings090B=saved;g_error=false;

        stage=91; // Another display writer replaces the part during a drag: its buffers survive, nothing is published.
        {using IsName=GLboolean(APIENTRY*)(GLuint);const auto isVao=reinterpret_cast<IsName>(wglGetProcAddress("glIsVertexArray"));check(isVao!=nullptr,"glIsVertexArray unavailable");
            click(kBrush0+kDraw);mouse(WM_LBUTTONDOWN,center,MK_LBUTTON);end=stroke(center,5,-2,4,0);settle();check(g_sculptDisplay090B.active&&g_meshes[displayed7].vao==g_sculptDisplay090B.mine.vao,"Writer fixture has no preview display");
            check(uploadMesh(g_meshes[displayed7],g_cpuMeshes[displayed7]),"Writer fixture upload failed");const GLuint writerVao=g_meshes[displayed7].vao;
            pump();check(!g_sculpt090B.dragging&&!g_sculptDisplay090B.active&&g_meshes[displayed7].vao==writerVao&&isVao(writerVao),"Preview restore touched the display another writer installed");
            mouse(WM_LBUTTONUP,end,0);check(g_session.revision==revisionEsc&&g_doc.features.size()==features+2,"A drag whose display was replaced published");
            rebuildScene();draw();check(glGetError()==GL_NO_ERROR&&g_cpuMeshes[displayed7].pos==beforeEsc,"Scene did not recover after the writer fixture");g_error=false;}

        stage=92; // A failure in the preview worker ends the gesture: preview and publication cannot disagree.
        {const auto beforeFault=g_cpuMeshes[part()].pos;sculpt090b::workerFault=true;mouse(WM_LBUTTONDOWN,center,MK_LBUTTON);end=stroke(center,5,-2,6,0);settle();
            check(!g_sculpt090B.dragging&&g_error&&g_status.find("Sculpt preview failed / nothing published")==0&&!g_sculptDisplay090B.active,"A preview failure did not end the gesture: "+g_status);
            mouse(WM_LBUTTONUP,end,0);check(g_session.revision==revisionEsc&&g_doc.features.size()==features+2&&g_cpuMeshes[part()].pos==beforeFault,"A failed preview published or changed the display");
            sculpt090b::workerFault=false;g_error=false;}

        stage=10; // Mirror symmetry is recorded on the recipe.
        click(kBrush0+kDraw);check(g_sculpt090B.input!=nullptr,"Sculpt input not prepared between drags");const double middle=g_sculpt090B.input->computeBBox().center().x;
        click(kSymmetry);check(g_sculptSettings090B.symmetry==0&&g_sculptSettings090B.origin==middle,"Mirror X about the mesh centre not chosen");
        const POINT sideways{center.x+60,center.y-20};check(onMesh(sideways),"Mirror stroke start is off the mesh");
        mouse(WM_LBUTTONDOWN,sideways,MK_LBUTTON);end=stroke(sideways,3,3,6,0);settle();mouse(WM_LBUTTONUP,end,0);check(!g_error,g_status);
        {const Feature& mirrored=lastFeature();check(mirrored.nativeSpec.find("symmetry")&&mirrored.nativeSpec.find("symmetry")->str=="x"&&mirrored.p.count("symmetry_origin")&&std::abs(formNumber(mirrored.p.at("symmetry_origin"))-middle)<1e-9,"Mirror symmetry is missing from the recipe");}
        for(int i=0;i<3;++i)click(kSymmetry);check(g_sculptSettings090B.symmetry<0,"Mirror did not cycle back off");

        stage=101; // Ctrl and Shift pressed and auto-repeating during a drag change the strokes without ending it;
                   // release then publishes through the interactive background preparation.
        {auto key=[&](UINT message,WPARAM vk,bool repeat){SendMessage(g_window,message,vk,(LPARAM)(1u|(repeat||message==WM_KEYUP?1u<<30:0u)|(message==WM_KEYUP?1u<<31:0u)));};
            auto holding=[&](const char* what){check(g_sculpt090B.dragging&&GetCapture()==g_window,std::string("The drag ended when ")+what);};
            click(kBrush0+kDraw);const u64 keyRevision=g_session.revision;const size_t keyFeatures=g_doc.features.size();
            mouse(WM_LBUTTONDOWN,center,MK_LBUTTON);POINT at=center;auto move=[&](int steps,WPARAM keys){for(int k=0;k<steps;++k){at={at.x+7,at.y-2};mouse(WM_MOUSEMOVE,at,MK_LBUTTON|keys);}};
            move(3,0);
            key(WM_KEYDOWN,VK_CONTROL,false);holding("Ctrl went down");for(int r=0;r<4;++r)key(WM_KEYDOWN,VK_CONTROL,true);holding("Ctrl auto-repeated");
            move(4,MK_CONTROL);key(WM_KEYUP,VK_CONTROL,false);holding("Ctrl was released");
            key(WM_KEYDOWN,VK_SHIFT,false);for(int r=0;r<4;++r)key(WM_KEYDOWN,VK_SHIFT,true);holding("Shift went down and auto-repeated");
            move(4,MK_SHIFT);key(WM_KEYUP,VK_SHIFT,false);move(3,0);settle();holding("the modifiers were used");
            g_authoringUiTestMode=true;g_authoringTestDelayMs=300;int frames=0;bool heldPreview=true;
            g_authoringPumpTest=[&]{if(++frames==1){heldPreview=g_preparingEdit&&g_sculpt090B.publishing&&g_sculptDisplay090B.active&&g_meshes[g_sculptDisplay090B.part].vao==g_sculptDisplay090B.mine.vao&&g_session.revision==keyRevision;
                PostMessage(g_window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(center.x,center.y));PostMessage(g_window,WM_KEYDOWN,VK_CONTROL,1);PostMessage(g_window,WM_LBUTTONUP,0,MAKELPARAM(center.x,center.y));}};
            mouse(WM_LBUTTONUP,at,0);g_authoringPumpTest={};g_authoringTestDelayMs=0;g_authoringUiTestMode=false;
            check(!g_error,g_status);check(frames>=1&&heldPreview,"Release did not publish through the interactive preparation with the preview held");
            check(!g_sculpt090B.dragging&&g_session.revision==keyRevision+1&&g_doc.features.size()==keyFeatures+1,"Interactive publication did not publish exactly one feature, or input during preparation started a drag");
            const V& rows=strokesOf(lastFeature());size_t positive=0,negative=0,smooth=0;
            for(const auto& row:rows.arr){const std::string brush=row.find("brush")->str;const double s=row.find("strength")->num;if(brush=="draw"&&s>0)++positive;else if(brush=="draw"&&s<0)++negative;else if(brush=="smooth")++smooth;}
            check(positive>0&&negative>0&&smooth>0,"Published strokes do not reflect Ctrl and Shift held during the drag");
            receipt.set("modifier_strokes",V::makeStr(std::to_string(positive)+" draw, "+std::to_string(negative)+" inverted draw, "+std::to_string(smooth)+" smooth"));receipt.set("interactive_publication_frames",V::makeNum(frames));}

        stage=102; // Replacing the document during a drag ends the mode and publishes nothing.
        {mouse(WM_LBUTTONDOWN,center,MK_LBUTTON);end=stroke(center,5,-2,4,0);settle();check(g_sculpt090B.dragging&&g_sculptDisplay090B.active,"Replacement fixture has no drag");
            fresh.set("expected_revision",V::makeNum((double)g_session.revision));runTool("doc_new",fresh);check(!g_error,g_status);const u64 newRevision=g_session.revision;
            check(!g_sculpt090B.dragging&&!g_sculptDisplay090B.active,"A replaced document kept the drag");pump();check(!g_sculpt090B.active,"Sculpt survived the document replacement");
            mouse(WM_LBUTTONUP,end,0);check(g_doc.features.empty()&&g_session.revision==newRevision,"Something was published into the replacement document");}

        stage=11; // Preview cost near 262144 triangles: a fresh cube subdivided four times has 248832.
        addCube();selBody=0;frameScene();draw();interactiveAction(kEnter);check(!g_error&&g_sculpt090B.active,"Sculpt did not start on the large fixture: "+g_status);
        for(int i=0;i<4;++i){click(kSubdivide);check(!g_error,g_status);}
        const size_t largeTriangles=meshOf(g_sculpt090B.feature).triCount();check(largeTriangles==972*256,"Large fixture is not 248832 triangles");
        frameScene();draw();check(onMesh(center),"Large mesh not under the viewport centre");
        click(kBrush0+kDraw);g_sculpt090B.stats=SculptStats090B{};
        const auto dragStarted=std::chrono::steady_clock::now();mouse(WM_LBUTTONDOWN,center,MK_LBUTTON);const double pressMs=ms(dragStarted);
        // Each move is followed by a frame, as in the message loop, which takes ready previews.
        std::vector<double> moveMs;POINT at=center;for(int k=1;k<=24;++k){POINT next{center.x+k*7,center.y-k*2};if(!onMesh(next))break;const auto t=std::chrono::steady_clock::now();mouse(WM_MOUSEMOVE,next,MK_LBUTTON);moveMs.push_back(ms(t));at=next;draw();}
        settle();const auto stats=g_sculpt090B.stats;const size_t samples=g_sculpt090B.proposals.size();
        check(samples>=8&&stats.batches>0,"Large drag produced too few strokes");capture(".sculpt-large-preview.png");
        mouse(WM_LBUTTONUP,at,0);check(!g_error,g_status);const double publishMs=g_sculpt090B.stats.publishMs;
        capture(".sculpt-large.png");
        double wholeMs=0;{Mesh whole=meshOf(g_sculpt090B.feature);V rows=V::makeArr();rows.arr.push_back(strokesOf(lastFeature()).arr[0]);std::string error;const auto t=std::chrono::steady_clock::now();check(sculptPreviewStrokes(whole,rows,"",0,error),error);wholeMs=ms(t);}
        double moveMax=0,moveSum=0;for(double value:moveMs){moveMax=std::max(moveMax,value);moveSum+=value;}
        V timing=V::makeObj();timing.set("triangles",V::makeNum((double)largeTriangles));timing.set("strokes",V::makeNum((double)samples));timing.set("worker_batches",V::makeNum((double)stats.batches));
        timing.set("worker_ms_per_batch",V::makeNum(stats.workerMs/std::max<size_t>(1,stats.batches)));timing.set("worker_ms_per_stroke",V::makeNum(stats.workerMs/std::max<size_t>(1,samples)));timing.set("worker_ms_max_batch",V::makeNum(stats.workerMaxMs));
        timing.set("ui_apply_ms_mean",V::makeNum(stats.applyMs/std::max<size_t>(1,stats.results)));timing.set("ui_apply_ms_max",V::makeNum(stats.applyMaxMs));timing.set("ui_mouse_move_ms_mean",V::makeNum(moveSum/std::max<size_t>(1,moveMs.size())));timing.set("ui_mouse_move_ms_max",V::makeNum(moveMax));
        timing.set("ui_press_ms",V::makeNum(pressMs));timing.set("patch_triangles_per_batch",V::makeNum((double)stats.patchTriangles/std::max<size_t>(1,stats.batches)));timing.set("whole_mesh_calls",V::makeNum((double)stats.wholeMeshCalls));
        timing.set("whole_mesh_preview_ms_one_stroke",V::makeNum(wholeMs));timing.set("publish_ms",V::makeNum(publishMs));receipt.set("large_mesh",timing);
        std::fprintf(stderr,"SCULPT_MODE_PREVIEW triangles=%zu strokes=%zu batches=%zu worker_ms_per_batch=%.2f worker_ms_per_stroke=%.2f worker_ms_max=%.2f ui_apply_ms_mean=%.2f ui_apply_ms_max=%.2f move_ms_max=%.2f whole_mesh_one_stroke_ms=%.1f publish_ms=%.0f\n",
            largeTriangles,samples,stats.batches,stats.workerMs/std::max<size_t>(1,stats.batches),stats.workerMs/std::max<size_t>(1,samples),stats.workerMaxMs,stats.applyMs/std::max<size_t>(1,stats.results),stats.applyMaxMs,moveMax,wholeMs,publishMs);

        stage=111; // After Undo the sculpt follows recorded lineage only; an unrelated exact body (possibly
                   // reusing the freed feature id) is never targeted without its sampling confirmation.
        {const u64 sculpted=g_sculpt090B.feature;uiAction(18);pump();check(!g_error&&!g_doc.find(sculpted),"Undo did not remove the large sculpt");
            const u64 subdivision=g_sculpt090B.feature;const Feature* source=g_doc.find(subdivision);check(g_sculpt090B.active&&source&&source->type==FeatureType::MeshEdit&&source->nativeSpec.find("op")->str=="subdivide","Undo did not return the sculpt to its subdivided source");
            const u64 coarser=source->inputs.at(0);V batch=V::makeArr();V remove=V::makeObj();remove.set("op",V::makeStr("feature.remove"));remove.set("id",V::makeNum((double)subdivision));batch.arr.push_back(remove);
            V box=V::makeObj();box.set("op",V::makeStr("feature.add"));box.set("type",V::makeStr("native_solid"));box.set("name",V::makeStr("Unrelated exact block"));V native=V::makeObj();native.set("op",V::makeStr("box"));box.set("native",native);V p=V::makeObj();for(const char* key:{"width","depth","height"})p.set(key,V::makeNum(10));box.set("p",p);batch.arr.push_back(box);
            apply(batch);const u64 unrelated=lastFeature().id;pump();
            check(g_sculpt090B.active&&g_sculpt090B.feature==coarser&&g_sculpt090B.feature!=unrelated&&sculptEligibility090B(g_sculpt090B.feature)==0,"After its target was removed the sculpt did not follow the recorded source, or chose an unrelated body");
            receipt.set("undo_freed_id_reused",V::makeBool(unrelated==sculpted));
            // The same situation with the id forced: a target id that now names the unrelated exact body is not adopted.
            g_sculpt090B.feature=unrelated;pump();check(!g_sculpt090B.active||g_sculpt090B.feature!=unrelated,"A target id naming an unrelated exact body was sculpted without its sampling confirmation");}

        stage=12; // An exact body needs the sampling confirmation.
        SendMessage(g_window,WM_KEYDOWN,VK_ESCAPE,0);check(!g_sculpt090B.active,"Esc between drags did not leave sculpt mode");
        fresh.set("expected_revision",V::makeNum((double)g_session.revision));runTool("doc_new",fresh);check(!g_error,g_status);
        apply([&]{V batch=V::makeArr();V box=V::makeObj();box.set("op",V::makeStr("feature.add"));box.set("type",V::makeStr("native_solid"));box.set("name",V::makeStr("Exact block"));V native=V::makeObj();native.set("op",V::makeStr("box"));box.set("native",native);V p=V::makeObj();for(const char* key:{"width","depth","height"})p.set(key,V::makeNum(30));box.set("p",p);batch.arr.push_back(box);return batch;}());
        const u64 exactId=lastFeature().id;check(sculptEligibility090B(exactId)==1,"Exact block is not recognised as an exact B-rep");selBody=0;frameScene();draw();
        const u64 exactRevision=g_session.revision;g_dialogSmoke=2;interactiveAction(kEnter);g_dialogSmoke=0;
        check(!g_sculpt090B.active&&g_session.revision==exactRevision,"Declining sampling still started sculpt");
        g_dialogSmoke=3;g_dialogOverrides={"1"};interactiveAction(kEnter);g_dialogSmoke=0;
        check(g_sculpt090B.active&&g_sculpt090B.inputExact&&g_sculpt090B.feature==exactId,"Confirmed sampling did not start sculpt on the exact body: "+g_status);
        click(kSubdivide);
        std::string exactOutcome;if(!g_error){const Feature& sampled=lastFeature();check(sampled.inputs==std::vector<u64>{exactId}&&sampled.p.count("sample")&&sampled.p.at("sample")=="1","Sampled subdivide lacks p.sample=1");exactOutcome="published with p.sample=1";}
        else{check(g_session.revision==exactRevision,"Refused sampled subdivide changed the document");exactOutcome="refused: "+g_status;g_error=false;}
        SendMessage(g_window,WM_KEYDOWN,VK_ESCAPE,0);check(!g_sculpt090B.active,"Esc did not leave sculpt on the exact body");

        receipt.set("schema",V::makeStr("ark.sculpt-mode-ui.090b.v1"));receipt.set("checks",V::makeNum(checks));
        receipt.set("first_preview_vs_published_max_mm",V::makeNum(firstDeviation));receipt.set("first_drag_strokes",V::makeNum((double)accepted));
        receipt.set("refused_stroke_status",V::makeStr(strokeRefusal));receipt.set("refused_publication_status",V::makeStr(publicationRefusal));receipt.set("exact_body_subdivide",V::makeStr(exactOutcome));
        std::ofstream(output+".sculpt-mode.json")<<receipt.dump()<<'\n';
        g_status="Sculpt mode UI checks passed / "+std::to_string(checks)+" checks";return 0;
    }catch(const std::exception& error){std::ofstream(output+".sculpt-mode.failure.txt")<<"stage "<<stage<<" / "<<error.what()<<" / "<<g_status;std::fprintf(stderr,"Sculpt mode UI stage %d: %s / %s\n",stage,error.what(),g_status.c_str());return 241;}
}
