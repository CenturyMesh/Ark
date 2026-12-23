#pragma once
#include "ark/io.hpp"
#include "ark/model.hpp"
#include <string>
#include <vector>
namespace ark {
// 093D: finished, editable designs an agent can read and look at before it
// starts: the commands that build each one and a picture made by running them
// in a private session. Sources are examples/design/*.json, embedded at build.
struct DesignExample {std::string name,title,tags;std::vector<std::string> shows;arkjson::Value commands;};
const std::vector<DesignExample>& designExamples();
// name, title and what each example shows, for the static guides.
arkjson::Value designExampleList();
// agent_onboard{topic:examples, query} ranks them by words; {example} returns the
// recipe and fills image unless picture is false or the recipe cannot run here.
arkjson::Value designExample(const arkjson::Value& args,u64 revision,Image& image);
}
