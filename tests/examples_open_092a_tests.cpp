// 092A (A.03): every published example document opens with every feature
// valid. The local result cache is off; a document may still restore results it
// carries. Arguments: examples directory, shard, shard count. Files are read,
// never written.
#include "ark/agent.hpp"
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <vector>

int main(int argc,char** argv){
    namespace fs=std::filesystem;using V=arkjson::Value;
    if(argc!=4){std::cerr<<"usage: <examples> <shard> <shards>\n";return 2;}
#ifdef _WIN32
    _putenv_s("ARK_NATIVE_RESULT_CACHE","0");
#else
    setenv("ARK_NATIVE_RESULT_CACHE","0",1);
#endif
    try{
        std::vector<std::pair<std::uintmax_t,fs::path>> files;
        for(const auto& entry:fs::directory_iterator(argv[1]))if(entry.path().extension()==".ark")files.push_back({entry.file_size(),entry.path()});
        if(files.size()<20){std::cerr<<"Expected the published examples, found "<<files.size()<<'\n';return 1;}
        // Largest first, so each shard gets a similar share.
        std::sort(files.begin(),files.end(),[](const auto& a,const auto& b){return a.first!=b.first?a.first>b.first:a.second<b.second;});
        const size_t shard=std::stoul(argv[2]),shards=std::stoul(argv[3]);int failures=0,opened=0;
        for(size_t i=shard;i<files.size();i+=shards){
            ark::AgentSession session;V args=V::makeObj();args.set("path",V::makeStr(files[i].second.string()));
            const auto response=session.call("doc_load",args);std::string problem;
            if(response.find("isError")->b)problem=response.find("structuredContent")->find("error")->asStr();
            else for(const auto& result:session.document.lastResults)if(!result.ok){problem="feature #"+std::to_string(result.id)+": "+result.error;break;}
            if(problem.empty()&&session.document.features.empty())problem="no features";
            ++opened;std::cout<<(problem.empty()?"ok   ":"FAIL ")<<files[i].second.filename().string()<<(problem.empty()?"":"  "+problem)<<std::endl;failures+=!problem.empty();
        }
        std::cout<<opened<<" opened, "<<failures<<" failed\n";return failures||!opened?1:0;
    }catch(const std::exception& e){std::cerr<<"FAILED "<<e.what()<<'\n';return 1;}
}
