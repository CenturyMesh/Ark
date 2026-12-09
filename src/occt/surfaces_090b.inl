// 090B (B.03): surface operations added in iteration 090B. Included at the end
// of surfacing.cpp's private namespace (after the 059C/068B/074B helpers).
// Inputs stay immutable; every result is checked against its exact source.
bool surfaceOp090B(const std::string& op){
    return op=="surface_interpolate"||op=="surface_to_bspline"||op=="surface_refine"||op=="surface_split";
}
TopoDS_Face selectedFace090B(const V& request,const char* label){
    const auto shape=readBrep(required(request,"input_brep").str);const auto faces=shapes(shape,TopAbs_FACE);
    if(faces.empty())throw std::runtime_error(std::string(label)+" input has no exact faces");
    if(request.find("reference")){const int index=semanticFaceIndexNative(request);if(index<0||(size_t)index>=faces.size())throw std::runtime_error(std::string(label)+" face is out of range");return TopoDS::Face(faces[(size_t)index]);}
    if(faces.size()!=1||!shapes(shape,TopAbs_SOLID).empty())throw std::runtime_error(std::string(label)+" needs one open face, or native.face naming one face of a multi-face body");
    return TopoDS::Face(faces.front());
}
V interpolateSurface090B(const V& request){
    sfKeys059(request,{"op","points"});
    const V& rows=required(request,"points");
    if(rows.t!=V::Arr||rows.arr.size()<4||rows.arr.size()>32||rows.arr.front().t!=V::Arr)throw std::runtime_error("Point-grid interpolation needs 4..32 rows of [x,y,z] points");
    const int nu=(int)rows.arr.size(),nv=(int)rows.arr.front().arr.size();if(nv<4||nv>32)throw std::runtime_error("Point-grid interpolation needs 4..32 points per row");
    NCollection_Array2<gp_Pnt> points(1,nu,1,nv);
    for(int i=1;i<=nu;++i){const V& row=rows.arr[(size_t)i-1];if(row.t!=V::Arr||(int)row.arr.size()!=nv)throw std::runtime_error("Point grid is ragged; every row needs the same number of points");
        for(int j=1;j<=nv;++j){points.SetValue(i,j,gp_Pnt(vector031B(row.arr[(size_t)j-1],"grid point").XYZ()));
            if(i>1&&points.Value(i,j).Distance(points.Value(i-1,j))<=kTolerance)throw std::runtime_error("Consecutive grid rows repeat a point");
            if(j>1&&points.Value(i,j).Distance(points.Value(i,j-1))<=kTolerance)throw std::runtime_error("A grid row repeats consecutive points");}}
    GeomAPI_PointsToBSplineSurface fit;fit.Interpolate(points);
    if(!fit.IsDone()||fit.Surface().IsNull())throw std::runtime_error("Exact cubic point-grid interpolation failed");
    const Handle(Geom_BSplineSurface) surface=fit.Surface();double deviation=0;
    for(int i=1;i<=nu;++i)for(int j=1;j<=nv;++j){GeomAPI_ProjectPointOnSurf projection(points.Value(i,j),surface);if(projection.NbPoints()<1)throw std::runtime_error("Interpolated surface lost a grid point");deviation=std::max(deviation,projection.LowerDistance());}
    if(!std::isfinite(deviation)||deviation>kTolerance)throw std::runtime_error("Interpolated surface misses its grid points by "+std::to_string(deviation)+" mm (limit 1e-6 mm)");
    BRepBuilderAPI_MakeFace face(surface,kTolerance);if(!face.IsDone())throw std::runtime_error("Interpolated surface face construction failed");
    sfNativeCheck059(face.Face(),"Interpolated surface");
    auto result=surfaceEditResult(face.Face(),"surface_interpolate"),report=required(result,"report");
    report.set("grid_rows",V::makeNum(nu));report.set("grid_columns",V::makeNum(nv));report.set("u_degree",V::makeNum(surface->UDegree()));report.set("v_degree",V::makeNum(surface->VDegree()));
    report.set("u_poles",V::makeNum(surface->NbUPoles()));report.set("v_poles",V::makeNum(surface->NbVPoles()));report.set("parametrization",V::makeStr("chord_length"));
    report.set("observed_max_point_deviation_mm",V::makeNum(deviation));report.set("point_deviation_bound_mm",V::makeNum(kTolerance));report.set("between_points_bound_verified",V::makeBool(false));
    result.set("report",report);return result;
}
V toBSpline090B(const V& request){
    sfKeys059(request,{"op","input_brep","topology","reference"});
    const TopoDS_Face face=selectedFace090B(request,"to_bspline");
    if(BRepAdaptor_Surface(face).GetType()==GeomAbs_BSplineSurface)throw std::runtime_error("Face is already an exact B-spline surface; nothing to convert");
    BRepBuilderAPI_NurbsConvert convert(face,true);if(!convert.IsDone())throw std::runtime_error("Exact NURBS conversion failed");
    const auto faces=shapes(convert.Shape(),TopAbs_FACE);if(faces.size()!=1)throw std::runtime_error("NURBS conversion changed the face count");
    const TopoDS_Face converted=TopoDS::Face(faces.front());BRepAdaptor_Surface result(converted);
    if(result.GetType()!=GeomAbs_BSplineSurface)throw std::runtime_error("NURBS conversion did not produce a B-spline face");
    shapeReport(converted,false);
    const double before=properties(face,'a'),after=properties(converted,'a');
    if(std::abs(after-before)>std::max(1e-6,before*1e-9))throw std::runtime_error("NURBS conversion changed the face area");
    double u1=0,u2=0,v1=0,v2=0;BRepTools::UVBounds(converted,u1,u2,v1,v2);const Handle(Geom_Surface) support=BRep_Tool::Surface(face);double deviation=0;unsigned samples=0;
    for(int i=0;i<=8;++i)for(int j=0;j<=8;++j){const gp_Pnt2d uv(u1+(u2-u1)*i/8.,v1+(v2-v1)*j/8.);BRepClass_FaceClassifier classifier(converted,uv,1e-7);if(classifier.State()==TopAbs_OUT)continue;
        GeomAPI_ProjectPointOnSurf projection(result.Value(uv.X(),uv.Y()),support);if(projection.NbPoints()<1)throw std::runtime_error("Converted surface point does not project to the source surface");deviation=std::max(deviation,projection.LowerDistance());++samples;}
    if(!samples||deviation>kTolerance)throw std::runtime_error("NURBS conversion deviates from the source surface by "+std::to_string(deviation)+" mm");
    auto output=surfaceEditResult(converted,"surface_to_bspline");auto report=required(output,"report");
    const auto spline=result.BSpline();report.set("source_surface_type",V::makeNum((double)BRepAdaptor_Surface(face).GetType()));report.set("u_degree",V::makeNum(spline->UDegree()));report.set("v_degree",V::makeNum(spline->VDegree()));report.set("u_poles",V::makeNum(spline->NbUPoles()));report.set("v_poles",V::makeNum(spline->NbVPoles()));report.set("rational",V::makeBool(spline->IsURational()||spline->IsVRational()));
    report.set("source_area_mm2",V::makeNum(before));report.set("area_conservation_checked",V::makeBool(true));report.set("deviation_samples",V::makeNum(samples));report.set("observed_max_deviation_mm",V::makeNum(deviation));report.set("conversion",V::makeStr("OCCT exact rational B-spline conversion"));
    if(request.find("reference"))report.set("source_face",required(request,"reference"));output.set("report",report);return output;
}
V refineSurface090B(const V& request){
    sfKeys059(request,{"op","input_brep","u_degree","v_degree","u_knots","v_knots"});
    const TopoDS_Face face=singleSurface031B(required(request,"input_brep"),"Refine input");
    const Handle(Geom_Surface) support=BRep_Tool::Surface(face);const Handle(Geom_BSplineSurface) source=Handle(Geom_BSplineSurface)::DownCast(support);
    if(source.IsNull())throw std::runtime_error("refine needs a B-spline face; convert it with surface_edit to_bspline first");
    if(source->IsUPeriodic()||source->IsVPeriodic())throw std::runtime_error("refine supports non-periodic B-spline faces");
    double U1=0,U2=0,V1=0,V2=0,u1=0,u2=0,v1=0,v2=0;source->Bounds(U1,U2,V1,V2);BRepTools::UVBounds(face,u1,u2,v1,v2);
    const double fullArea=[&]{BRepBuilderAPI_MakeFace full(support,U1,U2,V1,V2,kTolerance);if(!full.IsDone())throw std::runtime_error("Refine domain face failed");return properties(full.Face(),'a');}(),area=properties(face,'a');
    if(shapes(face,TopAbs_WIRE).size()!=1||std::abs(u1-U1)>1e-9||std::abs(u2-U2)>1e-9||std::abs(v1-V1)>1e-9||std::abs(v2-V2)>1e-9||std::abs(fullArea-area)>std::max(1e-6,area*1e-9))
        throw std::runtime_error("refine supports untrimmed B-spline faces that cover their whole surface domain; trimmed boundaries are kept exact by not reparameterizing them");
    const int uDegree=request.find("u_degree")?integer(required(request,"u_degree"),"u_degree",source->UDegree(),12):source->UDegree(),vDegree=request.find("v_degree")?integer(required(request,"v_degree"),"v_degree",source->VDegree(),12):source->VDegree();
    const int uKnots=request.find("u_knots")?integer(required(request,"u_knots"),"u_knots",0,32):0,vKnots=request.find("v_knots")?integer(required(request,"v_knots"),"v_knots",0,32):0;
    if(uDegree==source->UDegree()&&vDegree==source->VDegree()&&!uKnots&&!vKnots)throw std::runtime_error("refine needs a higher u_degree/v_degree or inserted u_knots/v_knots");
    Handle(Geom_BSplineSurface) refined=Handle(Geom_BSplineSurface)::DownCast(source->Copy());
    if(uDegree!=source->UDegree()||vDegree!=source->VDegree())refined->IncreaseDegree(uDegree,vDegree);
    auto existing=[](const Handle(Geom_BSplineSurface)& s,bool u,double t){const int n=u?s->NbUKnots():s->NbVKnots();for(int k=1;k<=n;++k)if(std::abs((u?s->UKnot(k):s->VKnot(k))-t)<=1e-9)return true;return false;};
    int insertedU=0,insertedV=0;
    for(int k=1;k<=uKnots;++k){const double t=U1+(U2-U1)*k/(uKnots+1.);if(existing(refined,true,t))continue;refined->InsertUKnot(t,1,1e-9,true);++insertedU;}
    for(int k=1;k<=vKnots;++k){const double t=V1+(V2-V1)*k/(vKnots+1.);if(existing(refined,false,t))continue;refined->InsertVKnot(t,1,1e-9,true);++insertedV;}
    if(refined->UDegree()==source->UDegree()&&refined->VDegree()==source->VDegree()&&!insertedU&&!insertedV)throw std::runtime_error("refine changed nothing: every requested uniform knot already exists; raise a degree or request a different knot count");
    double deviation=0;for(int i=0;i<=16;++i)for(int j=0;j<=16;++j){const double u=U1+(U2-U1)*i/16.,v=V1+(V2-V1)*j/16.;deviation=std::max(deviation,source->Value(u,v).Distance(refined->Value(u,v)));}
    if(!std::isfinite(deviation)||deviation>1e-8)throw std::runtime_error("Refinement moved the surface by "+std::to_string(deviation)+" mm; degree elevation and knot insertion must keep the geometry");
    BRepBuilderAPI_MakeFace maker(refined,U1,U2,V1,V2,kTolerance);if(!maker.IsDone())throw std::runtime_error("Refined face construction failed");
    TopoDS_Face refinedFace=maker.Face();if(face.Orientation()==TopAbs_REVERSED)refinedFace.Reverse();
    const double refinedArea=properties(refinedFace,'a');if(std::abs(refinedArea-area)>std::max(1e-6,area*1e-9))throw std::runtime_error("Refinement changed the face area");
    auto result=surfaceEditResult(refinedFace,"surface_refine"),report=required(result,"report");
    report.set("u_degree_before",V::makeNum(source->UDegree()));report.set("v_degree_before",V::makeNum(source->VDegree()));report.set("u_degree",V::makeNum(refined->UDegree()));report.set("v_degree",V::makeNum(refined->VDegree()));
    report.set("u_poles_before",V::makeNum(source->NbUPoles()));report.set("v_poles_before",V::makeNum(source->NbVPoles()));report.set("u_poles",V::makeNum(refined->NbUPoles()));report.set("v_poles",V::makeNum(refined->NbVPoles()));
    report.set("u_knots_inserted",V::makeNum(insertedU));report.set("v_knots_inserted",V::makeNum(insertedV));report.set("checkpoints",V::makeNum(289));report.set("observed_max_deviation_mm",V::makeNum(deviation));report.set("area_conservation_checked",V::makeBool(true));report.set("parametrization_preserved",V::makeBool(true));
    result.set("report",report);return result;
}
V splitSurface090B(const V& request){
    sfKeys059(request,{"op","input_brep","tool_brep","tool_kind"});
    const auto source=singleSurface031B(required(request,"input_brep"),"Split input");
    const auto body=sfDecode059(request,"tool_brep");const auto kind=sfWord059(request,"tool_kind");TopoDS_Shape tool;
    // Judge the tool by its contents: boolean results arrive as compounds and
    // sewn shells or earlier split results carry several faces.
    if(kind=="surface"){const auto faces=shapes(body,TopAbs_FACE);if(!shapes(body,TopAbs_SOLID).empty()||faces.empty()||faces.size()>128)throw std::runtime_error("Surface splitter requires 1..128 exact faces (a face, a shell or a set of faces) and no solid");tool=body;}
    else if(kind=="solid"){const auto solids=shapes(body,TopAbs_SOLID);if(solids.size()!=1)throw std::runtime_error("Solid splitter requires exactly one positive-volume solid; observed "+std::to_string(solids.size()));requireOnePositiveSolid(solids.front());if(shapes(body,TopAbs_FACE).size()!=shapes(solids.front(),TopAbs_FACE).size())throw std::runtime_error("Solid splitter carries faces outside its solid");tool=solids.front();}
    else if(kind=="curve"){const auto wires=shapes(body,TopAbs_WIRE);if(wires.size()!=1||!shapes(body,TopAbs_FACE).empty()||shapes(wires.front(),TopAbs_EDGE).empty()||shapes(wires.front(),TopAbs_EDGE).size()>128||shapes(body,TopAbs_EDGE).size()!=shapes(wires.front(),TopAbs_EDGE).size())throw std::runtime_error("Curve splitter requires one exact connected wire with 1..128 edges");tool=wires.front();}
    else throw std::runtime_error("tool_kind must be surface, solid or curve");
    sfNativeCheck059(source,"Split source");sfNativeCheck059(tool,"Splitter");
    NCollection_List<TopoDS_Shape> arguments,tools;arguments.Append(source);tools.Append(tool);
    BRepAlgoAPI_Splitter split;split.SetArguments(arguments);split.SetTools(tools);split.SetNonDestructive(true);split.Build();
    if(!split.IsDone()||split.HasErrors())throw std::runtime_error("Exact surface split failed");
    auto pieces=shapes(split.Shape(),TopAbs_FACE);
    if(pieces.size()<2||pieces.size()>64)throw std::runtime_error("Splitter must divide the surface into 2..64 exact regions; project a curve onto the surface or extend the splitter explicitly");
    struct Region{TopoDS_Shape face;double area;gp_Pnt center;};std::vector<Region> regions;double total=0;
    for(const auto& piece:pieces){shapeReport(piece,false);GProp_GProps props;BRepGProp::SurfaceProperties(piece,props);const double area=properties(piece,'a');if(!std::isfinite(area)||area<=1e-8)throw std::runtime_error("Surface split produced an empty/degenerate region");total+=area;regions.push_back({piece,area,props.CentreOfMass()});}
    const double original=properties(source,'a');if(std::abs(total-original)>std::max(1e-6,original*1e-8))throw std::runtime_error("Surface split failed complete area conservation");
    // Centroid x, then y, then z, then area; values equal within the tolerance
    // fall through, so rounding cannot swap region names after an edit.
    const auto box=bounds(source);const double tolerance=std::max(1e-6,1e-9*std::sqrt((box[3]-box[0])*(box[3]-box[0])+(box[4]-box[1])*(box[4]-box[1])+(box[5]-box[2])*(box[5]-box[2]))),areaTolerance=std::max(1e-6,original*1e-9);
    auto before=[&](const Region& a,const Region& b){const double x[4]{a.center.X(),a.center.Y(),a.center.Z(),a.area},y[4]{b.center.X(),b.center.Y(),b.center.Z(),b.area};for(int i=0;i<4;++i)if(std::abs(x[i]-y[i])>(i<3?tolerance:areaTolerance))return x[i]<y[i];return false;};
    for(size_t i=1;i<regions.size();++i)for(size_t j=i;j>0&&before(regions[j],regions[j-1]);--j)std::swap(regions[j],regions[j-1]);
    std::vector<TopoDS_Shape> ordered;V rows=V::makeArr();for(size_t i=0;i<regions.size();++i){ordered.push_back(regions[i].face);V row=V::makeObj();row.set("region",V::makeNum((double)i));row.set("name",V::makeStr("region."+std::to_string(i)));row.set("area_mm2",V::makeNum(regions[i].area));row.set("center_mm",vec(regions[i].center.XYZ()));rows.arr.push_back(row);}
    const TopoDS_Shape result=compound(ordered);sfNativeCheck059(result,"Split result");
    V output=tag(shapeResult(result,false),"surface_split"),topology=V::makeObj(),references=V::makeArr();
    topology.set("brep_sha256",V::makeStr(sha256(base64Decode(required(output,"brep_base64").str))));const auto faces=shapes(result,TopAbs_FACE);
    for(size_t i=0;i<ordered.size();++i){int index=-1;for(size_t k=0;k<faces.size();++k)if(faces[k].IsSame(ordered[i])){index=(int)k;break;}if(index<0)throw std::runtime_error("Split region lost its exact face");
        V row=V::makeObj(),indices=V::makeArr();row.set("name",V::makeStr("region."+std::to_string(i)));row.set("kind",V::makeStr("face"));row.set("status",V::makeStr("bound"));indices.arr.push_back(V::makeNum(index));row.set("indices",indices);references.arr.push_back(row);}
    topology.set("references",references);output.set("topology",topology);
    auto report=required(output,"report");report.set("tool_kind",V::makeStr(kind));report.set("source_brep_sha256",V::makeStr(sfDigest059(request,"input_brep")));report.set("tool_brep_sha256",V::makeStr(sfDigest059(request,"tool_brep")));
    report.set("regions",rows);report.set("region_order",V::makeStr("area centroid x, then y, then z (equal within "+std::to_string(tolerance)+" mm), then area"));report.set("original_area_mm2",V::makeNum(original));report.set("region_area_sum_mm2",V::makeNum(total));report.set("area_conservation_checked",V::makeBool(true));report.set("discarded_regions",V::makeNum(0));
    output.set("report",report);return output;
}
V modelSurface090B(const V& request){
    const auto op=required(request,"op").str;
    if(op=="surface_interpolate")return interpolateSurface090B(request);
    if(op=="surface_to_bspline")return toBSpline090B(request);
    if(op=="surface_refine")return refineSurface090B(request);
    if(op=="surface_split")return splitSurface090B(request);
    throw std::runtime_error("Unknown 090B surface operation: "+op);
}
