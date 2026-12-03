#pragma once
#include "ark/json.hpp"
#include "ark/mesh.hpp"
#include <functional>
#include <memory>

namespace ark {
// Process-local lossless derived caches. Empty compressed output means that the
// optional codec is unavailable or gives no saving; callers retain raw bytes.
std::string compressDerivedBytes(const std::string&);
std::string expandDerivedBytes(const std::string&,size_t originalBytes);
// Value semantics over immutable derived geometry. Copies share storage; edits
// publish a separate value and cannot mutate an evaluated cache owner.
class NativePayload {
    struct Storage;
    std::shared_ptr<const Storage> storage_;
    static NativePayload fromTransport(arkjson::Value,std::vector<double>,std::vector<u32>);
    friend NativePayload nativeDisplayTessellation(const arkjson::Value&);
public:
    NativePayload()=default;
    NativePayload(arkjson::Value value);
    NativePayload& operator=(arkjson::Value value);
    const arkjson::Value& value() const;
    // Independent lossless JSON without retaining an expanded numeric tree.
    arkjson::Value copyValue() const;
    operator const arkjson::Value&() const{return value();}
    const arkjson::Value& metadata() const;
    const arkjson::Value* meshMetadata() const;
    const arkjson::Value* find(const char* name) const;
    bool isNull() const{return metadata().isNull();}
    std::string dump() const{return value().dump();}
    void set(const std::string&,arkjson::Value);
    void mutate(const std::function<void(arkjson::Value&)>&);
    const void* ownerIdentity() const{return storage_.get();}
    std::weak_ptr<const void> weakOwner() const{return storage_;}
    size_t allocatedBytes() const;
    size_t maximumRetainedBytes() const;
    // Same immutable values and packed channels, without a lazily expanded JSON
    // cache. The source owner is never mutated or stripped of validated data.
    NativePayload compacted() const;
    bool packedMesh() const;
    Mesh displayMesh() const;
    bool checkedDisplayCounts(size_t& vertices,size_t& triangles,AABB& bounds) const;
};

class MeshSnapshot {
    struct Deferred;
    std::shared_ptr<const Mesh> mesh_;
    std::shared_ptr<Deferred> deferred_;
    const Mesh* materializeDeferred() const;
public:
    MeshSnapshot()=default;
    MeshSnapshot(std::unique_ptr<Mesh> mesh){*this=std::move(mesh);}
    MeshSnapshot& operator=(std::unique_ptr<Mesh> mesh){
        auto next=mesh?std::make_shared<const Mesh>(std::move(*mesh)):nullptr;
        mesh_=std::move(next);deferred_.reset();return *this;
    }
    // Validate before publishing. The exact immutable native channels are kept
    // until a consumer asks for display vertices and normals.
    static MeshSnapshot fromNative(const NativePayload& payload);
    explicit operator bool() const{return bool(mesh_)||bool(deferred_);}
    bool operator==(std::nullptr_t) const{return !*this;}
    bool operator!=(std::nullptr_t) const{return bool(*this);}
    const Mesh* get() const{return deferred_?materializeDeferred():mesh_.get();}
    const Mesh* operator->() const{return get();}
    const Mesh& operator*() const{return *get();}
    size_t triangleCount() const;
    size_t allocatedChannelBytes() const;
    size_t allocationAllowance(const NativePayload* companion=nullptr) const;
    const void* ownerIdentity() const{return deferred_?static_cast<const void*>(deferred_.get()):static_cast<const void*>(mesh_.get());}
    bool matchesNativeDisplay(const NativePayload&) const;
    AABB bounds() const;
    bool displayPending() const;
    void reset(){mesh_.reset();deferred_.reset();}
    void mutate(const std::function<void(Mesh&)>& edit){
        auto next=std::make_unique<Mesh>(*this?*get():Mesh{});
        edit(*next);*this=std::move(next);
    }
};
}
