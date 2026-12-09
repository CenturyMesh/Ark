// 090B (B.03): curve operations derived from exact bodies, added in iteration
// 090B. Included at the end of curves.cpp's private namespace. Each result is
// one connected exact wire; sources stay immutable and every derived curve is
// checked against the geometry it claims to lie on.
bool curveOp090B(const std::string& op){
    return op=="curve_iso"||op=="curve_edges"||op=="curve_boundary"||op=="curve_intersect"||op=="curve_project_normal"||op=="curve_offset";
}
void curveKeys090B(const V& request,std::initializer_list<const char*> keys){
    std::set<std::string> allowed;for(const char* key:keys)allowed.insert(key);
    for(const auto& field:request.obj)if(!allowed.count(field.first))throw std::runtime_error("Unknown curve field: "+field.first);
}
TopoDS_Shape body090B(const V& request,const char* key){const V& encoded=need(request,key);if(encoded.t!=V::Str||encoded.str.empty())throw std::runtime_error(std::string(key)+" requires an exact B-rep");return readBrep(encoded.str);}
TopoDS_Wire sourceWire090B(const TopoDS_Shape& shape,const char* label){
    const auto wires=shapes(shape,TopAbs_WIRE);if(wires.size()!=1||!shapes(shape,TopAbs_FACE).empty())throw std::runtime_error(std::string(label)+" must be one exact curve wire");return TopoDS::Wire(wires.front());
}
TopoDS_Wire oneWire090B(const std::vector<TopoDS_Shape>& edges,const char* failure){
    Handle(TopTools_HSequenceOfShape) sequence=new TopTools_HSequenceOfShape;for(const auto& edge:edges)sequence->Append(edge);
    const auto wires=ShapeAnalysis_FreeBounds::ConnectEdgesToWires(sequence,1e-7,true);
    if(wires.IsNull()||wires->Length()!=1)throw std::runtime_error(std::string(failure)+"; observed "+std::to_string(wires.IsNull()?0:wires->Length())+" separate chains");
    return TopoDS::Wire(wires->Value(1));
}
double length090B(const TopoDS_Shape& wire){double length=0;for(const auto& edge:shapes(wire,TopAbs_EDGE)){BRepAdaptor_Curve curve(TopoDS::Edge(edge));length+=GCPnts_AbscissaPoint::Length(curve,1e-8);}return length;}
// Largest distance from 17 native samples per edge to the target body, and the
// largest tolerance the kernel itself recorded on those edges.
std::pair<double,double> deviation090B(const TopoDS_Shape& wire,const TopoDS_Shape& target,unsigned& samples){
    double distance=0,tolerance=0;
    for(const auto& item:shapes(wire,TopAbs_EDGE)){const auto edge=TopoDS::Edge(item);if(BRep_Tool::Degenerated(edge))continue;tolerance=std::max(tolerance,BRep_Tool::Tolerance(edge));BRepAdaptor_Curve curve(edge);
        for(int i=0;i<=16;++i){const gp_Pnt p=curve.Value(curve.FirstParameter()+(curve.LastParameter()-curve.FirstParameter())*i/16.);BRepExtrema_DistShapeShape measure(BRepBuilderAPI_MakeVertex(p).Vertex(),target);measure.Perform();if(!measure.IsDone())throw std::runtime_error("Derived curve distance check failed");distance=std::max(distance,measure.Value());++samples;}}
    return {distance,tolerance};
}
V isoCurve090B(const V& request){
    curveKeys090B(request,{"op","input_brep","topology","reference","direction","fraction"});
    const auto shape=body090B(request,"input_brep");const auto faces=shapes(shape,TopAbs_FACE);if(faces.empty())throw std::runtime_error("Iso curve source has no exact faces");
    size_t index=0;if(request.find("reference"))index=(size_t)semanticFaceIndexNative(request);else if(faces.size()!=1)throw std::runtime_error("Iso curve needs native.face on a multi-face body");
    if(index>=faces.size())throw std::runtime_error("Iso curve face is out of range");const TopoDS_Face face=TopoDS::Face(faces[index]);
    const V& directionValue=need(request,"direction");if(directionValue.t!=V::Str||(directionValue.str!="u"&&directionValue.str!="v"))throw std::runtime_error("Iso curve direction must be u or v");const bool alongU=directionValue.str=="u";
    const double fraction=num(need(request,"fraction"),"fraction");if(fraction<0||fraction>1)throw std::runtime_error("Iso curve fraction must be in [0, 1]");
    double u1=0,u2=0,v1=0,v2=0;BRepTools::UVBounds(face,u1,u2,v1,v2);const Handle(Geom_Surface) surface=BRep_Tool::Surface(face);
    const double parameter=alongU?u1+(u2-u1)*fraction:v1+(v2-v1)*fraction,a=alongU?v1:u1,b=alongU?v2:u2;
    const Handle(Geom_Curve) iso=alongU?surface->UIso(parameter):surface->VIso(parameter);if(iso.IsNull()||!(b>a))throw std::runtime_error("Iso curve is undefined on this face");
    for(int i=0;i<=64;++i){const double t=a+(b-a)*i/64.;const gp_Pnt2d uv=alongU?gp_Pnt2d(parameter,t):gp_Pnt2d(t,parameter);BRepClass_FaceClassifier classifier(face,uv,1e-7);
        if(classifier.State()!=TopAbs_IN&&classifier.State()!=TopAbs_ON)throw std::runtime_error("Iso curve leaves the trimmed face at a checked station; choose another fraction or untrim the face");}
    BRepBuilderAPI_MakeEdge edge(iso,a,b);if(!edge.IsDone())throw std::runtime_error("Iso curve edge failed");BRepBuilderAPI_MakeWire wire(edge.Edge());if(!wire.IsDone())throw std::runtime_error("Iso curve wire failed");
    if(length090B(wire.Wire())<=1e-6)throw std::runtime_error("Iso curve is degenerate at this parameter (a surface pole)");
    V result=curveResult(wire.Wire()),report=*result.find("report");report.set("operation",V::makeStr("iso_curve"));report.set("iso_direction",V::makeStr(directionValue.str));report.set("iso_parameter",V::makeNum(parameter));report.set("fraction",V::makeNum(fraction));report.set("face_index",V::makeNum((double)index));
    V domain=V::makeArr();for(double x:{u1,u2,v1,v2})domain.arr.push_back(V::makeNum(x));report.set("face_uv_bounds",domain);report.set("face_containment_checkpoints",V::makeNum(65));report.set("curve_authority",V::makeStr("native_surface_isoparametric_curve"));
    result.set("report",report);return result;
}
V edgeCurve090B(const V& request){
    curveKeys090B(request,{"op","input_brep","topology","edges"});
    const auto shape=body090B(request,"input_brep");const V indices=semanticEdgeIndicesNative090B(request);const auto edges=shapes(shape,TopAbs_EDGE);std::vector<TopoDS_Shape> chosen;
    for(const auto& index:indices.arr){const auto i=(size_t)index.num;if(i>=edges.size())throw std::runtime_error("Edge index is out of range");if(BRep_Tool::Degenerated(TopoDS::Edge(edges[i])))throw std::runtime_error("A degenerate edge has no curve");chosen.push_back(edges[i]);}
    const TopoDS_Wire wire=oneWire090B(chosen,"Selected edges must form one connected chain");if(shapes(wire,TopAbs_EDGE).size()!=chosen.size())throw std::runtime_error("Selected edges did not all join the chain");
    V result=curveResult(wire),report=*result.find("report");report.set("operation",V::makeStr("edge_curve"));report.set("source_edges",need(request,"edges"));report.set("closed",V::makeBool(BRep_Tool::IsClosed(wire)));report.set("curve_authority",V::makeStr("exact_source_brep_edges"));
    result.set("report",report);return result;
}
V boundaryCurve090B(const V& request){
    curveKeys090B(request,{"op","input_brep","topology","loop"});
    const auto shape=body090B(request,"input_brep");if(!shapes(shape,TopAbs_SOLID).empty()||shapes(shape,TopAbs_FACE).empty())throw std::runtime_error("Boundary curve needs an open surface body, not a solid");
    TopTools_IndexedDataMapOfShapeListOfShape owners;TopExp::MapShapesAndAncestors(shape,TopAbs_EDGE,TopAbs_FACE,owners);std::vector<TopoDS_Shape> freeEdges;
    for(int i=1;i<=owners.Extent();++i){const auto edge=TopoDS::Edge(owners.FindKey(i));if(BRep_Tool::Degenerated(edge))continue;std::vector<TopoDS_Shape> faces;
        for(TopTools_ListIteratorOfListOfShape it(owners.FindFromIndex(i));it.More();it.Next())if(std::none_of(faces.begin(),faces.end(),[&](const TopoDS_Shape& f){return f.IsSame(it.Value());}))faces.push_back(it.Value());
        if(faces.size()==1&&!BRep_Tool::IsClosed(edge,TopoDS::Face(faces.front())))freeEdges.push_back(edge);}
    if(freeEdges.empty())throw std::runtime_error("The surface has no free boundary");
    Handle(TopTools_HSequenceOfShape) sequence=new TopTools_HSequenceOfShape;for(const auto& edge:freeEdges)sequence->Append(edge);
    const auto wires=ShapeAnalysis_FreeBounds::ConnectEdgesToWires(sequence,1e-7,true);if(wires.IsNull()||wires->IsEmpty())throw std::runtime_error("Free boundary edges did not form chains");
    // Longest first; equal lengths (within tolerance) by the loop's length
    // centroid x, then y, then z, so equal rims keep their index after edits.
    struct Loop{double first;TopoDS_Wire second;gp_Pnt center;};std::vector<Loop> loops;
    for(int i=1;i<=wires->Length();++i){const auto wire=TopoDS::Wire(wires->Value(i));GProp_GProps props;BRepGProp::LinearProperties(wire,props);loops.push_back({length090B(wire),wire,props.CentreOfMass()});}
    const auto box=bounds(shape);const double tolerance=std::max(1e-6,1e-9*std::sqrt((box[3]-box[0])*(box[3]-box[0])+(box[4]-box[1])*(box[4]-box[1])+(box[5]-box[2])*(box[5]-box[2])));
    auto before=[&](const Loop& a,const Loop& b){const double x[4]{-a.first,a.center.X(),a.center.Y(),a.center.Z()},y[4]{-b.first,b.center.X(),b.center.Y(),b.center.Z()};for(int i=0;i<4;++i)if(std::abs(x[i]-y[i])>tolerance)return x[i]<y[i];return false;};
    for(size_t i=1;i<loops.size();++i)for(size_t j=i;j>0&&before(loops[j],loops[j-1]);--j)std::swap(loops[j],loops[j-1]);
    V lengths=V::makeArr();for(const auto& loop:loops)lengths.arr.push_back(V::makeNum(loop.first));
    size_t pick=0;
    if(const V* loop=request.find("loop")){const double value=num(*loop,"loop");if(value<0||value!=std::floor(value)||value>=(double)loops.size())throw std::runtime_error("Boundary loop must be an integer in 0.."+std::to_string(loops.size()-1));pick=(size_t)value;}
    else if(loops.size()!=1)throw std::runtime_error("The surface has "+std::to_string(loops.size())+" boundary chains (lengths "+lengths.dump()+" mm, longest first, equal lengths by centroid x, y, z); choose native.loop");
    V result=curveResult(loops[pick].second),report=*result.find("report");report.set("operation",V::makeStr("boundary_curve"));report.set("loop",V::makeNum((double)pick));report.set("loop_count",V::makeNum((double)loops.size()));report.set("loop_lengths_mm",lengths);report.set("loop_order",V::makeStr("decreasing length, then length centroid x, y, z (equal within "+std::to_string(tolerance)+" mm)"));report.set("closed",V::makeBool(BRep_Tool::IsClosed(loops[pick].second)));report.set("curve_authority",V::makeStr("exact_free_boundary_edges"));
    result.set("report",report);return result;
}
V intersectCurve090B(const V& request){
    curveKeys090B(request,{"op","input_brep","target_brep"});
    const auto a=body090B(request,"input_brep"),b=body090B(request,"target_brep");if(shapes(a,TopAbs_FACE).empty()||shapes(b,TopAbs_FACE).empty())throw std::runtime_error("Intersection curve needs two surface or solid bodies");
    BRepAlgoAPI_Section section(a,b,false);section.Approximation(true);section.ComputePCurveOn1(false);section.ComputePCurveOn2(false);section.Build();
    if(!section.IsDone()||section.HasErrors())throw std::runtime_error("Exact body intersection failed");
    TopTools_IndexedMapOfShape unique;TopExp::MapShapes(section.Shape(),TopAbs_EDGE,unique);if(unique.Extent()==0)throw std::runtime_error("The bodies do not intersect along a curve");if(unique.Extent()>256)throw std::runtime_error("Intersection exceeds 256 edges");
    std::vector<TopoDS_Shape> edges;for(int i=1;i<=unique.Extent();++i)edges.push_back(unique(i));
    const TopoDS_Wire wire=oneWire090B(edges,"The intersection must be one connected curve; trim one input so that exactly one chain remains");
    unsigned samples=0;const auto onA=deviation090B(wire,a,samples),onB=deviation090B(wire,b,samples);const double observed=std::max(onA.first,onB.first),bound=std::max(1e-6,std::max(onA.second,onB.second));
    if(observed>bound)throw std::runtime_error("Intersection curve leaves its bodies by "+std::to_string(observed)+" mm, beyond its recorded edge tolerance "+std::to_string(bound)+" mm");
    V result=curveResult(wire),report=*result.find("report");report.set("operation",V::makeStr("intersect"));report.set("edges",V::makeNum((double)edges.size()));report.set("closed",V::makeBool(BRep_Tool::IsClosed(wire)));report.set("observed_max_distance_mm",V::makeNum(observed));report.set("edge_tolerance_bound_mm",V::makeNum(bound));report.set("distance_samples",V::makeNum(samples));report.set("curve_authority",V::makeStr("occt_section_curves"));
    result.set("report",report);return result;
}
V projectNormal090B(const V& request){
    curveKeys090B(request,{"op","input_brep","target_brep"});
    const TopoDS_Wire source=sourceWire090B(body090B(request,"input_brep"),"Normal projection source");const TopoDS_Shape target=body090B(request,"target_brep");if(shapes(target,TopAbs_FACE).empty())throw std::runtime_error("Normal projection target needs exact faces");
    // SetLimit(true) trims the projection at the face boundary. A source that
    // runs off the target would come back shorter without notice, so every
    // sampled source point must have a normal foot inside a target face first.
    const auto targetFaces=shapes(target,TopAbs_FACE);unsigned footSamples=0;
    // Extrema may also report a nearest point on the surface boundary; only an
    // orthogonal foot (offset vector normal to both surface derivatives) counts.
    auto footInside=[&](const gp_Pnt& p){for(const auto& item:targetFaces){const auto face=TopoDS::Face(item);const Handle(Geom_Surface) surface=BRep_Tool::Surface(face);GeomAPI_ProjectPointOnSurf feet(p,surface);
            for(int i=1;i<=feet.NbPoints();++i){double u=0,v=0;feet.Parameters(i,u,v);gp_Pnt foot;gp_Vec du,dv;surface->D1(u,v,foot,du,dv);const gp_Vec offset(foot,p);
                const bool orthogonal=offset.Magnitude()<=1e-7||(du.Magnitude()>1e-12&&dv.Magnitude()>1e-12&&std::abs(offset.Dot(du))<=1e-7*offset.Magnitude()*du.Magnitude()&&std::abs(offset.Dot(dv))<=1e-7*offset.Magnitude()*dv.Magnitude());
                if(!orthogonal)continue;BRepClass_FaceClassifier classifier(face,gp_Pnt2d(u,v),1e-7);if(classifier.State()==TopAbs_IN||classifier.State()==TopAbs_ON)return true;}}
        return false;};
    for(BRepTools_WireExplorer walk(source);walk.More();walk.Next()){BRepAdaptor_Curve curve(walk.Current());
        for(int i=0;i<=32;++i){const gp_Pnt p=curve.Value(curve.FirstParameter()+(curve.LastParameter()-curve.FirstParameter())*i/32.);++footSamples;
            if(!footInside(p))throw std::runtime_error("Normal projection would be trimmed: the source curve runs off the target surface (sample at ["+std::to_string(p.X())+", "+std::to_string(p.Y())+", "+std::to_string(p.Z())+"] has no surface-normal foot on it); use a larger target surface or a shorter source curve");}}
    BRepOffsetAPI_NormalProjection projection(target);projection.Add(source);projection.SetParams(1e-6,std::pow(1e-6,2./3.),GeomAbs_C1,14,64);projection.Compute3d(true);projection.SetLimit(true);projection.Build();
    if(!projection.IsDone())throw std::runtime_error("Normal projection failed");
    NCollection_List<TopoDS_Shape> wires;if(!projection.BuildWire(wires)||wires.Extent()!=1)throw std::runtime_error("Normal projection must give one connected wire; it falls off the target or splits, so choose a smaller source curve or a larger target surface");
    const TopoDS_Wire wire=TopoDS::Wire(wires.First());unsigned samples=0;const auto onTarget=deviation090B(wire,target,samples);const double bound=std::max(1e-6,onTarget.second);
    if(onTarget.first>bound)throw std::runtime_error("Projected curve leaves the target by "+std::to_string(onTarget.first)+" mm, beyond its recorded edge tolerance "+std::to_string(bound)+" mm");
    V result=curveResult(wire),report=*result.find("report");report.set("operation",V::makeStr("project_normal"));report.set("projection_mode",V::makeStr("surface_normal"));report.set("source_length_mm",V::makeNum(length090B(source)));report.set("observed_max_distance_mm",V::makeNum(onTarget.first));report.set("edge_tolerance_bound_mm",V::makeNum(bound));report.set("distance_samples",V::makeNum(samples));report.set("approximation_tolerance_mm",V::makeNum(1e-6));report.set("source_foot_samples_inside_target",V::makeNum(footSamples));
    result.set("report",report);return result;
}
V offsetCurve090B(const V& request){
    curveKeys090B(request,{"op","input_brep","distance","join"});
    const auto source=sourceWire090B(body090B(request,"input_brep"),"Offset source");const double distance=num(need(request,"distance"),"distance");if(std::abs(distance)<=1e-6||std::abs(distance)>1e4)throw std::runtime_error("Offset distance must be nonzero and within 10000 mm");
    std::string join="arc";if(const V* authored=request.find("join")){if(authored->t!=V::Str||(authored->str!="arc"&&authored->str!="intersection"))throw std::runtime_error("Offset join must be arc or intersection");join=authored->str;}
    BRepLib_FindSurface plane(source,1e-7,true);if(!plane.Found())throw std::runtime_error("Offset curve needs a planar curve; a single straight segment defines no offset plane");
    const bool closed=BRep_Tool::IsClosed(source);BRepOffsetAPI_MakeOffset maker(source,join=="arc"?GeomAbs_Arc:GeomAbs_Intersection,!closed);maker.Perform(distance);
    if(!maker.IsDone()||maker.Shape().IsNull())throw std::runtime_error("Planar curve offset failed");
    const auto wires=shapes(maker.Shape(),TopAbs_WIRE);if(wires.size()!=1)throw std::runtime_error("Offset produced "+std::to_string(wires.size())+" separate curves; reduce the distance");
    TopoDS_Wire wire=TopoDS::Wire(wires.front());BRepLib::BuildCurves3d(wire);
    // Every offset edge, including arc joins, has its midpoint at |distance|.
    double worst=0;for(const auto& item:shapes(wire,TopAbs_EDGE)){BRepAdaptor_Curve curve(TopoDS::Edge(item));const gp_Pnt mid=curve.Value((curve.FirstParameter()+curve.LastParameter())*.5);BRepExtrema_DistShapeShape measure(BRepBuilderAPI_MakeVertex(mid).Vertex(),source);measure.Perform();if(!measure.IsDone())throw std::runtime_error("Offset distance check failed");worst=std::max(worst,std::abs(measure.Value()-std::abs(distance)));}
    if(worst>1e-6)throw std::runtime_error("Offset curve misses its distance by "+std::to_string(worst)+" mm at an edge midpoint");
    // The side is measured on the result, never inferred from the sign: the
    // plane OCCT finds may face either way. Reference normal: the plane normal
    // turned towards +Z (towards +Y in a vertical plane, else +X).
    const auto support=Handle(Geom_Plane)::DownCast(plane.Surface());if(support.IsNull())throw std::runtime_error("Offset plane is not an exact plane");
    gp_Dir normal=support->Axis().Direction().Transformed(plane.Location().Transformation());
    if(normal.Z()<-1e-12||(std::abs(normal.Z())<=1e-12&&(normal.Y()<-1e-12||(std::abs(normal.Y())<=1e-12&&normal.X()<0))))normal.Reverse();
    std::string side;
    if(closed){auto area=[](const TopoDS_Wire& loop){BRepBuilderAPI_MakeFace face(loop,true);if(!face.IsDone())throw std::runtime_error("Closed offset does not bound a planar face");return properties(face.Face(),'a');};side=area(wire)>area(source)?"outside":"inside";}
    else{
        TopoDS_Edge longest;double longestLength=0;for(const auto& item:shapes(wire,TopAbs_EDGE)){BRepAdaptor_Curve curve(TopoDS::Edge(item));const double l=GCPnts_AbscissaPoint::Length(curve,1e-8);if(l>longestLength){longestLength=l;longest=TopoDS::Edge(item);}}
        BRepAdaptor_Curve probe(longest);const gp_Pnt mid=probe.Value((probe.FirstParameter()+probe.LastParameter())*.5);double best=1e300;gp_Vec across,tangent;
        for(BRepTools_WireExplorer walk(source);walk.More();walk.Next()){
            BRepExtrema_DistShapeShape measure(BRepBuilderAPI_MakeVertex(mid).Vertex(),walk.Current());measure.Perform();if(!measure.IsDone()||measure.NbSolution()<1||measure.Value()>=best)continue;
            if(measure.SupportTypeShape2(1)!=BRepExtrema_IsOnEdge)continue;double parameter=0;measure.ParOnEdgeS2(1,parameter);BRepAdaptor_Curve curve(walk.Current());gp_Pnt foot;gp_Vec d1;curve.D1(parameter,foot,d1);
            if(walk.Current().Orientation()==TopAbs_REVERSED)d1.Reverse();if(d1.Magnitude()<=1e-12)continue;best=measure.Value();across=gp_Vec(foot,mid);tangent=d1;
        }
        if(best>=1e299)throw std::runtime_error("Offset side could not be measured on the source curve");
        side=across.Dot(gp_Vec(normal).Crossed(tangent))>0?"left_of_travel":"right_of_travel";
    }
    V result=curveResult(wire),report=*result.find("report");report.set("operation",V::makeStr("offset_curve"));report.set("distance_mm",V::makeNum(distance));report.set("join",V::makeStr(join));report.set("source_closed",V::makeBool(closed));report.set("side",V::makeStr(side));
    report.set("side_reference_normal",vec(normal.XYZ()));report.set("side_authority",V::makeStr(closed?"measured_enclosed_area":"measured_offset_vector_against_source_travel"));report.set("observed_max_midpoint_distance_error_mm",V::makeNum(worst));report.set("source_length_mm",V::makeNum(length090B(source)));
    result.set("report",report);return result;
}
V modelCurve090B(const V& request){
    const std::string op=need(request,"op").str;
    if(op=="curve_iso")return isoCurve090B(request);
    if(op=="curve_edges")return edgeCurve090B(request);
    if(op=="curve_boundary")return boundaryCurve090B(request);
    if(op=="curve_intersect")return intersectCurve090B(request);
    if(op=="curve_project_normal")return projectNormal090B(request);
    if(op=="curve_offset")return offsetCurve090B(request);
    throw std::runtime_error("Unknown 090B curve operation: "+op);
}
