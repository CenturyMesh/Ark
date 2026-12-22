#include "design_examples_093d.hpp"
#include "inspection_view_093d.hpp"
#include "ark/agent.hpp"
#include <algorithm>
#include <cctype>
#include <set>
#include <stdexcept>
namespace ark {
namespace {
using V=arkjson::Value;
const char* const kSources[]={
#include "ark/design_examples_data.inl"
};
void need(bool ok,const std::string& why){if(!ok)throw std::runtime_error(why);}
std::vector<std::string> words(const std::string& text){std::vector<std::string> out;std::string word;for(char c:text+" "){if(std::isalnum((unsigned char)c))word+=(char)std::tolower((unsigned char)c);else if(!word.empty()){if(word.size()>2)out.push_back(word);word.clear();}}return out;}
// Whole words count fully; a shared stem of at least four letters counts half.
double match(const std::vector<std::string>& query,const std::set<std::string>& target){double score=0;for(const auto& word:query){if(target.count(word)){score+=1;continue;}for(const auto& other:target){const size_t n=std::min(word.size(),other.size());if(n>=4&&(word.compare(0,n,other,0,n)==0||(n>=5&&word.compare(0,n-1,other,0,n-1)==0))){score+=.5;break;}}}return query.empty()?0:score/(double)query.size();}
V strings(const std::vector<std::string>& values){V list=V::makeArr();for(const auto& value:values)list.arr.push_back(V::makeStr(value));return list;}
V row(const DesignExample& example){V out=V::makeObj();out.set("example",V::makeStr(example.name));out.set("title",V::makeStr(example.title));out.set("shows",strings(example.shows));return out;}
}
const std::vector<DesignExample>& designExamples(){
    static const std::vector<DesignExample> examples=[]{std::vector<DesignExample> out;for(const char* source:kSources){V value;need(arkjson::parse(source,value)&&value.t==V::Obj,"Invalid embedded design example");DesignExample example;example.name=value.find("name")->asStr();example.title=value.find("title")->asStr();example.tags=value.find("tags")->asStr();for(const auto& line:value.find("shows")->arr)example.shows.push_back(line.str);example.commands=*value.find("commands");need(!example.name.empty()&&example.commands.t==V::Arr&&!example.commands.arr.empty(),"Invalid embedded design example");out.push_back(std::move(example));}return out;}();
    return examples;
}
V designExampleList(){V list=V::makeArr();for(const auto& example:designExamples())list.arr.push_back(row(example));return list;}
V designExample(const V& args,u64 revision,Image& image){
    for(const auto& field:args.obj)need(field.first=="topic"||field.first=="detail"||field.first=="query"||field.first=="example"||field.first=="picture","Unknown agent_onboard examples field: "+field.first);
    need(!args.find("query")||!args.find("example"),"agent_onboard examples takes query or example, not both");V out=V::makeObj();out.set("topic",V::makeStr("examples"));
    if(const auto* query=args.find("query")){
        need(query->t==V::Str&&!query->str.empty()&&query->str.size()<=128,"query must be 1..128 characters");const auto asked=words(query->str);std::vector<std::pair<double,const DesignExample*>> ranked;
        for(const auto& example:designExamples()){const auto tags=words(example.tags+" "+example.title+" "+example.name);std::string shows;for(const auto& line:example.shows)shows+=line+" ";const auto lines=words(shows);ranked.push_back({match(asked,{tags.begin(),tags.end()})+.4*match(asked,{lines.begin(),lines.end()}),&example});}
        std::stable_sort(ranked.begin(),ranked.end(),[](const auto& a,const auto& b){return a.first>b.first;});V found=V::makeArr();for(const auto& [score,example]:ranked)if(score>0&&found.arr.size()<3)found.arr.push_back(row(*example));
        out.set("query",*query);out.set("closest",found);if(found.arr.empty()){out.set("note",V::makeStr("No example shares a word with this query. All of them are listed."));out.set("examples",designExampleList());}
        else out.set("next_call",V::makeStr("agent_onboard {\"topic\":\"examples\",\"example\":\""+found.arr[0].find("example")->str+"\"}"));return out;
    }
    const auto* name=args.find("example");need(name&&name->t==V::Str,"example must be a name");const DesignExample* chosen=nullptr;std::string names;for(const auto& example:designExamples()){names+=(names.empty()?"":", ")+example.name;if(example.name==name->str)chosen=&example;}
    need(chosen,"Unknown design example: "+name->str+"; available: "+names);const auto* picture=args.find("picture");need(!picture||picture->t==V::Bool,"picture must be boolean");
    out=row(*chosen);out.set("topic",V::makeStr("examples"));out.set("commands",chosen->commands);
    out.set("use",V::makeStr("Read how the form is built up, then author the user's own design: its proportions, names, dimensions and parts, not these. The commands run on an empty document; in another one, references such as tool.<feature id> and mate ids change. This recipe is not in the user's document."));
    if(picture&&!picture->b)return out;
    try{
        AgentSession scratch;scratch.suppressFailureCapture();scratch.suppressIterationHistory();V apply=V::makeObj();apply.set("expected_revision",V::makeNum(0));apply.set("commands",chosen->commands);const V built=scratch.call("doc_apply",apply);
        if(built.find("isError")->b)throw std::runtime_error(built.find("structuredContent")->find("error")->asStr());
        V view=V::makeObj();if(scratch.document.motions.t==V::Arr&&!scratch.document.motions.arr.empty()){view.set("motion",*scratch.document.motions.arr[0].find("name"));view.set("frames",V::makeNum(4));}else view.set("view",V::makeStr("sheet"));
        const auto shown=renderInspection(scratch.document,scratch.revision,view,{},true,image);V evidence=V::makeObj();evidence.set("subject",V::makeStr("ARK example "+chosen->name+", not the user's design"));evidence.set("view",V::makeStr("example"));evidence.set("revision",V::makeNum((double)revision));evidence.set("current_revision",V::makeNum((double)revision));evidence.set("width",V::makeNum(image.w));evidence.set("height",V::makeNum(image.h));evidence.set("authority",V::makeStr("display_mesh"));
        if(const auto* size=shown.evidence.find("display_size_mm"))evidence.set("display_size_mm",*size);out.set("visual_evidence",evidence);
    }catch(const std::exception& error){image=Image{};out.set("picture_unavailable",V::makeStr(error.what()));}
    return out;
}
}
