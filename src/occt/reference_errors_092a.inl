// 092A: a rejected reference names what the current body does offer, so the
// next attempt needs no separate discovery call. The list is bounded.
std::string availableReferences092(const std::vector<Ref>& refs,const std::string& kind){
    std::string names;size_t listed=0,more=0,generic=0;
    for(const auto& ref:refs){if(ref.kind!=kind||!selectable(ref.status))continue;
        if(ref.name.find("@ark.")!=std::string::npos){++generic;continue;}
        if(listed==24||names.size()>480){++more;continue;}names+=(listed++?", ":"")+ref.name;}
    std::string out="; available "+kind+" names: "+(names.empty()?std::string("none"):names);
    if(more)out+=" and "+std::to_string(more)+" more";
    if(generic)out+="; "+std::to_string(generic)+" unnamed "+kind+"s have current handles in reference_inspect";
    return out;
}
[[noreturn]] void unknownReference092(const std::vector<Ref>& refs,const std::string& kind,const std::string& name){
    throw std::runtime_error("Unknown semantic "+kind+" name \""+name+"\""+availableReferences092(refs,kind));
}
[[noreturn]] void unboundReference092(const std::vector<Ref>& refs,const std::string& kind,const Ref& ref){
    std::string reason=ref.kind!=kind?"it is a "+ref.kind:ref.status=="split"?"an earlier operation split it into "+std::to_string(ref.descendants.size())+" pieces":"its status is "+ref.status;
    throw std::runtime_error("Selected reference is not a bound "+kind+": \""+ref.name+"\", "+reason+availableReferences092(refs,kind));
}
TopoDS_Shape selectedReference092(const std::vector<Ref>& refs,const std::string& kind,const std::string& name){
    for(const auto& ref:refs)if(ref.name==name){if(ref.kind!=kind||!selectable(ref.status))unboundReference092(refs,kind,ref);return ref.shape;}
    unknownReference092(refs,kind,name);
}
