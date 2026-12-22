#pragma once
#include "ark/agent.hpp"
namespace ark {
// 093D: image receives what an agent should see of an image_asset result; left empty when there is nothing to show.
struct Image;
bool callAuthoring024Tool(AgentSession&,const std::string&,const arkjson::Value&,arkjson::Value&,Image* image=nullptr);
void appendAuthoring024Tools(arkjson::Value&);
}
