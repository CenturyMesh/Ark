#include "native_mesh_wire_088a.hpp"
#include "ark/iteration_history.hpp"
#include "ark/sha256_074b.hpp"
#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace ark::native_mesh_wire {
namespace {
using V = arkjson::Value;
using u32 = std::uint32_t;
constexpr std::string_view magic = "ARKMESH1";
constexpr size_t headerBytes = 20;
constexpr size_t digestBytes = 64;
constexpr size_t maxBytes = 256u * 1024u * 1024u;
constexpr size_t maxScalars = 6000000;
std::atomic<std::uint64_t> received{0}, arrayBytes{0}, compactResults{0};
static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559);
static_assert(sizeof(u32) == 4);

V* field(V& object, std::string_view name) {
    if (object.t != V::Obj) return nullptr;
    for (auto& item : object.obj) if (item.first == name) return &item.second;
    return nullptr;
}
template<class UInt> void put(char* dest, UInt value) {
    if constexpr (std::endian::native == std::endian::little) {
        std::memcpy(dest, &value, sizeof(value));
    } else {
        for (size_t i = 0; i < sizeof(value); ++i) dest[i] = static_cast<char>(value >> (8*i));
    }
}
template<class UInt> UInt get(const char* src) {
    UInt value = 0;
    if constexpr (std::endian::native == std::endian::little) {
        std::memcpy(&value, src, sizeof(value));
    } else {
        for (size_t i = 0; i < sizeof(value); ++i) value |= static_cast<UInt>(static_cast<unsigned char>(src[i])) << (8*i);
    }
    return value;
}
std::string digest(std::string_view data) {
    std::string result;
    if (platformSha256074B(data,result)) return result;
    return iterationSha256(std::string(data));
}
void require(bool accepted, const char* cause) {
    if (!accepted) throw std::runtime_error(std::string("Invalid native mesh transport: ") + cause);
}
}

Counters counters() noexcept {
    return {received.load(std::memory_order_relaxed),arrayBytes.load(std::memory_order_relaxed),
            compactResults.load(std::memory_order_relaxed)};
}

bool encode(V& result, std::string& bytes, const Channels* source) {
    auto* mesh = field(result,"mesh");
    if (!mesh) return false;
    auto* pos = field(*mesh,"pos");
    auto* idx = field(*mesh,"idx");
    if (!pos || !idx) return false;
    if (source) require(pos->isNull() && idx->isNull(), "typed source slots");
    else if (pos->t != V::Arr || idx->t != V::Arr) return false;
    const auto positions = source ? source->positions.size() : pos->arr.size();
    const auto indices = source ? source->indices.size() : idx->arr.size();
    if (!source && (!positions || !indices || positions + indices < minimumScalars)) return false;
    require(positions && indices,"empty typed mesh");
    require(positions <= maxScalars && indices <= maxScalars && positions%3 == 0 && indices%3 == 0, "array dimensions");
    const auto metadataOffset = headerBytes + positions * sizeof(double) + indices * sizeof(u32);
    std::string wire(metadataOffset,'\0');
    std::copy(magic.begin(),magic.end(),wire.begin());
    put<u32>(wire.data()+8,static_cast<u32>(positions));
    put<u32>(wire.data()+12,static_cast<u32>(indices));
    char* at = wire.data()+headerBytes;
    auto writeCoordinate = [&](double value) {
        require(std::isfinite(value), "non-finite coordinate");
        // JSON's integer zero is the canonical result for either signed zero.
        put(at,std::bit_cast<std::uint64_t>(value == 0 ? 0.0 : value));
        at += sizeof(double);
    };
    auto writeIndex = [&](u32 value) {
        require(value < positions/3, "triangle index");
        put(at,value);
        at += sizeof(u32);
    };
    if (source) {
        for (double value : source->positions) writeCoordinate(value);
        for (u32 value : source->indices) writeIndex(value);
    } else {
        for (const auto& coordinate : pos->arr) {
            require(coordinate.t == V::Num, "coordinate type");
            writeCoordinate(coordinate.num);
        }
        for (const auto& index : idx->arr) {
            require(index.t == V::Num && index.num >= 0 && index.num < positions/3 &&
                    index.num == std::floor(index.num), "triangle index");
            writeIndex(static_cast<u32>(index.num));
        }
    }
    *pos = V{}; *idx = V{};
    result.write(wire);
    require(wire.size() <= maxBytes-digestBytes, "response exceeds 256 MiB");
    put<u32>(wire.data()+16,static_cast<u32>(wire.size()-metadataOffset));
    wire += digest(wire);
    bytes = std::move(wire);
    return true;
}

bool decode(const std::string& bytes, V& result, Channels* channels) {
    if (!std::string_view(bytes).starts_with(magic)) {
        V json;
        if (!arkjson::parse(bytes,json) || json.t != V::Obj) return false;
        result = std::move(json);
        if (channels) *channels = {};
        return true;
    }
    require(bytes.size() >= headerBytes + digestBytes && bytes.size() <= maxBytes, "response length");
    const size_t positions=get<u32>(bytes.data()+8), indices=get<u32>(bytes.data()+12), metadataBytes=get<u32>(bytes.data()+16);
    require(positions && indices && positions <= maxScalars && indices <= maxScalars &&
            positions%3 == 0 && indices%3 == 0, "array dimensions");
    const size_t metadataOffset = headerBytes + positions * sizeof(double) + indices * sizeof(u32);
    require(metadataOffset <= bytes.size()-digestBytes && metadataBytes == bytes.size()-digestBytes-metadataOffset, "section length");
    const std::string_view contents(bytes.data(),bytes.size()-digestBytes);
    require(digest(contents) == std::string_view(bytes).substr(contents.size()), "SHA-256 mismatch");
    V root;
    require(arkjson::parse(bytes.substr(metadataOffset,metadataBytes),root) && root.t == V::Obj && !root.find("error"), "metadata");
    auto* mesh=field(root,"mesh");
    auto* pos=mesh?field(*mesh,"pos"):nullptr;
    auto* idx=mesh?field(*mesh,"idx"):nullptr;
    require(pos && idx && pos->isNull() && idx->isNull(), "metadata array slots");
    Channels packed;
    if (channels) { packed.positions.reserve(positions); packed.indices.reserve(indices); }
    else { pos->t=V::Arr; pos->arr.reserve(positions); idx->t=V::Arr; idx->arr.reserve(indices); }
    const char* at=bytes.data()+headerBytes;
    for (size_t i=0;i<positions;++i,at+=sizeof(double)) {
        const double value=std::bit_cast<double>(get<std::uint64_t>(at));
        require(std::isfinite(value), "non-finite coordinate");
        if (channels) packed.positions.push_back(value);
        else pos->arr.push_back(V::makeNum(value));
    }
    for (size_t i=0;i<indices;++i,at+=sizeof(u32)) {
        const auto value=get<u32>(at);
        require(value < positions/3, "triangle index");
        if (channels) packed.indices.push_back(value);
        else idx->arr.push_back(V::makeNum(value));
    }
    result=std::move(root);
    received.fetch_add(1,std::memory_order_relaxed);
    arrayBytes.fetch_add(metadataOffset-headerBytes,std::memory_order_relaxed);
    if (channels) {
        *channels=std::move(packed);
        compactResults.fetch_add(1,std::memory_order_relaxed);
    }
    return true;
}
}
