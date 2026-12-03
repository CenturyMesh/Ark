#pragma once
#include "ark/json.hpp"
#include <cstdint>
#include <vector>
#include <string>

namespace ark::native_mesh_wire {
// Private host/worker negotiation. A worker launched by an older host emits
// the original JSON. A current host also reads older workers' JSON results.
inline constexpr char negotiationFile[] = "response-mesh-wire-v1";
inline constexpr size_t minimumScalars = 1024;

struct Channels {
    std::vector<double> positions;
    std::vector<std::uint32_t> indices;
};

struct Counters {std::uint64_t results, arrayBytes, compactResults;};
Counters counters() noexcept;

// Consumes only sufficiently large top-level display arrays. The result is
// unchanged when a JSON response is selected. Throws on invalid mesh data.
bool encode(arkjson::Value& result, std::string& bytes, const Channels* source = nullptr);
// Rejects a malformed binary result atomically. With channels supplied, its
// metadata keeps the two original field slots and the arrays stay typed.
bool decode(const std::string& bytes, arkjson::Value& result, Channels* channels = nullptr);
}
