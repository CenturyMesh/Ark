#pragma once
#include "ark/json.hpp"
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace ark {
struct QueryPageError : std::runtime_error {
    std::string code;
    arkjson::Value detail;
    QueryPageError(const char* type,const std::string& message,arkjson::Value data={}):std::runtime_error(message),code(type),detail(std::move(data)){}
};

// Immutable read results owned by one agent session. Background readers of
// the same document share the store. A document replacement starts a new one.
class QueryResultPages {
public:
    using Pins=std::vector<std::shared_ptr<const std::string>>;
    std::string retain(const std::string& tool,std::uint64_t revision,std::string bytes,Pins& pins);
    arkjson::Value read(const arkjson::Value& args,std::uint64_t revision);
    static arkjson::Value request(const std::string& handle);
private:
    struct Entry {
        std::string handle,tool;
        std::uint64_t revision;
        std::size_t hash;
        std::shared_ptr<const std::string> bytes;
    };
    std::mutex mutex_;
    std::deque<Entry> entries_;
    std::size_t bytes_=0;
};
}
