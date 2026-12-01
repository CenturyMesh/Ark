#include "ark/query_result_pages.hpp"
#include "ark/bom.hpp"
#include "ark/result_path.hpp"
#include <algorithm>
#include <cmath>
#include <functional>
#include <iterator>
#include <set>

namespace ark {
using V=arkjson::Value;
namespace {
constexpr std::size_t retainedBytes=64*1024*1024,retainedEntries=128;
constexpr std::size_t defaultPageBytes=8192,largestPageBytes=65536;
std::size_t pageNumber(const V& args,const char* key,std::size_t fallback,std::size_t low,std::size_t high){
    const auto* v=args.find(key);
    if(!v)return fallback;
    if(v->t!=V::Num||!std::isfinite(v->num)||v->num!=std::floor(v->num)||v->num<low||v->num>high)
        throw QueryPageError("INVALID_ARGUMENT",std::string("Invalid query page ")+key+". Expected an integer from "+std::to_string(low)+" to "+std::to_string(high)+".");
    return static_cast<std::size_t>(v->num);
}
bool utf8Continuation(char c){return (static_cast<unsigned char>(c)&0xc0)==0x80;}
}

std::string QueryResultPages::retain(const std::string& tool,std::uint64_t revision,std::string bytes,Pins& pins){
    if(bytes.size()>retainedBytes)return {};
    const auto hash=std::hash<std::string>{}(bytes);
    std::lock_guard lock(mutex_);
    auto existing=std::find_if(entries_.begin(),entries_.end(),[&](const Entry& e){
        return e.revision==revision&&e.tool==tool&&e.hash==hash&&*e.bytes==bytes;
    });
    if(existing!=entries_.end()){
        auto handle=existing->handle;pins.push_back(existing->bytes);
        std::rotate(existing,std::next(existing),entries_.end());return handle;
    }
    if(entries_.size()>=retainedEntries||bytes_>retainedBytes-bytes.size()){
        size_t pinnedBytes=0,pinnedEntries=0;
        for(const auto& entry:entries_)if(entry.bytes.use_count()>1){pinnedBytes+=entry.bytes->size();++pinnedEntries;}
        if(pinnedEntries>=retainedEntries||pinnedBytes>retainedBytes-bytes.size())return {};
    }
    auto content=std::make_shared<const std::string>(std::move(bytes));
    while(entries_.size()>=retainedEntries||bytes_>retainedBytes-content->size()){
        auto oldest=std::find_if(entries_.begin(),entries_.end(),[](const Entry& entry){return entry.bytes.use_count()==1;});
        if(oldest==entries_.end())return {};
        bytes_-=oldest->bytes->size();
        entries_.erase(oldest);
    }
    const std::string handle="qr-"+newBomDocumentId().substr(4);
    pins.push_back(content); // never evict a handle while constructing the batch that will deliver it
    entries_.push_back({handle,tool,revision,hash,content});
    bytes_+=content->size();
    return handle;
}

V QueryResultPages::request(const std::string& handle){
    V page=V::makeObj(),args=V::makeObj();
    page.set("handle",V::makeStr(handle));
    args.set("page",std::move(page));
    return args;
}

V QueryResultPages::read(const V& args,std::uint64_t revision){
    const auto* handle=args.find("handle");
    if(args.t!=V::Obj||!handle||handle->t!=V::Str||handle->str.empty()||handle->str.size()>64)
        throw QueryPageError("INVALID_ARGUMENT","query_batch page requires a result handle.");
    for(const auto& item:args.obj)
        if(item.first!="handle"&&item.first!="paths"&&item.first!="offset"&&item.first!="max_bytes")
            throw QueryPageError("INVALID_ARGUMENT","Unknown query page field: "+item.first);
    const auto limit=pageNumber(args,"max_bytes",defaultPageBytes,256,largestPageBytes);
    const auto offset=pageNumber(args,"offset",0,0,retainedBytes);
    Entry entry;
    {
        std::lock_guard lock(mutex_);
        const auto found=std::find_if(entries_.begin(),entries_.end(),[&](const Entry& candidate){return candidate.handle==handle->str;});
        if(found==entries_.end())throw QueryPageError("QUERY_RESULT_UNAVAILABLE","This read is no longer retained in this session. Repeat its original query.");
        if(found->revision!=revision)throw QueryPageError("QUERY_RESULT_STALE","The document revision changed. Read the current document before using these values.");
        entry=*found;
        std::rotate(found,std::next(found),entries_.end());
    }
    V out=V::makeObj();
    out.set("revision",V::makeNum(static_cast<double>(revision)));
    out.set("tool",V::makeStr(entry.tool));
    out.set("handle",*handle);
    const std::string* bytes=entry.bytes.get();
    std::string projection;
    if(const auto* paths=args.find("paths")){
        if(paths->t!=V::Arr||paths->arr.empty()||paths->arr.size()>16)
            throw QueryPageError("INVALID_ARGUMENT","A query page accepts 1..16 distinct paths.");
        V source,values=V::makeObj(),missing=V::makeArr(),alternatives=V::makeArr(),sizes=V::makeObj();
        if(!arkjson::parse(*bytes,source))throw QueryPageError("QUERY_RESULT_UNAVAILABLE","The retained read could not be decoded. Repeat its original query.");
        std::set<std::string> seen;
        std::size_t selectedBytes=0;
        for(const auto& path:paths->arr){
            if(path.t!=V::Str||path.str.empty()||path.str.size()>256||!seen.insert(path.str).second)
                throw QueryPageError("INVALID_ARGUMENT","A query page requires distinct paths of 1..256 characters.");
            V value;std::string where;
            // A previous paths projection uses the literal selector as its output key.
            if(const auto* literal=source.find(path.str.c_str()))value=*literal;
            else{
                bool selected=false;std::vector<std::string> candidates;
                try{selected=selectResultPath(source,path.str,value,where,&candidates);}
                catch(const std::exception& e){throw QueryPageError("INVALID_ARGUMENT",e.what());}
                if(!selected){
                    V item=V::makeObj(),choices=V::makeArr();item.set("path",path);item.set("at",V::makeStr(where));
                    for(const auto& candidate:candidates){
                        choices.arr.push_back(V::makeStr(candidate));
                        if(alternatives.arr.size()<6&&std::none_of(alternatives.arr.begin(),alternatives.arr.end(),[&](const V& v){return v.str==candidate;}))alternatives.arr.push_back(V::makeStr(candidate));
                    }
                    if(!choices.arr.empty())item.set("available_paths",std::move(choices));
                    missing.arr.push_back(std::move(item));continue;
                }
            }
            const auto valueBytes=value.dump().size();
            const auto partBytes=valueBytes+V::makeStr(path.str).dump().size()+2;
            if(partBytes>retainedBytes-selectedBytes)
                throw QueryPageError("QUERY_RESULT_CAPACITY","These paths select too much data together. Select fewer paths or page the original result.");
            selectedBytes+=partBytes;
            sizes.set(path.str,V::makeNum((double)valueBytes));
            values.set(path.str,std::move(value));
        }
        projection=values.dump();
        if(!missing.arr.empty()){
            const auto message="Result path "+missing.arr.front().find("path")->str+" is absent. Choose an observed path from the retained read.";
            V details=V::makeObj();details.set("missing_paths",std::move(missing));details.set("read_query",request(handle->str));
            if(!values.obj.empty()){
                if(projection.size()<=limit)details.set("resolved_paths",std::move(values));
                else details.set("resolved_paths_bytes",std::move(sizes));
            }
            if(!alternatives.arr.empty()){
                V selection=V::makeObj(),p=V::makeObj();p.set("handle",*handle);p.set("paths",std::move(alternatives));p.set("max_bytes",V::makeNum((double)limit));
                selection.set("page",std::move(p));details.set("select_query",std::move(selection));
            }
            throw QueryPageError("QUERY_BATCH_PATH_MISSING",message,std::move(details));
        }
        if(projection.size()>retainedBytes)throw QueryPageError("QUERY_RESULT_CAPACITY","Select fewer paths or page the original result.");
        if(offset==0&&projection.size()<=limit){
            out.set("delivery",V::makeStr("selection"));out.set("complete",V::makeBool(true));
            out.set("values",std::move(values));return out;
        }
        bytes=&projection;
    }
    if(offset>=bytes->size()||utf8Continuation((*bytes)[offset]))
        throw QueryPageError("INVALID_ARGUMENT","Query page offset must be a UTF-8 character boundary inside this result. Use next_query.");
    std::size_t end=std::min(bytes->size(),offset+limit);
    while(end<bytes->size()&&utf8Continuation((*bytes)[end]))--end;
    out.set("delivery",V::makeStr("json_page"));
    out.set("offset",V::makeNum(static_cast<double>(offset)));
    out.set("total_bytes",V::makeNum(static_cast<double>(bytes->size())));
    out.set("json_fragment",V::makeStr(bytes->substr(offset,end-offset)));
    out.set("complete",V::makeBool(end==bytes->size()));
    if(end<bytes->size()){
        V next=args,query=V::makeObj();
        Pins pins;
        if(!projection.empty()){
            // Later pages can slice the selected bytes directly. Keep the
            // original selector executable if both snapshots cannot fit.
            const auto selected=retain(entry.tool,revision,std::move(projection),pins);
            if(!selected.empty()){
                next=V::makeObj();next.set("handle",V::makeStr(selected));
                next.set("max_bytes",V::makeNum((double)limit));
            }
        }
        next.set("offset",V::makeNum(static_cast<double>(end)));
        query.set("page",std::move(next));out.set("next_query",std::move(query));
    }
    return out;
}
}
