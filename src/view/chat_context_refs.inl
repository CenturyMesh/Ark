// #72: several objects added to the next chat message as removable chips and
// sent as structured references (assistantChatReferencesBlock). Identity only:
// the agent reads geometry with its own tools at the current revision.
struct ChatContextRef {AssistantChatReference ref;u64 epoch=0;std::string invalid;};
static std::vector<ChatContextRef> g_chatContextRefs;
static size_t g_chatContextRefsRemoved=0;
static constexpr int kChatRefRemoveBase=44410,kChatRefAddSelection=44401,kChatRefClear=44402;
// From the dock width directly: chatDockGeometry itself asks for these rows.
static int chatReferenceColumns(){return assistantDockWidth()-24>=520?3:2;}
static int chatReferenceRows(){const int columns=chatReferenceColumns();return std::min(2,(int)((g_chatContextRefs.size()+columns-1)/columns));}
static int chatReferenceRowsHeight(){return g_chatContextRefs.empty()?0:chatReferenceRows()*28;}
static std::string chatReferenceKindName(const std::string& kind){return kind=="body"?"Body":kind=="face"?"Face":kind=="edge"?"Edge":kind=="curve"?"Curve":kind=="mesh_face"?"Mesh face":kind=="mesh_edge"?"Mesh edge":kind;}
static bool sameChatReference(const AssistantChatReference& a,const AssistantChatReference& b){return a.kind==b.kind&&a.feature==b.feature&&a.node==b.node&&a.copy==b.copy&&a.name==b.name&&a.owner==b.owner&&a.meshTriangles==b.meshTriangles&&a.meshVertices==b.meshVertices;}
static int chatReferenceBody(u64 feature,u64 node,int copy){for(size_t i=0;i<g_bodyIds.size();++i)if(g_bodyIds[i]==feature&&g_instanceIds[i]==node&&g_instanceCopies[i]==copy)return (int)i;return -1;}
// The current viewport selection as references: picked faces, edges, curves,
// mesh patches or several bodies, else the one selected body.
static std::vector<AssistantChatReference> currentSelectionReferences(){
    std::vector<AssistantChatReference> out;
    auto bodyLabel=[](const Feature* feature,u64 node,int copy){const int body=chatReferenceBody(feature?feature->id:0,node,copy);std::string name=node&&body>=0&&(size_t)body<g_instanceNames.size()?g_instanceNames[(size_t)body]:feature?feature->name:std::string("object");return node?name+" #"+std::to_string(node)+"."+std::to_string(copy):name;};
    for(const auto& picked:g_picked){
        if(picked.kind!="body"&&picked.kind!="face"&&picked.kind!="edge"&&picked.kind!="curve"&&picked.kind!="mesh_face"&&picked.kind!="mesh_edge")continue;
        AssistantChatReference ref;ref.kind=picked.kind;ref.feature=picked.feature;ref.node=picked.instance;ref.copy=picked.copy;ref.name=picked.name;ref.owner=picked.owner;ref.meshTriangles=picked.meshTriangles;ref.meshVertices=picked.meshVertices;ref.topology=picked.topology;ref.revision=g_session.revision;
        const Feature* feature=picked.feature?g_doc.find(picked.feature):nullptr;
        if(picked.kind=="body"){ref.name=feature?feature->name:std::string();ref.label=bodyLabel(feature,picked.instance,picked.copy);}
        else if(picked.kind=="curve")ref.label=picked.owner+" / "+picked.name;
        else{const std::string owner=feature?bodyLabel(feature,picked.instance,picked.copy):std::string("#")+std::to_string(picked.feature);const std::string part=picked.kind.rfind("mesh_",0)==0?(picked.kind=="mesh_face"?std::to_string(picked.meshTriangles.size())+" triangles":"vertices "+picked.name):picked.name.rfind("@ark.",0)==0?picked.name.substr(5):picked.name;ref.label=part+" / "+owner;}
        out.push_back(std::move(ref));
    }
    // A body set plus the body last clicked (a right-click outside the set).
    const bool bodiesOnly=std::all_of(out.begin(),out.end(),[](const AssistantChatReference& ref){return ref.kind=="body";});
    const bool clickedInSet=selBody>=0&&(size_t)selBody<g_bodyIds.size()&&std::any_of(out.begin(),out.end(),[](const AssistantChatReference& ref){return ref.feature==g_bodyIds[(size_t)selBody]&&ref.node==g_instanceIds[(size_t)selBody]&&ref.copy==g_instanceCopies[(size_t)selBody];});
    if(bodiesOnly&&!clickedInSet&&selBody>=0&&(size_t)selBody<g_bodyIds.size()){
        const Feature* feature=g_doc.find(g_bodyIds[(size_t)selBody]);
        if(feature){AssistantChatReference ref;ref.kind="body";ref.feature=feature->id;ref.node=g_instanceIds[(size_t)selBody];ref.copy=g_instanceCopies[(size_t)selBody];ref.name=feature->name;ref.label=bodyLabel(feature,ref.node,ref.copy);ref.revision=g_session.revision;out.push_back(std::move(ref));}
    }
    return out;
}
static bool chatSelectionAvailable(){return (selBody>=0&&(size_t)selBody<g_bodyIds.size())||std::any_of(g_picked.begin(),g_picked.end(),[](const SelectionItem& p){return p.kind=="body"||p.kind=="face"||p.kind=="edge"||p.kind=="curve"||p.kind=="mesh_face"||p.kind=="mesh_edge";});}
static void addSelectionToChat(){
    auto selection=currentSelectionReferences();
    if(selection.empty())throw std::runtime_error("Select bodies, faces, edges or curves first (Ctrl or Shift adds to the selection), then add them to the chat.");
    size_t added=0,duplicates=0;
    for(auto& ref:selection){
        if(std::any_of(g_chatContextRefs.begin(),g_chatContextRefs.end(),[&](const ChatContextRef& item){return item.epoch==g_objectDocumentEpoch&&sameChatReference(item.ref,ref);})){++duplicates;continue;}
        if(g_chatContextRefs.size()>=assistantChatReferenceLimit)throw std::runtime_error("A message takes at most "+std::to_string(assistantChatReferenceLimit)+" objects; "+std::to_string(added)+" added. Remove some before adding more.");
        g_chatContextRefs.push_back({std::move(ref),g_objectDocumentEpoch,{}});++added;
    }
    showAssistantDock();g_toolsOpen=false;g_error=false;layout();
    g_status=added?std::to_string(g_chatContextRefs.size())+(g_chatContextRefs.size()==1?" object":" objects")+" in the next message. Ask about them, then Send.":duplicates?"Those objects are already in the next message.":"Nothing new to add.";
    if(g_chatInput)SetFocus(g_chatInput);
}
static void removeChatReference(size_t index){if(index<g_chatContextRefs.size()){g_chatContextRefs.erase(g_chatContextRefs.begin()+(std::ptrdiff_t)index);++g_chatContextRefsRemoved;g_error=false;g_status=g_chatContextRefs.empty()?"Objects removed from the next message.":"Object removed from the next message.";layout();}}
static void clearChatReferences(){g_chatContextRefs.clear();layout();}
// Validates every chip against the current drawing and appends the block.
// A stale chip stays visible and marked; nothing is sent until it is removed.
static bool attachChatContextReferences(std::string& prompt){
    if(g_chatContextRefs.empty())return true;
    size_t stale=0;
    for(auto& item:g_chatContextRefs){
        item.invalid.clear();const auto& ref=item.ref;
        if(item.epoch!=g_objectDocumentEpoch)item.invalid="from a previous drawing";
        else if(ref.kind=="curve"){if(std::none_of(g_doc.sketches.begin(),g_doc.sketches.end(),[&](const NamedSketch& sketch){return sketch.name==ref.owner;}))item.invalid="its sketch was removed";}
        else if(!g_doc.find(ref.feature))item.invalid="it was deleted";
        else if(ref.node&&std::none_of(g_doc.assembly.begin(),g_doc.assembly.end(),[&](const AssemblyNode& node){return node.id==ref.node;}))item.invalid="its occurrence was removed";
        if(!item.invalid.empty())++stale;
    }
    if(stale){g_error=true;g_status=std::to_string(stale)+(stale==1?" object in this message is":" objects in this message are")+" no longer in the drawing (marked red). Remove them or select again; nothing was sent.";layout();return false;}
    std::vector<AssistantChatReference> refs;refs.reserve(g_chatContextRefs.size());for(const auto& item:g_chatContextRefs)refs.push_back(item.ref);
    prompt+=assistantChatReferencesBlock(refs,g_session.revision);return true;
}
// The conversation row names the objects; the provider gets the block.
static std::string chatReferencesVisiblePrompt(const std::string& prompt){
    if(g_chatContextRefs.empty())return prompt;std::string label="[Objects: ";
    for(size_t i=0;i<g_chatContextRefs.size();++i){if(i)label+=", ";if(i==6){label+="+"+std::to_string(g_chatContextRefs.size()-6)+" more";break;}label+=chatReferenceKindName(g_chatContextRefs[i].ref.kind)+" "+g_chatContextRefs[i].ref.label;}
    return label+"]"+(prompt.empty()?"":"\n"+prompt);
}
static bool handleChatReferenceAction(int action){
    if(action==kChatRefAddSelection){addSelectionToChat();return true;}
    if(action==kChatRefClear){clearChatReferences();g_status="Objects removed from the next message.";return true;}
    if(action>=kChatRefRemoveBase&&action<kChatRefRemoveBase+(int)assistantChatReferenceLimit){removeChatReference((size_t)(action-kChatRefRemoveBase));return true;}
    return false;
}
// Chips above the composer: fixed columns, at most two rows; the last cell of
// a full second row summarizes the rest and clears them all.
template<class Tone,class Ink,class Hovered>static void drawChatReferenceChips(Tone&& tone,Ink&& ink,Hovered&& hovered,std::string& hint){
    const auto dock=chatDockGeometry();if(g_chatContextRefs.empty()||!dock.open||dock.rail)return;
    namespace th=ui_theme;const int columns=chatReferenceColumns(),rows=chatReferenceRows();const float gap=6,x0=(float)(dock.x+dock.pad),top=(float)dock.refsTop,width=((float)dock.inner-gap*(columns-1))/columns;
    const size_t cells=(size_t)columns*rows;const bool overflow=g_chatContextRefs.size()>cells;
    for(size_t cell=0;cell<cells&&cell<g_chatContextRefs.size();++cell){
        const float x=x0+(width+gap)*(cell%columns),y=top+28.f*(cell/columns);
        if(overflow&&cell==cells-1){const size_t rest=g_chatContextRefs.size()-cell;const bool hot=hovered(x,y,width,24);tone(x,y,width,24,th::controlRadius,hot?th::over(th::raised,th::hover):th::raised,1,th::border);
            const auto text=fitText("+"+std::to_string(rest)+" more / Clear all",.56f,width-12);ink(text,x+(width-textWidth(text,.56f))*.5f,y+4,.56f,th::text2);g_zones.push_back({x,y,width,24,kChatRefClear});if(hot)hint="Remove every object from the next message";break;}
        const auto& item=g_chatContextRefs[cell];const bool bad=!item.invalid.empty();
        tone(x,y,width,24,th::controlRadius,bad?th::mix(th::raised,th::danger,.30f):th::mix(th::raised,th::accent,.14f),1,bad?.9f:.45f,bad?th::danger:th::accent);
        const std::string kind=chatReferenceKindName(item.ref.kind);const float kindW=textWidth(kind,.50f);
        ink(kind,x+8,y+(24-fa.lineH*.50f)*.5f,.50f,bad?th::danger:th::accent);
        ink(fitText(item.ref.label,.56f,std::max(1.f,width-kindW-42)),x+14+kindW,y+(24-fa.lineH*.56f)*.5f,.56f,th::text);
        const float cx=x+width-22;const bool hot=hovered(cx,y,22,24);if(hot)tone(cx+2,y+3,18,18,9,th::text,th::hover);
        ink("x",cx+(22-textWidth("x",.58f))*.5f,y+(24-fa.lineH*.58f)*.5f,.58f,hot?th::text:th::muted);g_zones.push_back({cx,y,22,24,kChatRefRemoveBase+(int)cell});
        if(hovered(x,y,width,24))hint=bad?kind+" "+item.ref.label+" / "+item.invalid+" / remove it or select again":kind+" "+item.ref.label+" / added at revision "+std::to_string(item.ref.revision)+" / x removes it from the next message";
    }
}
