// 092A: walls of bodies whose edges are all rounded.
//
// The OCCT offset of a tangent-continuous solid is one valid closed shell
// without an enclosing solid, and MakeThickSolid cannot build the rim of an
// opening whose neighbours are tangent to it. Without openings MakeThickSolid
// returns the offset body itself, not a hollow one. These helpers keep the
// exact offset, prove it, and build the wall from both boundaries.
// OCCT orders the faces of an offset by memory address, so equal requests gave
// equal geometry with different B-rep digests. Order them by the source face,
// edge or vertex that produced each one.
std::vector<TopoDS_Shape> orderedOffsetFaces092(const TopoDS_Shape& source,const TopoDS_Shape& shell,BRepOffsetAPI_MakeOffsetShape& algorithm){
    const auto faces=shapes(shell,TopAbs_FACE);std::vector<TopoDS_Shape> ordered;std::vector<bool> used(faces.size());
    auto take=[&](const NCollection_List<TopoDS_Shape>& images){for(NCollection_List<TopoDS_Shape>::Iterator it(images);it.More();it.Next())for(size_t i=0;i<faces.size();++i)if(!used[i]&&faces[i].IsSame(it.Value())){used[i]=true;ordered.push_back(faces[i]);}};
    for(const auto kind:{TopAbs_FACE,TopAbs_EDGE,TopAbs_VERTEX}){
        NCollection_IndexedMap<TopoDS_Shape,TopTools_ShapeMapHasher> items;TopExp::MapShapes(source,kind,items);
        for(int i=1;i<=items.Extent();++i){take(algorithm.Generated(items(i)));take(algorithm.Modified(items(i)));}
    }
    for(size_t i=0;i<faces.size();++i)if(!used[i])ordered.push_back(faces[i]);
    return ordered;
}
// Smooth edges record the two surfaces they join, again in address order. Name
// them in face order; the pair and its continuity stay the same.
void orderSmoothEdges092(const TopoDS_Shell& shell){
    std::map<const Geom_Surface*,int> order;for(const auto& face:shapes(shell,TopAbs_FACE)){TopLoc_Location location;order.emplace(BRep_Tool::Surface(TopoDS::Face(face),location).get(),(int)order.size());}
    const auto index=[&](const Handle(Geom_Surface)& surface){const auto found=order.find(surface.get());return found==order.end()?(int)order.size():found->second;};
    NCollection_IndexedMap<TopoDS_Shape,TopTools_ShapeMapHasher> edges;TopExp::MapShapes(shell,TopAbs_EDGE,edges);
    for(int i=1;i<=edges.Extent();++i){
        auto& records=Handle(BRep_TEdge)::DownCast(edges(i).TShape())->ChangeCurves();
        for(NCollection_List<Handle(BRep_CurveRepresentation)>::Iterator it(records);it.More();it.Next()){
            const Handle(BRep_CurveRepresentation) record=it.Value();if(!record->IsKind(STANDARD_TYPE(BRep_CurveOn2Surfaces))||index(record->Surface())<=index(record->Surface2()))continue;
            it.ChangeValue()=new BRep_CurveOn2Surfaces(record->Surface2(),record->Surface(),record->Location2(),record->Location(),record->Continuity());
        }
    }
}
// Encloses a closed offset shell. The faces keep the orientation OCCT gave them:
// a negative volume means the offset passed through itself and is refused.
TopoDS_Shape enclosedOffset092(const TopoDS_Shape& source,BRepOffsetAPI_MakeOffsetShape& algorithm){
    const TopoDS_Shape& shape=algorithm.Shape();
    if(!shapes(shape,TopAbs_SOLID).empty())return shape;
    const auto shells=shapes(shape,TopAbs_SHELL);
    if(shells.size()!=1||!BRep_Tool::IsClosed(shells.front()))return shape;
    BRep_Builder builder;TopoDS_Shell shell;builder.MakeShell(shell);
    for(const auto& face:orderedOffsetFaces092(source,shells.front(),algorithm))builder.Add(shell,face);
    shell.Closed(true);orderSmoothEdges092(shell);TopoDS_Solid solid;builder.MakeSolid(solid);builder.Add(solid,shell);
    return solid;
}
// Every point of a true offset boundary lies at exactly |distance| from the
// source boundary. Where a rounded edge is smaller than the wall, the offset
// folds back and comes closer; BRepCheck does not see that.
double offsetClearance092(const TopoDS_Shape& source,const TopoDS_Shape& offset){
    const auto from=shapes(source,TopAbs_SHELL),to=shapes(offset,TopAbs_SHELL);
    if(from.empty()||to.empty())throw std::runtime_error("Offset has no boundary to measure");
    BRepExtrema_DistShapeShape distance;distance.SetMultiThread(true);
    BRep_Builder builder;TopoDS_Compound a,b;builder.MakeCompound(a);builder.MakeCompound(b);
    for(const auto& shell:from)builder.Add(a,shell);for(const auto& shell:to)builder.Add(b,shell);
    distance.LoadS1(a);distance.LoadS2(b);
    if(!distance.Perform()||!distance.IsDone())throw std::runtime_error("Offset distance check failed");
    return distance.Value();
}
// The two boundaries are only known to their own B-rep tolerances: blends on
// free-form edges are approximated by OCCT. Never more than a micrometre.
double boundaryTolerance092(const TopoDS_Shape& a,const TopoDS_Shape& b){
    double value=0;
    for(const auto* body:{&a,&b}){
        for(const auto& face:shapes(*body,TopAbs_FACE))value=std::max(value,BRep_Tool::Tolerance(TopoDS::Face(face)));
        for(const auto& edge:shapes(*body,TopAbs_EDGE))value=std::max(value,BRep_Tool::Tolerance(TopoDS::Edge(edge)));
    }
    return std::min(1e-3,std::max(1e-5,2*value));
}
double requireTrueOffset092(const TopoDS_Shape& source,double before,const TopoDS_Shape& offset,double after,double distance,const char* action){
    if(!(after>volumeTolerance090b(before)))throw std::runtime_error(std::string(action)+" collapsed: a distance of "+std::to_string(std::abs(distance))+" mm passes through the opposite side of the body");
    if(distance<0?after>=before:after<=before)throw std::runtime_error(std::string(action)+" moved to the wrong side of the source");
    const double measured=offsetClearance092(source,offset),required=std::abs(distance);
    if(measured<required-std::max(boundaryTolerance092(source,offset),required*1e-6))
        throw std::runtime_error(std::string(action)+" folds over itself: the result comes within "+std::to_string(measured)+" mm of the source instead of "+std::to_string(required)+" mm. Use a smaller distance, or round the edges by more than the distance");
    return measured;
}
// Exact volumes of free-form bodies are costly: each one is integrated once.
struct Offset092 {BRepOffsetAPI_MakeOffsetShape algorithm;TopoDS_Shape solid;double sourceVolume=0,volume=0,measured=0;};
void offsetBody092(Offset092& out,const TopoDS_Shape& input,double distance,GeomAbs_JoinType join,const char* action,bool wall=false){
    out.algorithm.PerformByJoin(input,distance,1e-6,BRepOffset_Skin,false,false,join,true);
    if(!out.algorithm.IsDone()||out.algorithm.Shape().IsNull())throw std::runtime_error(std::string(action)+" failed");
    const bool open=shapes(out.algorithm.Shape(),TopAbs_SOLID).empty();
    out.solid=enclosedOffset092(input,out.algorithm);
    if(shapes(out.solid,TopAbs_SOLID).size()!=1)throw std::runtime_error(std::string(action)+" of "+std::to_string(std::abs(distance))+" mm does not close into one body: an edge radius is smaller than the distance, or the body is too thin for it. Use a smaller distance or larger edge radii");
    if(!BRepCheck_Analyzer(out.solid).IsValid())throw std::runtime_error(std::string(action)+" result failed B-rep validation");
    if(!open&&!wall)return;
    // A sharp body whose thickness is exactly twice the wall leaves inner faces lying on each other.
    if(!open&&!BRepAlgoAPI_Check(out.solid,false,true).IsValid())throw std::runtime_error(std::string(action)+" touches itself; the body has no room for this distance");
    out.sourceVolume=properties(input);out.volume=properties(out.solid);out.measured=requireTrueOffset092(input,out.sourceVolume,out.solid,out.volume,distance,action);
}
gp_Dir planarNormal092(const TopoDS_Face& face){
    BRepAdaptor_Surface surface(face);
    if(surface.GetType()!=GeomAbs_Plane)throw std::runtime_error("Shell opening is curved and joins its neighbours tangentially; open a planar face, or cut the opening after a closed shell");
    gp_Dir normal=surface.Plane().Axis().Direction();if(!surface.Plane().Direct())normal.Reverse();if(face.Orientation()==TopAbs_REVERSED)normal.Reverse();return normal;
}
// Two proved boundaries, one inside the other at the wall thickness, are the
// hollow solid: the inner one is reversed. No Boolean has to find that out.
TopoDS_Solid hollowSolid092(const TopoDS_Shape& outside,const TopoDS_Shape& inside){
    BRep_Builder builder;TopoDS_Solid wall;builder.MakeSolid(wall);
    for(const auto& shell:shapes(outside,TopAbs_SHELL))builder.Add(wall,shell);
    for(const auto& shell:shapes(inside,TopAbs_SHELL))builder.Add(wall,shell.Reversed());
    return wall;
}
// Gives references the orientation their faces and edges have in the result.
std::vector<Ref> rebound092(std::vector<Ref> refs,const TopoDS_Shape& result){
    const auto faces=shapes(result,TopAbs_FACE),edges=shapes(result,TopAbs_EDGE);
    for(auto& ref:refs){if(!selectable(ref.status))continue;const auto& items=ref.kind=="edge"?edges:faces;
        const auto same=std::find_if(items.begin(),items.end(),[&](const auto& item){return item.IsSame(ref.shape);});
        if(same!=items.end())ref.shape=*same;else{ref.shape.Nullify();ref.status="deleted";}}
    return refs;
}
// MakeThickSolid cannot build the rim of an opening that is tangent to all its
// neighbours; on free-form bodies finding that out takes seconds. An edge that
// cannot be judged counts as sharp and leaves the decision to OCCT.
bool tangentOpening092(const TopoDS_Shape& input,const TopoDS_Shape& opening){
    try{
        TopTools_IndexedDataMapOfShapeListOfShape neighbours;TopExp::MapShapesAndAncestors(input,TopAbs_EDGE,TopAbs_FACE,neighbours);
        for(const auto& item:shapes(opening,TopAbs_EDGE)){
            const auto edge=TopoDS::Edge(item);if(BRep_Tool::Degenerated(edge))continue;
            const auto* faces=neighbours.Seek(edge);if(!faces||faces->Extent()!=2)return false;
            BRepAdaptor_Curve curve(edge);const gp_Pnt middle=curve.Value((curve.FirstParameter()+curve.LastParameter())*.5);
            if(outwardNormal(TopoDS::Face(faces->First()),middle).Angle(outwardNormal(TopoDS::Face(faces->Last()),middle))>1e-3)return false;
        }
        return true;
    }catch(const std::exception&){return false;}
}
struct Opening092 {TopoDS_Face authored,base;gp_Dir normal;};
bool sharesEdge092(const TopoDS_Shape& a,const TopoDS_Shape& b,std::vector<TopoDS_Edge>* shared=nullptr){
    bool any=false;for(const auto& edge:shapes(a,TopAbs_EDGE))for(const auto& other:shapes(b,TopAbs_EDGE))if(edge.IsSame(other)){any=true;if(shared)shared->push_back(TopoDS::Edge(edge));}return any;
}
// Two openings that meet at a corner leave a bar between their prisms. Its
// section spans both normals from the shared edge: a kite in an inward wall,
// a circular sector where an outward wall rounds the corner.
void appendCorner092(const Opening092& a,const Opening092& b,double thickness,NCollection_List<TopoDS_Shape>& tools,double& removed){
    const double angle=a.normal.Angle(b.normal);if(angle<=1e-3||!sharesEdge092(a.authored,b.authored))return;
    const std::string refusal="Two openings meet at a corner that this wall cannot open together; open one of them and cut the other afterwards";
    std::vector<TopoDS_Edge> shared;if(angle>3.1||!sharesEdge092(a.base,b.base,&shared))throw std::runtime_error(refusal);
    const double size=std::abs(thickness);const gp_Vec along=gp_Vec(a.normal)*size,across=gp_Vec(b.normal)*size,corner=(gp_Vec(a.normal)+gp_Vec(b.normal))*(size/(1+a.normal.Dot(b.normal)));
    for(const auto& edge:shared){
        BRepAdaptor_Curve curve(edge);if(curve.GetType()!=GeomAbs_Line)throw std::runtime_error(refusal);
        const gp_Pnt start=curve.Value(curve.FirstParameter()),end=curve.Value(curve.LastParameter());
        GProp_GProps area;BRepGProp::SurfaceProperties(a.base,area);if(gp_Vec(start,area.CentreOfMass()).Dot(gp_Vec(b.normal))>=0)throw std::runtime_error(refusal);
        BRepBuilderAPI_MakePolygon outline(start,start.Translated(along),start.Translated(corner),start.Translated(across),true);
        BRepBuilderAPI_MakeFace section(outline.Wire(),true);if(!section.IsDone())throw std::runtime_error(refusal);
        BRepPrimAPI_MakePrism bar(section.Face(),gp_Vec(start,end));if(!bar.IsDone())throw std::runtime_error(refusal);
        TopoDS_Shape tool=bar.Shape();if(properties(tool)<0)tool.Reverse();
        tools.Append(tool);removed+=start.Distance(end)*size*size*(thickness<0?std::tan(angle/2):angle/2);
    }
}
// Cuts flat openings straight through a finished wall. For an inward wall the
// cut starts at the offset image of the opened face, otherwise at that face.
TopoDS_Shape cutOpenings092(const TopoDS_Shape& wall,double wallVolume,const NCollection_List<TopoDS_Shape>& opening,double thickness,BRepOffsetAPI_MakeOffsetShape& history,std::vector<Ref>& refs){
    NCollection_List<TopoDS_Shape> arguments,tools;arguments.Append(wall);double removed=0;std::vector<Opening092> openings;
    for(const auto& item:opening){
        const auto authored=TopoDS::Face(item);const gp_Dir normal=planarNormal092(authored);TopoDS_Face base=authored;
        if(thickness<0){
            std::vector<TopoDS_Shape> images;
            auto collect=[&](const NCollection_List<TopoDS_Shape>& list){for(const auto& image:list)
                if(image.ShapeType()==TopAbs_FACE&&!image.IsSame(authored)&&indexOf(wall,image,TopAbs_FACE)>=0&&std::none_of(images.begin(),images.end(),[&](const auto& known){return known.IsSame(image);}))images.push_back(image);};
            collect(history.Generated(authored));collect(history.Modified(authored));
            if(images.size()!=1)throw std::runtime_error("Shell opening vanishes behind a wall of "+std::to_string(std::abs(thickness))+" mm; use a thinner wall or a smaller edge radius beside the opening");
            base=TopoDS::Face(images.front());
        }
        BRepPrimAPI_MakePrism through(base,gp_Vec(normal)*std::abs(thickness));if(!through.IsDone())throw std::runtime_error("Shell opening construction failed");
        tools.Append(through.Shape());removed+=std::abs(properties(base,'a'))*std::abs(thickness);
        for(const auto& earlier:openings)appendCorner092(earlier,{authored,base,normal},thickness,tools,removed);
        openings.push_back({authored,base,normal});
    }
    BRepAlgoAPI_Cut algorithm;algorithm.SetArguments(arguments);algorithm.SetTools(tools);algorithm.SetRunParallel(nativeThreadBudget()>1);algorithm.Build();
    if(!algorithm.IsDone()||algorithm.HasErrors())throw std::runtime_error("Shell opening cut failed");
    const TopoDS_Shape result=algorithm.Shape();requireOneSolid(result,"Shell result");
    requireVolume090b(properties(result),wallVolume-removed,"Shell opening volume check");
    refs=propagated(refs,result,algorithm);return result;
}
bool soundShell092(const TopoDS_Shape& shape,const TopoDS_Shape& input,double thickness){
    if(shape.IsNull()||shapes(shape,TopAbs_SOLID).size()!=1||!BRepCheck_Analyzer(shape).IsValid())return false;
    const double before=properties(input),after=properties(shape);
    return after>0&&std::abs(after-before)>volumeTolerance090b(before)&&(thickness>0||after<before);
}
// thickness<0 grows the wall inwards and keeps the source as its outside;
// thickness>0 grows it outwards and keeps the source as its inside. As in the
// direct construction, a face name follows the new side of the wall and an
// edge name stays on the source.
TopoDS_Shape shellBody092(const TopoDS_Shape& input,const NCollection_List<TopoDS_Shape>& opening,double thickness,std::vector<Ref>& refs,V& receipt){
    NCollection_List<TopoDS_Shape> tangent,sharp;for(const auto& face:opening)(tangentOpening092(input,face)?tangent:sharp).Append(face);
    std::string direct;auto described=[&](const char* construction){receipt=V::makeObj();receipt.set("construction",V::makeStr(construction));receipt.set("thickness_mm",V::makeNum(thickness));receipt.set("openings",V::makeNum(opening.Extent()));};
    if(!sharp.IsEmpty()){
        BRepOffsetAPI_MakeThickSolid algorithm;TopoDS_Shape wall;
        try{
            algorithm.MakeThickSolidByJoin(input,sharp,thickness,1e-4,BRepOffset_Skin,false,false,GeomAbs_Arc,false);
            algorithm.Build();
            if(algorithm.IsDone()&&soundShell092(algorithm.Shape(),input,thickness))wall=algorithm.Shape();else direct="the direct construction gave no valid wall";
        }catch(const Standard_Failure& error){direct=std::string("the direct construction failed: ")+(error.what()?error.what():"OCCT failure");}
        if(!wall.IsNull()){
            refs=propagated(refs,wall,algorithm);if(tangent.IsEmpty())return wall;
            try{const auto result=cutOpenings092(wall,properties(wall),tangent,thickness,algorithm,refs);described("direct_cut");return result;}
            catch(const std::exception& error){throw std::runtime_error(std::string("Native shell failed: ")+error.what());}
        }
    }
    try{
        Offset092 offset;offsetBody092(offset,input,thickness,GeomAbs_Arc,"Shell wall offset",true);
        const bool inward=thickness<0;const TopoDS_Shape wall=hollowSolid092(inward?input:offset.solid,inward?offset.solid:input);
        const double wallVolume=std::abs(offset.sourceVolume-offset.volume);
        requireVolume090b(properties(wall),wallVolume,"Shell wall volume check");
        refs=rebound092(propagated(refs,wall,offset.algorithm),wall);
        const TopoDS_Shape result=opening.IsEmpty()?wall:cutOpenings092(wall,wallVolume,opening,thickness,offset.algorithm,refs);
        described(opening.IsEmpty()?"offset_wall":"offset_cut");receipt.set("least_wall_mm",V::makeNum(offset.measured));return result;
    }catch(const std::exception& error){throw std::runtime_error(std::string("Native shell failed: ")+error.what()+(direct.empty()?std::string():" ("+direct+")"));}
}

// After a rejected constant fillet or symmetric chamfer, a bounded search for
// a size that does build with the same edges. Reported only, never applied.
std::string edgeFinishAdvice092(const TopoDS_Shape& input,const V& request,const std::vector<Ref>& refs,double attemptMs,const std::string& failure){
    // A wrong edge name is not a size problem either.
    if(failure.find("Unknown semantic")!=std::string::npos||failure.find("nbound")!=std::string::npos)return {};
    const std::string op=word(request,"op"),key=op=="fillet"?"radius":"distance";
    if(!failureAdviceEnabled092||attemptMs>400||request.find("radius_law")||request.find("distance2")||request.find("angle")||request.find("reference_face"))return {};
    // A malformed edge list is not a size problem.
    if(const auto* edges=request.find("edges");edges&&(edges->t!=V::Arr||edges->arr.empty()))return {};
    const V* authored=request.find(key.c_str());if(!authored||authored->t!=V::Num||!(authored->num>0))return {};
    const auto start=std::chrono::steady_clock::now();auto spent=[&]{return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();};
    auto rounded=[](double value){const double unit=std::pow(10.,std::floor(std::log10(value))-1);return std::floor(value/unit+1e-9)*unit;};
    auto builds=[&](double size){
        try{V probe=request;probe.set(key,V::makeNum(size));auto scratch=refs;V receipt;return !finishEdges031b(input,probe,scratch,receipt).IsNull();}
        catch(const std::exception&){return false;}
    };
    double good=0,bad=authored->num;int probes=0;
    while(probes<8&&spent()<900){const double size=rounded(good>0?(good+bad)/2:bad/2);if(size<=good||size>=bad)break;++probes;if(builds(size))good=size;else bad=size;if(good==0&&bad<authored->num/64)break;}
    std::ostringstream out;
    if(good>0)out<<"; "<<key<<" "<<good<<" mm builds on these edges (largest found in "<<probes<<" trials, not applied)";
    else if(probes)out<<"; no smaller "<<key<<" down to "<<bad<<" mm built in "<<probes<<" trials: finish the edges in separate features, or merge coplanar faces first with unify_faces";
    return out.str();
}
