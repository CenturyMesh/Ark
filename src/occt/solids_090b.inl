// 090B (B.02): exact solid operations added in iteration 090B. Included in
// solid_modeling.cpp after the 031B/044B helpers. Every input is an exact
// B-rep and every result is validated and measured. Nothing falls back to a
// mesh, a larger tolerance or a silent repair: an operation that cannot meet
// its own check is rejected with the reason.
namespace {
bool solidOp090b(const std::string& op){
    static const std::set<std::string> ops{"wedge","frustum","polygon_prism","taper_extrude","pipe","cap_surface","scale","scale_xyz","revolve_cut","revolve_boss","unify_faces","defeature","fragments","grid_pattern","push_pull","pipe_cut"};
    return ops.count(op)!=0;
}
void fields090b(const V& request,const std::string& op){
    static const std::map<std::string,std::vector<const char*>> accepted{
        {"wedge",{"width","depth","height","top_width"}},
        {"frustum",{"width","depth","height","top_width","top_depth","top_dx","top_dy"}},
        {"polygon_prism",{"sides","radius","across_flats","height","angle"}},
        {"taper_extrude",{"profile","depth","angle"}},
        {"pipe",{"input_brep","input_topology","radius","inner_radius"}},
        {"cap_surface",{"input_brep","input_topology"}},
        {"scale",{"input_brep","input_topology","factor","cx","cy","cz"}},
        {"scale_xyz",{"input_brep","input_topology","sx","sy","sz","cx","cy","cz"}},
        {"revolve_cut",{"input_brep","input_topology","profile","axis","angle"}},
        {"revolve_boss",{"input_brep","input_topology","profile","axis","angle"}},
        {"unify_faces",{"input_brep","input_topology"}},
        {"defeature",{"input_brep","input_topology","faces"}},
        {"fragments",{"input_brep","input_topology","tool_brep","tool_topology","tool_namespace"}},
        {"grid_pattern",{"input_brep","input_topology","count","dx","dy","dz","count2","dx2","dy2","dz2","fuse"}},
        {"push_pull",{"input_brep","input_topology","face","distance"}},
        {"pipe_cut",{"input_brep","input_topology","tool_brep","tool_topology","tool_namespace","radius"}}};
    const auto found=accepted.find(op);if(found==accepted.end())throw std::runtime_error("Unknown 090B solid operation: "+op);
    std::set<std::string> allowed{"op"};for(const char* key:found->second)allowed.insert(key);
    for(const auto& field:request.obj)if(!allowed.count(field.first)){
        std::string names;for(const char* key:found->second)names+=(names.empty()?"":", ")+std::string(key);
        throw std::runtime_error("Unknown "+op+" field: "+field.first+" (accepted: "+names+")");
    }
}
double volumeTolerance090b(double volume){return std::max(1e-6,std::abs(volume)*1e-7);}
void requireVolume090b(double observed,double expected,const std::string& what){
    if(!std::isfinite(observed)||!std::isfinite(expected)||std::abs(observed-expected)>volumeTolerance090b(expected))
        throw std::runtime_error(what+": measured "+std::to_string(observed)+" mm3, exact expectation "+std::to_string(expected)+" mm3, limit "+std::to_string(volumeTolerance090b(expected))+" mm3");
}
// Lexicographic order of measured keys in which values closer than their
// tolerance count as equal and fall through to the next key, so last-bit
// rounding cannot swap semantic names. Insertion sort: well defined for the
// tolerant comparison and stable for equal keys.
template<class Item,class Keys>void tolerantSort090b(std::vector<Item>& items,Keys keys,const std::vector<double>& tolerances){
    auto before=[&](const Item& a,const Item& b){const auto x=keys(a),y=keys(b);for(size_t i=0;i<x.size();++i)if(std::abs(x[i]-y[i])>tolerances[i])return x[i]<y[i];return false;};
    for(size_t i=1;i<items.size();++i)for(size_t j=i;j>0&&before(items[j],items[j-1]);--j)std::swap(items[j],items[j-1]);
}
// 1e-6 mm, or 1e-9 of the model diagonal for large models.
double orderTolerance090b(const TopoDS_Shape& shape){const auto b=bounds(shape);return std::max(1e-6,1e-9*std::sqrt((b[3]-b[0])*(b[3]-b[0])+(b[4]-b[1])*(b[4]-b[1])+(b[5]-b[2])*(b[5]-b[2])));}
std::string namespace090b(const std::vector<Ref>& refs,const std::string& base){
    std::string nameSpace=base;
    for(int ordinal=2;;++ordinal){bool occupied=false;for(const auto& ref:refs)occupied|=ref.name.rfind(nameSpace+".",0)==0;if(!occupied)return nameSpace;nameSpace=base+std::to_string(ordinal);}
}
void renamespace090b(std::vector<Ref>& toolRefs,const std::string& base,const std::string& nameSpace){
    if(nameSpace==base)return;for(auto& ref:toolRefs)if(ref.name.rfind(base+".",0)==0)ref.name=nameSpace+ref.name.substr(base.size());
}
// Outward normal of a face from its own surface derivatives and orientation;
// independent of whether the support plane's axis system is direct.
gp_Dir faceNormal090b(const TopoDS_Face& face){
    double u1=0,u2=0,v1=0,v2=0;BRepTools::UVBounds(face,u1,u2,v1,v2);
    BRepAdaptor_Surface surface(face);BRepLProp_SLProps props(surface,(u1+u2)*.5,(v1+v2)*.5,1,1e-9);
    if(!props.IsNormalDefined())throw std::runtime_error("Face normal is undefined at its parametric centre");
    gp_Dir normal=props.Normal();if(face.Orientation()==TopAbs_REVERSED)normal.Reverse();return normal;
}
size_t uniqueCount090b(const TopoDS_Shape& shape,TopAbs_ShapeEnum kind){TopTools_IndexedMapOfShape map;TopExp::MapShapes(shape,kind,map);return (size_t)map.Extent();}
// Base z=0 rectangle [x0,x1]x[y0,y1]: bottom/top by normal, each side face by
// the base edge it stands on, so inclined faces keep a stable name.
void nameBlockFaces090b(const TopoDS_Shape& solid,double x0,double x1,double y0,double y1,std::vector<Ref>& refs){
    for(const auto& item:shapes(solid,TopAbs_FACE)){
        const auto face=TopoDS::Face(item);const gp_Dir normal=faceNormal090b(face);
        if(normal.Z()<=-1+1e-9){add(refs,"z_min","face",face);continue;}
        if(normal.Z()>=1-1e-9){add(refs,"z_max","face",face);continue;}
        std::string name;
        for(const auto& boundary:shapes(face,TopAbs_EDGE)){
            TopoDS_Vertex a,b;TopExp::Vertices(TopoDS::Edge(boundary),a,b);if(a.IsNull()||b.IsNull())continue;
            const gp_Pnt p=BRep_Tool::Pnt(a),q=BRep_Tool::Pnt(b);if(std::abs(p.Z())>1e-9||std::abs(q.Z())>1e-9||p.Distance(q)<=1e-9)continue;
            const gp_XYZ m=(p.XYZ()+q.XYZ())*.5;
            name=std::abs(m.X()-x0)<=1e-7?"x_min":std::abs(m.X()-x1)<=1e-7?"x_max":std::abs(m.Y()-y0)<=1e-7?"y_min":std::abs(m.Y()-y1)<=1e-7?"y_max":"";
            if(!name.empty())break;
        }
        if(name.empty())throw std::runtime_error("Block side face does not stand on a base edge");
        add(refs,name,"face",face);
    }
}
// Local wedge frame: local X = world X, local Y = world Z (height), local Z = world -Y.
gp_Ax2 wedgeAxes090b(double originX,double originY){return gp_Ax2(gp_Pnt(originX,originY,0),gp_Dir(0,-1,0),gp_Dir(1,0,0));}

TopoDS_Shape wedge090b(const V& request,std::vector<Ref>& refs,V& receipt){
    const double w=positive(request,"width"),d=positive(request,"depth"),h=positive(request,"height"),top=optional(request,"top_width",0);
    if(!(top>=0)||top>=w)throw std::runtime_error("Wedge top_width must be in [0, width); a top as wide as the base is a box");
    BRepPrimAPI_MakeWedge maker(wedgeAxes090b(0,d),w,h,d,top);maker.Build();if(!maker.IsDone())throw std::runtime_error("Native wedge construction failed");
    TopoDS_Shape solid=maker.Solid();if(properties(solid)<0)solid.Reverse();nameBlockFaces090b(solid,0,w,0,d,refs);
    const double expected=d*h*(w+top)*.5;requireVolume090b(properties(solid),expected,"Wedge volume check");
    receipt.set("expected_volume_mm3",V::makeNum(expected));receipt.set("inclined_face",V::makeStr("x_max"));receipt.set("top_face_present",V::makeBool(top>0));return solid;
}
TopoDS_Shape frustum090b(const V& request,std::vector<Ref>& refs,V& receipt){
    const double w=positive(request,"width"),d=positive(request,"depth"),h=positive(request,"height"),tw=scalar(request,"top_width"),td=scalar(request,"top_depth"),dx=optional(request,"top_dx",0),dy=optional(request,"top_dy",0);
    if(tw<0||td<0)throw std::runtime_error("Frustum top_width and top_depth must be nonnegative; 0 and 0 make a pyramid apex");
    const double xmin=w*.5+dx-tw*.5,zmin=d*.5-dy-td*.5;
    BRepPrimAPI_MakeWedge maker(wedgeAxes090b(-w*.5,d*.5),w,h,d,xmin,zmin,xmin+tw,zmin+td);maker.Build();if(!maker.IsDone())throw std::runtime_error("Native frustum construction failed");
    TopoDS_Shape solid=maker.Solid();if(properties(solid)<0)solid.Reverse();nameBlockFaces090b(solid,-w*.5,w*.5,-d*.5,d*.5,refs);
    // Prismatoid rule; exact because every horizontal section is a rectangle
    // whose sides vary linearly with height.
    const double expected=h/6.*(w*d+(w+tw)*(d+td)+tw*td);requireVolume090b(properties(solid),expected,"Frustum prismatoid volume check");
    receipt.set("expected_volume_mm3",V::makeNum(expected));receipt.set("apex",V::makeBool(tw==0&&td==0));return solid;
}
TopoDS_Shape polygonPrism090b(const V& request,std::vector<Ref>& refs,V& receipt){
    const double pi=std::acos(-1.0);const int n=whole(request,"sides",3,64);const double h=positive(request,"height");
    if((request.find("radius")==nullptr)==(request.find("across_flats")==nullptr))throw std::runtime_error("Polygon prism needs exactly one of radius (circumradius) or across_flats");
    const double radius=request.find("radius")?positive(request,"radius"):positive(request,"across_flats")/(2*std::cos(pi/n)),start=optional(request,"angle",0)*pi/180;
    BRepBuilderAPI_MakePolygon polygon;for(int i=0;i<n;++i){const double a=start+2*pi*i/n;polygon.Add(gp_Pnt(radius*std::cos(a),radius*std::sin(a),0));}polygon.Close();
    if(!polygon.IsDone())throw std::runtime_error("Regular polygon construction failed");
    BRepBuilderAPI_MakeFace face(polygon.Wire(),true);if(!face.IsDone())throw std::runtime_error("Regular polygon face failed");
    BRepPrimAPI_MakePrism prism(face.Face(),gp_Vec(0,0,h));prism.Build();if(!prism.IsDone())throw std::runtime_error("Polygon prism failed");
    TopoDS_Shape solid=prism.Shape();add(refs,"cap.start","face",prism.FirstShape());add(refs,"cap.end","face",prism.LastShape());
    int index=0;for(BRepTools_WireExplorer walk(polygon.Wire());walk.More();walk.Next(),++index){const auto& generated=prism.Generated(walk.Current());if(generated.Extent()==1)add(refs,"side."+std::to_string(index),"face",generated.First());}
    const double expected=.5*n*radius*radius*std::sin(2*pi/n)*h;requireVolume090b(properties(solid),expected,"Polygon prism volume check");
    receipt.set("circumradius_mm",V::makeNum(radius));receipt.set("across_flats_mm",V::makeNum(2*radius*std::cos(pi/n)));receipt.set("expected_volume_mm3",V::makeNum(expected));return solid;
}
double wireArea090b(const TopoDS_Wire& wire){BRepBuilderAPI_MakeFace face(wire,true);if(!face.IsDone())throw std::runtime_error("Offset profile does not bound a planar face");return properties(face.Face(),'a');}
TopoDS_Shape taperExtrude090b(const V& request,std::vector<Ref>& refs,V& receipt){
    const double pi=std::acos(-1.0);const V& profile=need(request,"profile");auto built=profileFace(profile);const TopoDS_Face base=built.first;
    if(shapes(base,TopAbs_WIRE).size()!=1)throw std::runtime_error("taper_extrude needs one closed outer loop without holes");
    const double depth=positive(request,"depth"),degrees=scalar(request,"angle");
    if(!(std::abs(degrees)>1e-6&&std::abs(degrees)<60))throw std::runtime_error("Taper angle must be nonzero and within (-60, 60) degrees; positive narrows the profile");
    const auto m=frame(profile);const gp_Vec normal(m[8],m[9],m[10]);const TopoDS_Wire outer=BRepTools::OuterWire(base);const size_t edgeCount=shapes(outer,TopAbs_EDGE).size();
    // Positive BRepOffsetAPI_MakeOffset values grow a closed planar profile.
    auto offsetWire=[&](double distance){
        const std::string failure="taper_extrude cannot offset the profile by "+std::to_string(distance)+" mm: the loop collapses, splits or loses an edge within the depth; reduce the angle or the depth";
        TopoDS_Shape offsetShape;
        try{BRepOffsetAPI_MakeOffset maker(base,GeomAbs_Intersection,false);maker.Perform(distance);if(maker.IsDone())offsetShape=maker.Shape();}catch(const Standard_Failure&){offsetShape.Nullify();}
        if(offsetShape.IsNull())throw std::runtime_error(failure);
        const auto wires=shapes(offsetShape,TopAbs_WIRE);
        if(wires.size()!=1||shapes(wires.front(),TopAbs_EDGE).size()!=edgeCount||!BRep_Tool::IsClosed(wires.front()))throw std::runtime_error(failure);
        TopoDS_Wire wire=TopoDS::Wire(wires.front());BRepLib::BuildCurves3d(wire);return wire;
    };
    const double offset=-depth*std::tan(degrees*pi/180);const TopoDS_Wire top=offsetWire(offset),middle=offsetWire(offset*.5);
    const double startArea=properties(base,'a'),endArea=wireArea090b(top),middleArea=wireArea090b(middle);
    if((degrees>0)!=(endArea<startArea))throw std::runtime_error("Exact profile offset did not change the section area in the tapered direction");
    gp_Trsf lift;lift.SetTranslation(normal*depth);
    BRepOffsetAPI_ThruSections loft(true,true,1e-6);loft.AddWire(outer);loft.AddWire(TopoDS::Wire(transformed(top,lift)));loft.CheckCompatibility(true);loft.Build();
    if(!loft.IsDone())throw std::runtime_error("Ruled taper between the exact profile and its offset failed");
    TopoDS_Shape solid=loft.Shape();if(shapes(solid,TopAbs_SOLID).size()!=1)throw std::runtime_error("Tapered extrusion did not close one solid");if(properties(solid)<0)solid.Reverse();
    add(refs,"cap.start","face",loft.FirstShape());add(refs,"cap.end","face",loft.LastShape());
    for(const auto& [name,edge]:built.second){TopoDS_Shape generated=loft.GeneratedFace(edge);if(generated.IsNull()){const auto& listed=loft.Generated(edge);if(listed.Extent()==1)generated=listed.First();}if(!generated.IsNull())add(refs,"side."+name,"face",generated);}
    // Offset sections have areas quadratic in height, so Simpson's rule is exact.
    const double expected=depth/6.*(startArea+4*middleArea+endArea);requireVolume090b(properties(solid),expected,"Tapered extrusion exact section-area volume check");
    receipt.set("depth_mm",V::makeNum(depth));receipt.set("angle_deg",V::makeNum(degrees));receipt.set("top_offset_mm",V::makeNum(offset));receipt.set("start_area_mm2",V::makeNum(startArea));receipt.set("middle_area_mm2",V::makeNum(middleArea));receipt.set("end_area_mm2",V::makeNum(endArea));receipt.set("expected_volume_mm3",V::makeNum(expected));receipt.set("join",V::makeStr("intersection"));return solid;
}

struct PipePath090b{TopoDS_Wire wire;gp_Pnt start,end;gp_Dir tangent;double length=0,minimumBend=1e300;size_t edges=0;};
PipePath090b pipePath090b(const TopoDS_Shape& source){
    const auto wires=shapes(source,TopAbs_WIRE);if(wires.size()!=1||!shapes(source,TopAbs_FACE).empty())throw std::runtime_error("Pipe path must be one exact curve wire (a curve feature)");
    PipePath090b path;path.wire=TopoDS::Wire(wires.front());if(BRep_Tool::IsClosed(path.wire))throw std::runtime_error("Pipe path must be open; closed rings are not supported");
    bool first=true;
    for(BRepTools_WireExplorer walk(path.wire);walk.More();walk.Next()){
        const TopoDS_Edge edge=walk.Current();if(BRep_Tool::Degenerated(edge))continue;BRepAdaptor_Curve curve(edge);
        const double a=curve.FirstParameter(),b=curve.LastParameter();if(!std::isfinite(a)||!std::isfinite(b)||b<=a)throw std::runtime_error("Pipe path edge is unbounded");
        const bool reversed=edge.Orientation()==TopAbs_REVERSED;path.length+=GCPnts_AbscissaPoint::Length(curve,1e-8);++path.edges;
        if(first){gp_Pnt p;gp_Vec t;curve.D1(reversed?b:a,p,t);if(reversed)t.Reverse();if(t.Magnitude()<=1e-12)throw std::runtime_error("Pipe path start tangent is degenerate");path.start=p;path.tangent=gp_Dir(t);first=false;}
        path.end=curve.Value(reversed?a:b);
        for(int i=0;i<=64;++i){BRepLProp_CLProps props(curve,a+(b-a)*i/64.,2,1e-9);if(!props.IsTangentDefined())continue;const double k=props.Curvature();if(std::isfinite(k)&&k>1e-12)path.minimumBend=std::min(path.minimumBend,1/k);}
    }
    if(first||!(path.length>1e-6))throw std::runtime_error("Pipe path has no measurable length");return path;
}
TopoDS_Shape pipeSolid090b(const PipePath090b& path,double radius){
    BRepBuilderAPI_MakeEdge circle(gp_Circ(gp_Ax2(path.start,path.tangent),radius));if(!circle.IsDone())throw std::runtime_error("Pipe section circle failed");
    BRepBuilderAPI_MakeWire section(circle.Edge());if(!section.IsDone())throw std::runtime_error("Pipe section wire failed");
    BRepOffsetAPI_MakePipeShell pipe(path.wire);pipe.SetMode(false);pipe.SetTolerance(1e-6,1e-6,1e-4);pipe.Add(section.Wire(),false,true);pipe.Build();
    if(!pipe.IsDone()||!pipe.MakeSolid())throw std::runtime_error("Exact pipe sweep failed along the path");
    TopoDS_Shape solid=pipe.Shape();if(properties(solid)<0)solid.Reverse();return solid;
}
void namePipe090b(const TopoDS_Shape& solid,const PipePath090b& path,double radius,double inner,const std::string& prefix,std::vector<Ref>& refs){
    int outerIndex=0,innerIndex=0;
    for(const auto& item:shapes(solid,TopAbs_FACE)){
        const auto face=TopoDS::Face(item);BRepAdaptor_Surface surface(face);double u1=0,u2=0,v1=0,v2=0;BRepTools::UVBounds(face,u1,u2,v1,v2);const gp_Pnt sample=surface.Value((u1+u2)*.5,(v1+v2)*.5);
        if(surface.GetType()==GeomAbs_Plane){add(refs,prefix+(sample.Distance(path.start)<=sample.Distance(path.end)?"cap.start":"cap.end"),"face",face);continue;}
        BRepExtrema_DistShapeShape distance(BRepBuilderAPI_MakeVertex(sample).Vertex(),path.wire);distance.Perform();if(!distance.IsDone())throw std::runtime_error("Pipe face classification failed");
        const bool outer=inner<=0||std::abs(distance.Value()-radius)<=std::abs(distance.Value()-inner);int& slot=outer?outerIndex:innerIndex;
        add(refs,prefix+(outer?"side.outer":"side.inner")+(slot?"."+std::to_string(slot):std::string()),"face",face);++slot;
    }
}
TopoDS_Shape pipeTool090b(const PipePath090b& path,double radius,double inner,V& receipt){
    const double pi=std::acos(-1.0);
    if(radius>=path.minimumBend)throw std::runtime_error("Pipe radius "+std::to_string(radius)+" mm reaches the path's smallest sampled bend radius "+std::to_string(path.minimumBend)+" mm; the section would fold");
    TopoDS_Shape solid=pipeSolid090b(path,radius);
    if(inner>0){BRepAlgoAPI_Cut hollow(solid,pipeSolid090b(path,inner));if(!hollow.IsDone()||hollow.HasErrors())throw std::runtime_error("Hollow pipe bore cut failed");solid=hollow.Shape();if(properties(solid)<0)solid.Reverse();}
    shapeReport(solid,true);
    BRepAlgoAPI_Check check(solid,true,true);if(!check.IsValid())throw std::runtime_error("Pipe failed native small-edge/self-interference checks; adjacent path segments or coils make the section collide");
    // Tube formula: a section kept perpendicular to its path, with the centroid
    // on the path, sweeps exactly area x path length while it does not fold.
    const double expected=pi*(radius*radius-inner*inner)*path.length,observed=properties(solid),deviation=std::abs(observed-expected)/expected;
    if(!std::isfinite(deviation)||deviation>1e-4)throw std::runtime_error("Pipe volume "+std::to_string(observed)+" mm3 deviates from the tube formula "+std::to_string(expected)+" mm3 by more than 1e-4; the swept frame twists or folds the section");
    receipt.set("path_length_mm",V::makeNum(path.length));receipt.set("path_edges",V::makeNum((double)path.edges));receipt.set("minimum_sampled_bend_radius_mm",path.minimumBend<1e299?V::makeNum(path.minimumBend):V{});receipt.set("bend_check",V::makeStr("65 native curvature samples per path edge"));
    receipt.set("radius_mm",V::makeNum(radius));receipt.set("inner_radius_mm",V::makeNum(inner));receipt.set("section_frame",V::makeStr("corrected_frenet"));receipt.set("tube_formula_volume_mm3",V::makeNum(expected));receipt.set("tube_formula_relative_deviation",V::makeNum(deviation));receipt.set("tube_formula_bound",V::makeNum(1e-4));receipt.set("native_self_interference_check",V::makeBool(true));
    return solid;
}
// Free (single-face) boundary edges, never seams or degenerate edges.
std::vector<TopoDS_Wire> freeLoops090b(const TopoDS_Shape& shape,size_t& openChains){
    TopTools_IndexedDataMapOfShapeListOfShape owners;TopExp::MapShapesAndAncestors(shape,TopAbs_EDGE,TopAbs_FACE,owners);
    Handle(TopTools_HSequenceOfShape) freeEdges=new TopTools_HSequenceOfShape;
    for(int i=1;i<=owners.Extent();++i){const auto edge=TopoDS::Edge(owners.FindKey(i));if(BRep_Tool::Degenerated(edge))continue;std::vector<TopoDS_Shape> faces;
        for(TopTools_ListIteratorOfListOfShape it(owners.FindFromIndex(i));it.More();it.Next())if(std::none_of(faces.begin(),faces.end(),[&](const TopoDS_Shape& f){return f.IsSame(it.Value());}))faces.push_back(it.Value());
        if(faces.size()==1&&!BRep_Tool::IsClosed(edge,TopoDS::Face(faces.front())))freeEdges->Append(edge);}
    std::vector<TopoDS_Wire> loops;openChains=0;if(freeEdges->IsEmpty())return loops;
    const auto wires=ShapeAnalysis_FreeBounds::ConnectEdgesToWires(freeEdges,1e-7,true);
    for(int i=1;!wires.IsNull()&&i<=wires->Length();++i){const auto wire=TopoDS::Wire(wires->Value(i));if(BRep_Tool::IsClosed(wire))loops.push_back(wire);else ++openChains;}
    return loops;
}
TopoDS_Shape capSurface090b(const V& request,std::vector<Ref>& refs,V& receipt){
    const TopoDS_Shape source=readBrep(word(request,"input_brep"));
    if(!shapes(source,TopAbs_SOLID).empty()||shapes(source,TopAbs_FACE).empty())throw std::runtime_error("cap_surface needs one open surface body (a face or shell), not a solid");
    shapeReport(source,false);refs=inputRefs(request,"input_brep","input_topology",source);
    size_t openChains=0;auto loops=freeLoops090b(source,openChains);
    if(openChains)throw std::runtime_error("cap_surface found "+std::to_string(openChains)+" open boundary chain(s); every free boundary must be a closed loop");
    if(loops.empty())throw std::runtime_error("The surface has no free boundary; it is already closed (use sew with p.solid=1)");
    if(loops.size()>64)throw std::runtime_error("cap_surface closes at most 64 boundary loops");
    struct Cap{std::array<double,4> key;TopoDS_Face face;double planarity;};std::vector<Cap> caps;
    for(size_t i=0;i<loops.size();++i){
        BRepLib_FindSurface plane(loops[i],1e-7,true,true);if(!plane.Found())throw std::runtime_error("Boundary loop "+std::to_string(i)+" is not planar within 1e-7 mm; close it with surface_fill and sew instead");
        BRepBuilderAPI_MakeFace face(loops[i],true);if(!face.IsDone())throw std::runtime_error("Planar cap face construction failed");
        GProp_GProps props;BRepGProp::SurfaceProperties(face.Face(),props);const gp_Pnt c=props.CentreOfMass();caps.push_back({{c.X(),c.Y(),c.Z(),properties(face.Face(),'a')},face.Face(),plane.ToleranceReached()});
    }
    const double tolerance=orderTolerance090b(source);
    double largestCap=0;for(const auto& cap:caps)largestCap=std::max(largestCap,cap.key[3]);
    tolerantSort090b(caps,[](const Cap& cap){return cap.key;},{tolerance,tolerance,tolerance,std::max(1e-6,largestCap*1e-9)});
    // Each cap shares its boundary edges with the surface. Orient it so every
    // shared edge runs opposite in its two faces; no sewing or gap healing.
    const auto sourceFaces=shapes(source,TopAbs_FACE);
    auto orientationIn=[](const TopoDS_Shape& face,const TopoDS_Shape& edge){for(TopExp_Explorer walk(face,TopAbs_EDGE);walk.More();walk.Next())if(walk.Current().IsSame(edge))return walk.Current().Orientation();return TopAbs_EXTERNAL;};
    BRep_Builder builder;TopoDS_Shell shell;builder.MakeShell(shell);for(const auto& face:sourceFaces)builder.Add(shell,face);
    for(auto& cap:caps){
        TopExp_Explorer first(cap.face,TopAbs_EDGE);if(!first.More())throw std::runtime_error("Cap face has no boundary edge");const TopoDS_Shape edge=first.Current();TopAbs_Orientation neighbour=TopAbs_EXTERNAL;
        for(const auto& face:sourceFaces){neighbour=orientationIn(face,edge);if(neighbour==TopAbs_FORWARD||neighbour==TopAbs_REVERSED)break;}
        if(neighbour!=TopAbs_FORWARD&&neighbour!=TopAbs_REVERSED)throw std::runtime_error("Cap boundary is not shared with the surface");
        if(edge.Orientation()==neighbour)cap.face.Reverse();builder.Add(shell,cap.face);
    }
    TopTools_IndexedMapOfShape edgeIndex;std::vector<std::pair<int,int>> uses; // (occurrences, forward occurrences)
    for(const auto& face:shapes(shell,TopAbs_FACE))for(TopExp_Explorer walk(face,TopAbs_EDGE);walk.More();walk.Next()){
        if(BRep_Tool::Degenerated(TopoDS::Edge(walk.Current())))continue;const int index=edgeIndex.Add(walk.Current());if((size_t)index>uses.size())uses.resize((size_t)index,{0,0});
        auto& count=uses[(size_t)index-1];++count.first;count.second+=walk.Current().Orientation()==TopAbs_FORWARD;}
    for(const auto& count:uses)if(count.first!=2||count.second!=1)throw std::runtime_error("Capped surface is not one closed, consistently oriented manifold shell; sew multi-face surfaces first");
    shell.Closed(true);BRepBuilderAPI_MakeSolid maker(shell);maker.Build();if(!maker.IsDone())throw std::runtime_error("Closed shell did not make a solid");
    TopoDS_Solid solid=maker.Solid();BRepLib::OrientClosedSolid(solid);TopoDS_Shape result=solid;const double signedVolume=properties(result);if(signedVolume<0)result.Reverse();
    shapeReport(result,true);BRepAlgoAPI_Check check(result,true,true);if(!check.IsValid())throw std::runtime_error("Capped solid failed native self-interference checks");
    // Measured closure: the solid's boundary is exactly the surface plus its caps.
    const double surfaceArea=properties(source,'a'),boundaryArea=properties(result,'a');double capArea=0,planarity=0;V areas=V::makeArr(),deviations=V::makeArr();
    for(size_t i=0;i<caps.size();++i){add(refs,"cap."+std::to_string(i),"face",caps[i].face);capArea+=caps[i].key[3];planarity=std::max(planarity,caps[i].planarity);areas.arr.push_back(V::makeNum(caps[i].key[3]));deviations.arr.push_back(V::makeNum(caps[i].planarity));}
    if(std::abs(boundaryArea-surfaceArea-capArea)>std::max(1e-6,boundaryArea*1e-9))throw std::runtime_error("Capped solid boundary area "+std::to_string(boundaryArea)+" mm2 differs from surface plus caps "+std::to_string(surfaceArea+capArea)+" mm2");
    receipt.set("caps",V::makeNum((double)caps.size()));receipt.set("cap_areas_mm2",areas);receipt.set("cap_planarity_deviation_mm",deviations);receipt.set("max_cap_planarity_deviation_mm",V::makeNum(planarity));receipt.set("planarity_bound_mm",V::makeNum(1e-7));
    receipt.set("cap_order",V::makeStr("cap area centroid x, then y, then z (equal within "+std::to_string(tolerance)+" mm), then area"));receipt.set("surface_area_mm2",V::makeNum(surfaceArea));receipt.set("boundary_area_mm2",V::makeNum(boundaryArea));receipt.set("area_conservation_checked",V::makeBool(true));
    receipt.set("enclosed_volume_positive",V::makeBool(std::abs(signedVolume)>0));receipt.set("orientation_reversed",V::makeBool(signedVolume<0));receipt.set("sewing_performed",V::makeBool(false));receipt.set("gap_healing",V::makeBool(false));
    return result;
}

TopoDS_Shape scale090b(const TopoDS_Shape& input,const V& request,std::vector<Ref>& refs,V& receipt){
    const double factor=positive(request,"factor");if(factor<1e-3||factor>1e3||std::abs(factor-1)<=1e-12)throw std::runtime_error("Scale factor must lie in [0.001, 1000] and differ from 1");
    const gp_Pnt center(optional(request,"cx",0),optional(request,"cy",0),optional(request,"cz",0));
    gp_Trsf similarity;similarity.SetScale(center,factor);BRepBuilderAPI_Transform algorithm(input,similarity,true);if(!algorithm.IsDone())throw std::runtime_error("Native uniform scale failed");
    const TopoDS_Shape result=algorithm.Shape();refs=propagated(refs,result,algorithm);
    // Stored reference origins (planar axis references) move with the body.
    for(auto& ref:refs)if(const V* previous=ref.seed.find("origin"))ref.seed.set("origin",vec(point(*previous,"reference origin").Transformed(similarity).XYZ()));
    const double before=properties(input);requireVolume090b(properties(result),before*factor*factor*factor,"Uniform scale volume check");
    receipt.set("factor",V::makeNum(factor));receipt.set("center_mm",vec(center.XYZ()));receipt.set("analytic_surfaces_kept",V::makeBool(true));return result;
}
// BRepBuilderAPI_GTransform::Modified() does not report its images; its
// ModifiedShape() does. The structure-preserving modifier keeps the explorer
// order, which binds any shape ModifiedShape() cannot resolve.
struct ModifiedShapes090b{
    BRepBuilderAPI_GTransform& algorithm;const TopoDS_Shape& input;const TopoDS_Shape& result;TopTools_ListOfShape list;
    const TopTools_ListOfShape& Modified(const TopoDS_Shape& shape){
        list.Clear();TopoDS_Shape image;try{image=algorithm.ModifiedShape(shape);}catch(const Standard_Failure&){image.Nullify();}
        if(image.IsNull()||indexOf(result,image,shape.ShapeType())<0){image.Nullify();const auto before=shapes(input,shape.ShapeType()),after=shapes(result,shape.ShapeType());const int index=indexOf(input,shape,shape.ShapeType());if(index>=0&&before.size()==after.size())image=after[(size_t)index];}
        if(!image.IsNull())list.Append(image);return list;
    }
    const TopTools_ListOfShape& Generated(const TopoDS_Shape&){list.Clear();return list;}
};
TopoDS_Shape scaleXyz090b(const TopoDS_Shape& input,const V& request,std::vector<Ref>& refs,V& receipt){
    const double sx=positive(request,"sx"),sy=positive(request,"sy"),sz=positive(request,"sz");
    for(double s:{sx,sy,sz})if(s<1e-3||s>1e3)throw std::runtime_error("scale_xyz factors must lie in [0.001, 1000]");
    if(std::abs(sx-sy)<=1e-12&&std::abs(sy-sz)<=1e-12)throw std::runtime_error("scale_xyz needs unequal factors; use op scale for a uniform similarity that keeps analytic faces");
    const gp_XYZ c(optional(request,"cx",0),optional(request,"cy",0),optional(request,"cz",0));
    gp_GTrsf affine;affine.SetVectorialPart(gp_Mat(sx,0,0,0,sy,0,0,0,sz));affine.SetTranslationPart(gp_XYZ(c.X()*(1-sx),c.Y()*(1-sy),c.Z()*(1-sz)));
    BRepBuilderAPI_GTransform algorithm(input,affine,true);if(!algorithm.IsDone())throw std::runtime_error("Native non-uniform scale failed");
    const TopoDS_Shape result=algorithm.Shape();ModifiedShapes090b history{algorithm,input,result,{}};refs=propagated(refs,result,history);
    for(auto& ref:refs){
        for(const char* key:{"axis","tangent"})if(const V* previous=ref.seed.find(key)){const auto value=point(*previous,"reference direction");gp_Vec scaled(value.X()*sx,value.Y()*sy,value.Z()*sz);if(scaled.Magnitude()>1e-12)ref.seed.set(key,vec(scaled.Normalized().XYZ()));}
        if(const V* previous=ref.seed.find("origin")){gp_XYZ moved=point(*previous,"reference origin").XYZ();affine.Transforms(moved);ref.seed.set("origin",vec(moved));}
    }
    requireOneSolid(result,"Non-uniform scale result");const double before=properties(input);requireVolume090b(properties(result),before*sx*sy*sz,"Non-uniform scale volume check");
    V factors=V::makeArr();for(double s:{sx,sy,sz})factors.arr.push_back(V::makeNum(s));receipt.set("factors",factors);receipt.set("center_mm",vec(c));receipt.set("faces_converted_to_exact_bspline",V::makeBool(true));return result;
}
TopoDS_Shape revolveFeature090b(const TopoDS_Shape& input,const V& request,const std::string& op,std::vector<Ref>& refs,V& receipt){
    const double pi=std::acos(-1.0);const V& profile=need(request,"profile");auto built=profileFace(profile);const TopoDS_Face face=built.first;
    const std::string axisName=word(request,"axis");if(axisName!="X"&&axisName!="Y")throw std::runtime_error("Revolve axis must be the sketch X or Y axis through the sketch origin");
    const auto m=frame(profile);const int a=axisName=="X"?0:1;const gp_Pnt origin(m[12],m[13],m[14]);const gp_Dir axis(m[a*4],m[a*4+1],m[a*4+2]);const gp_Dir across=gp_Dir(m[8],m[9],m[10]).Crossed(axis);
    const double degrees=scalar(request,"angle");if(!(degrees>0&&degrees<=360))throw std::runtime_error("Revolve angle must be in (0, 360] degrees");
    gp_Trsf toAxis;toAxis.SetTransformation(gp_Ax3(origin,axis,across));const auto box=bounds(transformed(face,toAxis));
    if(box[0]<-1e-7&&box[3]>1e-7)throw std::runtime_error("Revolve profile crosses its axis; keep the profile on one side (it may touch the axis)");
    if(std::max(std::abs(box[0]),std::abs(box[3]))<=1e-7)throw std::runtime_error("Revolve profile lies on its axis and sweeps no volume");
    const bool full=std::abs(degrees-360)<=1e-9;const double angle=degrees*pi/180;const gp_Ax1 revolution(origin,axis);
    std::unique_ptr<BRepPrimAPI_MakeRevol> revol=full?std::make_unique<BRepPrimAPI_MakeRevol>(face,revolution,true):std::make_unique<BRepPrimAPI_MakeRevol>(face,revolution,angle,true);
    revol->Build();if(!revol->IsDone())throw std::runtime_error("Native revolution of the profile failed");
    TopoDS_Shape tool=revol->Shape();if(properties(tool)<0)tool.Reverse();shapeReport(tool,true);
    // Pappus: profile area x path length of its centroid.
    GProp_GProps props;BRepGProp::SurfaceProperties(face,props,1e-12);const double area=props.Mass();gp_Vec radial(origin,props.CentreOfMass());radial-=gp_Vec(axis)*radial.Dot(gp_Vec(axis));
    const double expected=area*radial.Magnitude()*angle,toolVolume=properties(tool);requireVolume090b(toolVolume,expected,"Revolved profile failed its Pappus volume check");
    const std::string base=op=="revolve_cut"?"groove":"revolve";std::vector<Ref> toolRefs;
    for(const auto& [name,edge]:built.second){const auto& generated=revol->Generated(edge);if(generated.Extent()==1)add(toolRefs,base+".side."+name,"face",generated.First());}
    if(!full){add(toolRefs,base+".start","face",revol->FirstShape());add(toolRefs,base+".end","face",revol->LastShape());}
    const std::string nameSpace=namespace090b(refs,base);renamespace090b(toolRefs,base,nameSpace);
    const double before=properties(input);TopoDS_Shape result;
    if(op=="revolve_cut"){BRepAlgoAPI_Cut algorithm(input,tool);if(!algorithm.IsDone()||algorithm.HasErrors())throw std::runtime_error("Revolved cut failed without tolerance fallback");result=algorithm.Shape();refs=propagated(refs,result,algorithm);auto produced=propagated(toolRefs,result,algorithm);refs.insert(refs.end(),produced.begin(),produced.end());}
    else{BRepAlgoAPI_Fuse algorithm(input,tool);if(!algorithm.IsDone()||algorithm.HasErrors())throw std::runtime_error("Revolved boss union failed without tolerance fallback");result=algorithm.Shape();refs=propagated(refs,result,algorithm);auto produced=propagated(toolRefs,result,algorithm);refs.insert(refs.end(),produced.begin(),produced.end());}
    const size_t solids=shapes(result,TopAbs_SOLID).size();
    if(solids!=1)throw std::runtime_error(op=="revolve_cut"?"revolve_cut leaves "+std::to_string(solids)+" solids; the groove separates the source (use split_tool to keep pieces)":"revolve_boss leaves "+std::to_string(solids)+" solids; the revolved profile must touch or overlap the source");
    const double after=properties(result),change=op=="revolve_cut"?before-after:after-before;
    if(change<=volumeTolerance090b(before))throw std::runtime_error(op=="revolve_cut"?"revolve_cut removed no material; the revolved profile must overlap the source":"revolve_boss added no material; the revolved profile lies inside the source");
    receipt.set("reference_namespace",V::makeStr(nameSpace));receipt.set("axis",V::makeStr(axisName));receipt.set("angle_deg",V::makeNum(degrees));receipt.set("profile_area_mm2",V::makeNum(area));receipt.set("centroid_radius_mm",V::makeNum(radial.Magnitude()));
    receipt.set("tool_volume_mm3",V::makeNum(toolVolume));receipt.set("pappus_volume_mm3",V::makeNum(expected));receipt.set("material_change_mm3",V::makeNum(change));receipt.set("subtractive",V::makeBool(op=="revolve_cut"));return result;
}
TopoDS_Shape unify090b(const TopoDS_Shape& input,std::vector<Ref>& refs,V& receipt){
    ShapeUpgrade_UnifySameDomain unify(input,true,true,false);unify.AllowInternalEdges(false);unify.Build();
    const TopoDS_Shape result=unify.Shape();const auto& history=unify.History();if(result.IsNull()||history.IsNull())throw std::runtime_error("Same-domain unification returned no result");
    refs=propagated(refs,result,*history);requireOneSolid(result,"Unified result");
    const size_t facesBefore=uniqueCount090b(input,TopAbs_FACE),edgesBefore=uniqueCount090b(input,TopAbs_EDGE),facesAfter=uniqueCount090b(result,TopAbs_FACE),edgesAfter=uniqueCount090b(result,TopAbs_EDGE);
    if(facesAfter==facesBefore&&edgesAfter==edgesBefore)throw std::runtime_error("unify_faces found no faces sharing one surface and no edges sharing one curve to merge");
    requireVolume090b(properties(result),properties(input),"Unification changed the enclosed volume");
    receipt.set("faces_before",V::makeNum((double)facesBefore));receipt.set("faces_after",V::makeNum((double)facesAfter));receipt.set("edges_before",V::makeNum((double)edgesBefore));receipt.set("edges_after",V::makeNum((double)edgesAfter));receipt.set("geometry_changed",V::makeBool(false));return result;
}
TopoDS_Shape defeature090b(const TopoDS_Shape& input,const V& request,std::vector<Ref>& refs,V& receipt){
    const V& names=need(request,"faces");if(names.t!=V::Arr||names.arr.empty()||names.arr.size()>64)throw std::runtime_error("Defeature needs 1..64 named faces");
    BRepAlgoAPI_Defeaturing algorithm;algorithm.SetShape(input);algorithm.SetToFillHistory(true);algorithm.SetRunParallel(false);
    std::set<std::string> picked;std::vector<TopoDS_Shape> removed;V listed=V::makeArr();
    for(const auto& item:names.arr){if(item.t!=V::Str||!picked.insert(item.str).second)throw std::runtime_error("Invalid or repeated face name");const auto& ref=face031b(refs,item.str,"Defeature");algorithm.AddFaceToRemove(ref.shape);removed.push_back(ref.shape);listed.arr.push_back(item);}
    algorithm.Build();
    if(!algorithm.IsDone()||algorithm.HasErrors())throw std::runtime_error("Defeaturing cannot remove the selected faces: their neighbours cannot be extended to close the gap; nothing was removed");
    const TopoDS_Shape result=algorithm.Shape();for(const auto& face:removed)if(indexOf(result,face,TopAbs_FACE)>=0)throw std::runtime_error("Defeaturing kept a selected face");
    refs=propagated(refs,result,algorithm);requireOneSolid(result,"Defeatured result");
    const double before=properties(input),after=properties(result);
    receipt.set("removed_faces",listed);receipt.set("removed_faces_absent",V::makeBool(true));receipt.set("exact_expectation",V::makeStr("none; selected faces absent, B-rep valid, one solid, measured volume change"));receipt.set("faces_before",V::makeNum((double)uniqueCount090b(input,TopAbs_FACE)));receipt.set("faces_after",V::makeNum((double)uniqueCount090b(result,TopAbs_FACE)));receipt.set("material_change_mm3",V::makeNum(after-before));return result;
}
TopoDS_Shape fragments090b(const TopoDS_Shape& input,const V& request,std::vector<Ref>& refs,V& receipt){
    const TopoDS_Shape tool=readBrep(word(request,"tool_brep"));shapeReport(tool,true);auto toolRefs=inputRefs(request,"tool_brep","tool_topology",tool);
    const double a=properties(input),b=properties(tool),overlap=properties(common(input,tool));
    if(!(overlap>volumeTolerance090b(std::min(a,b))))throw std::runtime_error("Fragments needs overlapping solids; disjoint or touching inputs share no cell");
    TopTools_ListOfShape arguments;arguments.Append(input);arguments.Append(tool);
    BRepAlgoAPI_BuilderAlgo algorithm;algorithm.SetArguments(arguments);algorithm.SetRunParallel(false);algorithm.Build();
    if(!algorithm.IsDone()||algorithm.HasErrors())throw std::runtime_error("Exact general fuse failed without tolerance fallback");
    const auto pieces=shapes(algorithm.Shape(),TopAbs_SOLID);if(pieces.size()<2||pieces.size()>64)throw std::runtime_error("Fragments must yield 2..64 cells; observed "+std::to_string(pieces.size()));
    // Centroid x, then y, then z, then volume, each equal within a tolerance.
    std::vector<std::pair<std::array<double,4>,TopoDS_Shape>> ordered;for(const auto& piece:pieces)ordered.push_back({pieceOrder031b(piece),piece});
    const double tolerance=orderTolerance090b(algorithm.Shape());tolerantSort090b(ordered,[](const auto& item){return item.first;},{tolerance,tolerance,tolerance,volumeTolerance090b(std::min(a,b))});
    std::vector<TopoDS_Shape> cells;for(const auto& item:ordered)cells.push_back(item.second);
    double sum=0;V rows=V::makeArr();
    for(size_t i=0;i<cells.size();++i){shapeReport(cells[i],true);const auto& order=ordered[i].first;if(!(order[3]>1e-8))throw std::runtime_error("Fragments produced an empty cell");sum+=order[3];
        const double inInput=properties(common(cells[i],input)),inTool=properties(common(cells[i],tool));
        V row=V::makeObj();row.set("id",V::makeNum((double)i));row.set("volume_mm3",V::makeNum(order[3]));row.set("center_mm",vec(gp_XYZ(order[0],order[1],order[2])));row.set("in_input",V::makeBool(inInput>.5*order[3]));row.set("in_tool",V::makeBool(inTool>.5*order[3]));rows.arr.push_back(row);}
    requireVolume090b(sum,a+b-overlap,"Fragment cells do not conserve the union volume");
    const TopoDS_Shape result=compound(cells);refs=propagated(refs,result,algorithm);
    std::string nameSpace="tool";if(const V* supplied=request.find("tool_namespace")){if(supplied->t!=V::Str||supplied->str.empty()||supplied->str.size()>128)throw std::runtime_error("Invalid reference namespace");nameSpace=supplied->str;}
    for(auto& ref:propagated(toolRefs,result,algorithm)){ref.name=nameSpace+"."+ref.name;refs.push_back(ref);}
    receipt.set("cells",rows);receipt.set("cell_order",V::makeStr("volume centroid x, then y, then z (equal within "+std::to_string(tolerance)+" mm), then volume"));receipt.set("input_volume_mm3",V::makeNum(a));receipt.set("tool_volume_mm3",V::makeNum(b));receipt.set("overlap_volume_mm3",V::makeNum(overlap));receipt.set("cell_volume_sum_mm3",V::makeNum(sum));receipt.set("discarded_cells",V::makeNum(0));return result;
}
TopoDS_Shape gridPattern090b(const TopoDS_Shape& input,const V& request,std::vector<Ref>& refs,V& receipt){
    const int first=whole(request,"count",2,64),second=whole(request,"count2",2,64);if(first*second>64)throw std::runtime_error("Grid pattern is limited to 64 instances");
    const gp_Vec u(optional(request,"dx",0),optional(request,"dy",0),optional(request,"dz",0)),v(optional(request,"dx2",0),optional(request,"dy2",0),optional(request,"dz2",0));
    if(u.Magnitude()<=1e-9||v.Magnitude()<=1e-9)throw std::runtime_error("Grid pattern spacing vectors dx,dy,dz and dx2,dy2,dz2 must be nonzero");
    if(u.Crossed(v).Magnitude()<=1e-9*u.Magnitude()*v.Magnitude())throw std::runtime_error("Grid pattern directions must not be parallel; use linear_pattern for one direction");
    const bool fuseCopies=bit(request,"fuse",false);std::vector<TopoDS_Shape> copies;
    for(int j=0;j<second;++j)for(int i=0;i<first;++i){if(!i&&!j){copies.push_back(input);continue;}gp_Trsf step;step.SetTranslation(u*i+v*j);copies.push_back(transformed(input,step));}
    TopoDS_Shape result;const double each=properties(input),count=first*second;
    // Overlap of the seed with its neighbours along both directions and the diagonal.
    const double overlap=properties(common(input,copies[1]))+properties(common(input,copies[(size_t)first]))+properties(common(input,copies[(size_t)first+1]));
    if(!fuseCopies){result=compound(copies);requireVolume090b(properties(result),count*each,"Grid instances are not exact rigid copies");}
    else{result=copies.front();for(size_t i=1;i<copies.size();++i){BRepAlgoAPI_Fuse algorithm(result,copies[i]);if(!algorithm.IsDone()||algorithm.HasErrors())throw std::runtime_error("Grid pattern fuse failed; use fuse 0 to keep separate solids");refs=propagated(refs,algorithm.Shape(),algorithm);result=algorithm.Shape();}
        const double fused=properties(result);if(!(fused<=count*each+volumeTolerance090b(count*each))||!(fused>=each-volumeTolerance090b(each)))throw std::runtime_error("Fused grid volume lies outside [one instance, all instances]");receipt.set("fused_overlap_removed_mm3",V::makeNum(count*each-fused));}
    receipt.set("instances",V::makeNum(count));receipt.set("first_direction_mm",vec(u.XYZ()));receipt.set("second_direction_mm",vec(v.XYZ()));receipt.set("fused",V::makeBool(fuseCopies));receipt.set("instance_volume_mm3",V::makeNum(each));
    receipt.set("expected_total_volume_mm3",V::makeNum(count*each));receipt.set("neighbour_overlap_mm3",V::makeNum(overlap));receipt.set("instances_disjoint",V::makeBool(overlap<=volumeTolerance090b(each)));return result;
}
// Extruding a face along its normal equals moving it only when every face that
// shares an edge with it continues straight along that normal: a plane
// perpendicular to the face, or a cylinder/extrusion whose direction is the
// normal. An inclined or curved neighbour would have to be extended instead.
size_t requireStraightWalls090b(const TopoDS_Shape& input,const TopoDS_Face& face,const gp_Dir& normal,const std::vector<Ref>& refs){
    TopTools_IndexedDataMapOfShapeListOfShape owners;TopExp::MapShapesAndAncestors(input,TopAbs_EDGE,TopAbs_FACE,owners);size_t walls=0;
    for(const auto& edge:shapes(face,TopAbs_EDGE)){
        if(BRep_Tool::Degenerated(TopoDS::Edge(edge)))continue;const int index=owners.FindIndex(edge);if(!index)continue;
        for(TopTools_ListIteratorOfListOfShape it(owners.FindFromIndex(index));it.More();it.Next()){
            if(it.Value().IsSame(face))continue;BRepAdaptor_Surface neighbour(TopoDS::Face(it.Value()));bool straight=false;std::string kind="curved";
            if(neighbour.GetType()==GeomAbs_Plane){kind="plane";straight=std::abs(neighbour.Plane().Axis().Direction().Dot(normal))<=1e-9;}
            else if(neighbour.GetType()==GeomAbs_Cylinder){kind="cylinder";straight=std::abs(neighbour.Cylinder().Axis().Direction().Dot(normal))>=1-1e-12;}
            else if(neighbour.GetType()==GeomAbs_SurfaceOfExtrusion){kind="extrusion";straight=std::abs(neighbour.Direction().Dot(normal))>=1-1e-12;}
            if(!straight){std::string name="an unnamed face";for(const auto& ref:refs)if(ref.kind=="face"&&selectable(ref.status)&&ref.shape.IsSame(it.Value())&&ref.name.find("@ark.")==std::string::npos){name=ref.name;break;}
                throw std::runtime_error("push_pull moves a face only where every neighbouring face continues straight along its normal (perpendicular planes, or cylinders/extrusions along it); neighbour "+name+" is an inclined or curved "+kind+" that a true face move would have to extend");}
            ++walls;
        }
    }
    return walls;
}
TopoDS_Shape pushPull090b(const TopoDS_Shape& input,const V& request,std::vector<Ref>& refs,V& receipt){
    const std::string faceName=word(request,"face");const TopoDS_Face face=TopoDS::Face(face031b(refs,faceName,"Push/pull").shape);
    if(BRepAdaptor_Surface(face).GetType()!=GeomAbs_Plane)throw std::runtime_error("push_pull moves one exact planar face; use offset or draft for curved faces");
    const double distance=scalar(request,"distance");if(std::abs(distance)<=1e-6||std::abs(distance)>1e4)throw std::runtime_error("push_pull distance must be nonzero and within 10000 mm");
    const gp_Dir normal=faceNormal090b(face);const size_t walls=requireStraightWalls090b(input,face,normal,refs);receipt.set("straight_neighbour_faces_checked",V::makeNum((double)walls));
    const TopoDS_Face copy=TopoDS::Face(BRepBuilderAPI_Copy(face).Shape());
    BRepPrimAPI_MakePrism prism(copy,gp_Vec(normal)*distance);prism.Build();if(!prism.IsDone())throw std::runtime_error("push_pull prism failed");
    TopoDS_Shape tool=prism.Shape();if(properties(tool)<0)tool.Reverse();shapeReport(tool,true);
    const std::string base="push_pull";std::vector<Ref> toolRefs;add(toolRefs,base+".cap","face",prism.LastShape());
    TopTools_IndexedMapOfShape boundary;TopExp::MapShapes(copy,TopAbs_EDGE,boundary);for(int i=1;i<=boundary.Extent();++i){const auto& generated=prism.Generated(boundary(i));if(generated.Extent()==1)add(toolRefs,base+".side."+std::to_string(i-1),"face",generated.First());}
    const std::string nameSpace=namespace090b(refs,base);renamespace090b(toolRefs,base,nameSpace);
    const double area=properties(face,'a'),expected=area*std::abs(distance),before=properties(input);TopoDS_Shape result;
    if(distance>0){BRepAlgoAPI_Fuse algorithm(input,tool);if(!algorithm.IsDone()||algorithm.HasErrors())throw std::runtime_error("push_pull union failed without tolerance fallback");result=algorithm.Shape();refs=propagated(refs,result,algorithm);auto produced=propagated(toolRefs,result,algorithm);refs.insert(refs.end(),produced.begin(),produced.end());}
    else{BRepAlgoAPI_Cut algorithm(input,tool);if(!algorithm.IsDone()||algorithm.HasErrors())throw std::runtime_error("push_pull cut failed without tolerance fallback");result=algorithm.Shape();refs=propagated(refs,result,algorithm);auto produced=propagated(toolRefs,result,algorithm);refs.insert(refs.end(),produced.begin(),produced.end());}
    requireOneSolid(result,"push_pull result");const double after=properties(result),change=distance>0?after-before:before-after;
    if(std::abs(change-expected)>volumeTolerance090b(expected))throw std::runtime_error(distance>0?"push_pull prism overlaps existing material (added "+std::to_string(change)+" of "+std::to_string(expected)+" mm3); use union for an overlapping addition":"push_pull pocket leaves the material (removed "+std::to_string(change)+" of "+std::to_string(expected)+" mm3); use cut or split_plane for a through cut");
    receipt.set("reference_namespace",V::makeStr(nameSpace));receipt.set("face",V::makeStr(faceName));receipt.set("face_area_mm2",V::makeNum(area));receipt.set("distance_mm",V::makeNum(distance));receipt.set("outward_normal",vec(normal.XYZ()));receipt.set("material_change_mm3",V::makeNum(change));receipt.set("expected_change_mm3",V::makeNum(expected));receipt.set("coplanar_faces_merged",V::makeBool(false));return result;
}
TopoDS_Shape pipeCut090b(const TopoDS_Shape& input,const V& request,std::vector<Ref>& refs,V& receipt){
    const double radius=positive(request,"radius");const auto path=pipePath090b(readBrep(word(request,"tool_brep")));const TopoDS_Shape tool=pipeTool090b(path,radius,0,receipt);
    const std::string base="channel";std::vector<Ref> toolRefs;namePipe090b(tool,path,radius,0,base+".",toolRefs);
    const std::string nameSpace=namespace090b(refs,base);renamespace090b(toolRefs,base,nameSpace);
    const double before=properties(input);BRepAlgoAPI_Cut algorithm(input,tool);if(!algorithm.IsDone()||algorithm.HasErrors())throw std::runtime_error("Pipe channel cut failed without tolerance fallback");
    const TopoDS_Shape result=algorithm.Shape();refs=propagated(refs,result,algorithm);auto produced=propagated(toolRefs,result,algorithm);refs.insert(refs.end(),produced.begin(),produced.end());
    const size_t solids=shapes(result,TopAbs_SOLID).size();if(solids!=1)throw std::runtime_error("pipe_cut leaves "+std::to_string(solids)+" solids; the channel separates the source");
    const double removed=before-properties(result);if(removed<=volumeTolerance090b(before))throw std::runtime_error("pipe_cut removed no material; the path must run through the source");
    receipt.set("reference_namespace",V::makeStr(nameSpace));receipt.set("material_change_mm3",V::makeNum(removed));receipt.set("tool_volume_mm3",V::makeNum(properties(tool)));return result;
}

V modelingOp090bChecked(const V& request,ark::native_mesh_wire::Channels* channels);
// OCCT signals some invalid inputs with Standard_Failure; report them as the
// same explicit rejection as every other failed check.
V modelingOp090b(const V& request,ark::native_mesh_wire::Channels* channels){
    try{return modelingOp090bChecked(request,channels);}
    catch(const Standard_Failure& failure){const char* message=failure.GetMessageString();throw std::runtime_error(std::string("OCCT rejected the operation: ")+(message&&*message?message:"unnamed kernel failure"));}
}
V modelingOp090bChecked(const V& request,ark::native_mesh_wire::Channels* channels){
    const std::string op=word(request,"op");fields090b(request,op);std::vector<Ref> refs;TopoDS_Shape result;V receipt=V::makeObj();bool many=false;
    receipt.set("operation",V::makeStr(op));
    if(op=="wedge")result=wedge090b(request,refs,receipt);
    else if(op=="frustum")result=frustum090b(request,refs,receipt);
    else if(op=="polygon_prism")result=polygonPrism090b(request,refs,receipt);
    else if(op=="taper_extrude")result=taperExtrude090b(request,refs,receipt);
    else if(op=="cap_surface")result=capSurface090b(request,refs,receipt);
    else if(op=="pipe"){
        const double radius=positive(request,"radius"),inner=optional(request,"inner_radius",0);if(inner<0||inner>=radius)throw std::runtime_error("Pipe inner_radius must be in [0, radius)");
        const auto path=pipePath090b(readBrep(word(request,"input_brep")));result=pipeTool090b(path,radius,inner,receipt);namePipe090b(result,path,radius,inner,"",refs);
    }else{
        const TopoDS_Shape input=readBrep(word(request,"input_brep"));requireOnePositiveSolid(input);refs=inputRefs(request,"input_brep","input_topology",input);
        receipt.set("source_volume_mm3",V::makeNum(properties(input)));
        if(op=="scale")result=scale090b(input,request,refs,receipt);
        else if(op=="scale_xyz")result=scaleXyz090b(input,request,refs,receipt);
        else if(op=="revolve_cut"||op=="revolve_boss")result=revolveFeature090b(input,request,op,refs,receipt);
        else if(op=="unify_faces")result=unify090b(input,refs,receipt);
        else if(op=="defeature")result=defeature090b(input,request,refs,receipt);
        else if(op=="fragments"){result=fragments090b(input,request,refs,receipt);many=true;}
        else if(op=="grid_pattern"){result=gridPattern090b(input,request,refs,receipt);many=true;}
        else if(op=="push_pull")result=pushPull090b(input,request,refs,receipt);
        else if(op=="pipe_cut")result=pipeCut090b(input,request,refs,receipt);
        else throw std::runtime_error("Unknown 090B solid operation: "+op);
    }
    receipt.set("result_volume_mm3",V::makeNum(properties(result)));receipt.set("geometry_authority",V::makeStr("exact_brep"));receipt.set("boolean_tolerance_changed",V::makeBool(false));receipt.set("manufacturing_qualified",V::makeBool(false));
    V output=many?finishBodies(result,refs):finish(result,refs,channels),report=need(output,"report");report.set("modeling_090b",receipt);output.set("report",report);return output;
}
} // private 090B helpers
