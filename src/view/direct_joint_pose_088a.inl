// The pivot and orientation come from the evaluated assembly at pointer-down.
// Only an independently editable rotation scalar may drive this preview.
struct DirectAngleBinding {
    const AssemblyNode* node=nullptr;
    const Parameter* parameter=nullptr;
    int axis=0;
};
static DirectAngleBinding directAngleBinding(u64 driver){
    if(!g_doc.mates.empty())return {};
    for(const auto& item:g_doc.assembly)if(item.pattern.active)return {};
    for(u64 id=driver;id;){
        const auto node=std::find_if(g_doc.assembly.begin(),g_doc.assembly.end(),[&](const AssemblyNode& n){return n.id==id;});
        if(node==g_doc.assembly.end()||node->fixed)return {};
        DirectAngleBinding result;
        const char* keys[]={"rx","ry","rz"};
        for(int axis=0;axis<3;++axis){
            const auto term=node->p.find(keys[axis]);
            if(term==node->p.end())continue;
            const auto p=std::find_if(g_doc.params.begin(),g_doc.params.end(),[&](const Parameter& v){return v.name==term->second;});
            if(p==g_doc.params.end())continue;
            if(result.parameter || !isExclusiveAssemblyRotationParameter(g_doc,p->name))return {};
            result={&*node,&*p,axis};
        }
        if(result.parameter)return result;
        id=node->parent;
    }
    return {};
}

static bool prepareParameterAngle(ComponentMove& move){
    const auto binding=directAngleBinding(move.driver);
    if(!binding.parameter||!move.program.followers.nodes.empty())return false;
    const auto& node=*binding.node;
    const auto& worlds=node.feature ? move.program.authoredWorld : move.program.groupWorld;
    const auto found=worlds.find(node.id);
    if(found==worlds.end())return false;
    auto& joint=move.joint;
    joint.mode="rotate";
    joint.type="parameter";
    joint.position=binding.parameter->value;
    joint.origin=found->second.transformPoint({});
    const auto env=g_doc.buildEnv();
    auto radians=[&](const char* key){
        const auto term=node.p.find(key);
        if(term==node.p.end())return 0.;
        bool ok=false;const double value=evalExpr(term->second,env,&ok);
        if(!ok||!std::isfinite(value))throw std::runtime_error("Cannot resolve the joint orientation");
        return deg2rad(value);
    };
    // Authored local rotations compose as Rz * Ry * Rx. Remove the rotations
    // to the right of the driven axis before mapping it into world space.
    Mat4 basis=found->second;
    if(binding.axis>0)basis=basis*Mat4::rotX(-radians("rx"));
    if(binding.axis>1)basis=basis*Mat4::rotY(-radians("ry"));
    const Vec3 axes[]={{1,0,0},{0,1,0},{0,0,1}};
    joint.axis=basis.transformDir(axes[binding.axis]).normalized();
    if(hudExposed(*binding.parameter)){
        const auto hud=hudSpec(*binding.parameter);
        joint.limited=true;joint.min=hud.min;joint.max=hud.max;
    }
    std::unordered_map<u64,std::vector<const AssemblyNode*>> children;
    for(const auto& item:g_doc.assembly)children[item.parent].push_back(&item);
    std::vector<const AssemblyNode*> subtree{&node};
    for(size_t i=0;i<subtree.size();++i){
        const auto* child=subtree[i];
        if(child->fixed)return false;
        if(child->feature)joint.movingNodes.push_back(child->id);
        const auto next=children.find(child->id);
        if(next!=children.end())subtree.insert(subtree.end(),next->second.begin(),next->second.end());
    }
    std::sort(joint.movingNodes.begin(),joint.movingNodes.end());
    move.parameter=binding.parameter->name;
    return !joint.movingNodes.empty();
}

static bool independentRigidDrag(const ComponentMove& move){
    const auto& joint=move.joint;
    if(joint.constrained||!move.program.followers.nodes.empty()||!move.program.patternNodes.empty())return false;
    if(joint.type!="parameter" && joint.type!="revolute" && joint.type!="prismatic")return false;
    for(const auto& f:g_doc.features)if(f.type==FeatureType::CableRoute&&!f.suppressed)return false;
    auto moving=[&](u64 id){return std::binary_search(joint.movingNodes.begin(),joint.movingNodes.end(),id);};
    for(const auto& relation:move.program.constraints){
        const auto& mate=relation.mate;
        if(isMechanicalMate(mate.type))return false;
        if(moving(mate.a)!=moving(mate.b) && mate.id!=joint.mate)return false;
    }
    return true;
}

static void bindMotionSlots(ComponentMove& move){
    move.rigidOnly=independentRigidDrag(move);
    if(!move.rigidOnly){
        std::map<std::pair<u64,int>,size_t> slots;
        for(size_t i=0;i<move.program.baseline.size();++i){
            const auto& p=move.program.baseline[i];slots.emplace(std::make_pair(p.node,p.copy),i);
        }
        for(size_t i=0;i<g_instanceIds.size();++i)move.previewSlots.push_back(slots.at({g_instanceIds[i],g_instanceCopies[i]}));
        move.hasCables=std::any_of(g_doc.features.begin(),g_doc.features.end(),[](const Feature& f){return !f.suppressed&&f.type==FeatureType::CableRoute;});
        return;
    }
    for(size_t i=0;i<g_instanceIds.size();++i)
        if(std::binary_search(move.joint.movingNodes.begin(),move.joint.movingNodes.end(),g_instanceIds[i]))
            move.movingSlots.push_back(i);
}
