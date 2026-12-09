// Process-local parsed results supplement the authenticated on-disk cache.
// A hit is attempted ONLY after the entire current file passes its SHA-256
// check. No path/mtime shortcut or cached success masks corruption/removal.
struct NativeDecodedCache070 {
    struct Entry {NativePayload value;std::string payloadDigest;size_t bytes=0;unsigned long long used=0;};
    std::mutex mutex;std::map<std::string,Entry> entries;
    size_t bytes=0;unsigned long long clock=0,hits=0,misses=0,evictions=0,oversized=0;
    static NativeDecodedCache070& instance();
    static ResourcePolicy071D policy(size_t retained){return currentResourcePolicy071D(std::numeric_limits<size_t>::max(),retained);}
    static size_t capacity(const ResourcePolicy071D& policy){return static_cast<size_t>(std::min<std::uint64_t>(policy.decodedLimitBytes,std::numeric_limits<size_t>::max()));}
    // Conservative owned allocation accounting: includes inline values plus
    // vector capacities and string capacity (even SSO bytes already inline).
    // Allocator bookkeeping and the caller's returned working copy are separate.
    static size_t allocated(const V& value){
        size_t total=sizeof(V)+value.str.capacity()+1;
        total+=value.arr.capacity()*sizeof(V)+value.obj.capacity()*sizeof(std::pair<std::string,V>);
        for(const auto& child:value.arr)total+=allocated(child)-sizeof(V);
        for(const auto& field:value.obj)total+=field.first.capacity()+1+allocated(field.second)-sizeof(V);
        return total;
    }
    void trim(size_t limit,size_t count){
        while(!entries.empty()&&(bytes>limit||entries.size()>count)){
            auto oldest=std::min_element(entries.begin(),entries.end(),[](const auto& a,const auto& b){return a.second.used<b.second.used;});bytes-=oldest->second.bytes;entries.erase(oldest);++evictions;
        }
    }
    // 090B: what a trim gives back to the soft process budget is credited once,
    // so the next sample of the same overage does not release it again.
    void trimSelected(const ResourcePolicy071D& selected,size_t limit){
        const auto before=bytes;trim(limit,selected.decodedEntryLimit);
        if(selected.processOutstandingBytes&&before>bytes)creditProcessBudgetRelease090B(std::min<std::uint64_t>(before-bytes,selected.processOutstandingBytes));
    }
    static bool lookup(const fs::path& path,const std::string& digest,V& result){
        auto& cache=instance();std::unique_lock<std::mutex> lock(cache.mutex);const auto selected=policy(cache.bytes);const auto limit=capacity(selected);cache.trimSelected(selected,limit);
        if(!limit)return false;const auto key=utf8(path);const auto found=cache.entries.find(key);
        if(found==cache.entries.end()){++cache.misses;return false;}
        if(found->second.payloadDigest!=digest){cache.bytes-=found->second.bytes;cache.entries.erase(found);++cache.evictions;++cache.misses;return false;}
        // Copies preserve independent callers: edits to a returned result never
        // change the immutable cached evidence seen by another native request.
        const auto retained=found->second.value;found->second.used=++cache.clock;++cache.hits;
        // Only immutable ownership crosses the lock. Expanding a caller's
        // independent JSON must not serialize unrelated geometry workers.
        lock.unlock();result=retained.copyValue();return true;
    }
    static void retain(const fs::path& path,const std::string& digest,const V& result){
        auto& cache=instance();size_t limit=0;
        {std::lock_guard<std::mutex> lock(cache.mutex);const auto selected=policy(cache.bytes);limit=capacity(selected);cache.trimSelected(selected,limit);}
        if(!limit)return;
        const auto key=utf8(path);
        Entry entry;entry.value=result;entry.payloadDigest=digest;
        entry.bytes=entry.value.allocatedBytes()+key.capacity()+entry.payloadDigest.capacity()+sizeof(Entry)+256;
        std::lock_guard<std::mutex> lock(cache.mutex);const auto currentPolicy=policy(cache.bytes);const auto currentLimit=capacity(currentPolicy);cache.trimSelected(currentPolicy,currentLimit);
        if(!currentLimit||entry.bytes>currentLimit){++cache.oversized;return;}
        if(const auto old=cache.entries.find(key);old!=cache.entries.end()){cache.bytes-=old->second.bytes;cache.entries.erase(old);}
        cache.trim(currentLimit-entry.bytes,currentPolicy.decodedEntryLimit-1);entry.used=++cache.clock;cache.bytes+=entry.bytes;cache.entries.emplace(key,std::move(entry));
    }
    // 090B: least recently used entries leave until `amount` accounted bytes are
    // released. Optional retention only: the authenticated disk entries stay.
    static size_t release(size_t amount)noexcept{try{auto& cache=instance();std::lock_guard<std::mutex> lock(cache.mutex);const auto before=cache.bytes;if(amount>=before)cache.trim(0,0);else cache.trim(before-amount,cache.entries.size());return before-cache.bytes;}catch(...){return 0;}}
    static V info(){
        auto& cache=instance();std::lock_guard<std::mutex> lock(cache.mutex);const auto selected=policy(cache.bytes);const auto limit=capacity(selected);cache.trimSelected(selected,limit);V out=V::makeObj();
        out.set("capacity_bytes",V::makeNum((double)limit));out.set("accounted_retained_bytes",V::makeNum((double)cache.bytes));out.set("entries",V::makeNum((double)cache.entries.size()));out.set("entry_limit",V::makeNum((double)selected.decodedEntryLimit));
        out.set("hits",V::makeNum((double)cache.hits));out.set("misses",V::makeNum((double)cache.misses));out.set("evictions",V::makeNum((double)cache.evictions));out.set("oversized_skipped",V::makeNum((double)cache.oversized));
        out.set("resource_policy",resourcePolicyReceipt071D(selected));
        out.set("authority",V::makeStr("parsed exact local disk-cache results; complete disk SHA256 verified on every hit"));out.set("accounting",V::makeStr("retained JSON values, vector/string capacities and conservative entry allowance; excludes allocator overhead, transient parse and caller-owned working results"));return out;
    }
};
// Empty cache ownership precedes main and therefore the lazily created core
// ThreadPool; late first use never registers a destructor during its drain.
static NativeDecodedCache070 nativeDecodedCacheStorage078;
NativeDecodedCache070& NativeDecodedCache070::instance(){return nativeDecodedCacheStorage078;}
