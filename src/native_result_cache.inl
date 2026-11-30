// Derived local results are reusable only for identical explicit native inputs
// and identical producer executable/DLL bytes. External I/O operations bypass.
static std::string nativeCacheDigest(const std::string& bytes){
    // The shared platform helper keeps its algorithm handle for process
    // lifetime. First use while a ThreadPool drains must not register another
    // static destructor against the CRT exit lock. Hash objects remain RAII.
    std::string digest;if(platformSha256074B(bytes,digest))return digest;
    return iterationSha256(bytes);
}
#include "native_memory_cache_070a.inl"
struct NativeProducerFile078B {fs::file_time_type time;uintmax_t bytes;std::string digest,identity;std::shared_ptr<void> pin;};
// 084A: identity of one producer directory census that passed the complete
// per-file verification below while every listed file was pinned.
struct NativeProducerCensus084A {std::string directory;std::vector<fs::path> files;std::string identity;};
struct NativeProducerState078B {std::mutex mutex;std::map<fs::path,NativeProducerFile078B> known;std::map<fs::path,NativeProducerCensus084A> verified;};
#ifdef _WIN32
// Volume serial and file ID of the directory that the path currently resolves
// to (reparse points followed). Empty when the volume does not guarantee stable
// file IDs; such volumes always use the complete per-file verification.
static std::string nativeProducerDirectory084A(const fs::path& directory){
    HANDLE handle=CreateFileW(directory.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr);
    if(handle==INVALID_HANDLE_VALUE)return {};
    BY_HANDLE_FILE_INFORMATION info{};DWORD flags=0;
    const bool known=GetFileInformationByHandle(handle,&info)&&GetVolumeInformationByHandleW(handle,nullptr,0,nullptr,nullptr,&flags,nullptr,0);CloseHandle(handle);
    if(!known||!(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)||!(flags&FILE_SUPPORTS_OPEN_BY_FILE_ID))return {};
    return std::to_string(info.dwVolumeSerialNumber)+":"+std::to_string(info.nFileIndexHigh)+":"+std::to_string(info.nFileIndexLow);
}
#endif
struct NativeProducerPending084A {fs::file_time_type time;uintmax_t bytes;std::string fileIdentity,digest;std::shared_ptr<void> pin;bool measure=false;};
// 084A: the digest of nativeCacheDigest(read(path)) with read()'s results
// (an unopenable file is empty; over 256 MiB or a short read rejects), but
// streamed in 1 MiB blocks instead of holding the whole file.
static std::string producerFileDigest084A(const fs::path& path){
#ifdef _WIN32
    // Trivially destructible process-lifetime handle, like the shared helper.
    static const BCRYPT_ALG_HANDLE provider=[](){BCRYPT_ALG_HANDLE handle=nullptr;return BCryptOpenAlgorithmProvider(&handle,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0?nullptr:handle;}();
    std::ifstream file(path,std::ios::binary);if(!file)return nativeCacheDigest(std::string());
    file.seekg(0,std::ios::end);const auto length=file.tellg();if(length<0||length>256*1024*1024)throw std::runtime_error("Native worker result exceeds 256 MiB");file.seekg(0);
    struct Hash {BCRYPT_HASH_HANDLE handle=nullptr;~Hash(){if(handle)BCryptDestroyHash(handle);}} hash;
    if(!provider||BCryptCreateHash(provider,&hash.handle,nullptr,0,nullptr,0,0)<0)return nativeCacheDigest(read(path));
    std::vector<char> buffer(1u<<20);size_t remaining=(size_t)length;
    while(remaining){const size_t count=std::min(remaining,buffer.size());if(!file.read(buffer.data(),(std::streamsize)count))throw std::runtime_error("Cannot read complete native worker result");
        if(BCryptHashData(hash.handle,reinterpret_cast<PUCHAR>(buffer.data()),(ULONG)count,0)<0)return nativeCacheDigest(read(path));remaining-=count;}
    unsigned char result[32]{};if(BCryptFinishHash(hash.handle,result,sizeof result,0)<0)return nativeCacheDigest(read(path));
    static constexpr char hex[]="0123456789abcdef";std::string encoded(64,'0');for(size_t i=0;i<32;++i){encoded[2*i]=hex[result[i]>>4];encoded[2*i+1]=hex[result[i]&15];}return encoded;
#else
    return nativeCacheDigest(read(path));
#endif
}
// Digest every file marked for measurement on bounded threads; the failure
// of the lowest index is raised, as the one-file-at-a-time loop would.
static void measureProducerFiles084A(const std::vector<fs::path>& files,std::vector<NativeProducerPending084A>& pending){
    std::vector<size_t> work;for(size_t i=0;i<pending.size();++i)if(pending[i].measure)work.push_back(i);
    if(work.empty())return;
    unsigned cpu=1;try{cpu=std::max(1u,currentResourcePolicy071D().cpuThreads);}catch(...){}
    const unsigned threads=(unsigned)std::min<size_t>(work.size(),std::min(8u,cpu));
    std::atomic<size_t> next{0};std::mutex mutex;size_t failedAt=work.size();std::exception_ptr failure;
    auto run=[&]{for(size_t k=next++;k<work.size();k=next++)try{pending[work[k]].digest=producerFileDigest084A(files[work[k]]);}catch(...){std::lock_guard<std::mutex> lock(mutex);if(k<failedAt){failedAt=k;failure=std::current_exception();}}};
    std::vector<std::thread> helpers;try{for(unsigned i=1;i<threads;++i)helpers.emplace_back(run);}catch(const std::system_error&){}
    run();for(auto& helper:helpers)helper.join();if(failure)std::rethrow_exception(failure);
}
// Establish empty ownership before main, so producer pins outlive the lazy
// core pool. Pins still close deterministically after that pool drains.
static NativeProducerState078B nativeProducerState078;
// 084A: process-local totals of the last capacity scan and later stores.
struct NativeCacheTrimState084A {std::mutex mutex;fs::path directory;bool known=false,scanning=false;uintmax_t bytes=0;size_t entries=0,stores=0;};
static NativeCacheTrimState084A nativeCacheTrimState084A;
// 084A: resolved cache keys of the cacheable native requests in progress.
struct NativeRequestFlights084A {std::mutex mutex;std::condition_variable done;std::set<std::string> keys;};
static NativeRequestFlights084A nativeRequestFlights084A;
struct NativeResultCache {
    fs::path directory,entry;
    std::string key,producerIdentity,resolvedRequestIdentity;
    // Releases this request's in-flight key when the request ends.
    struct Flight {std::string key;Flight()=default;Flight(const Flight&)=delete;Flight& operator=(const Flight&)=delete;
        ~Flight(){if(key.empty())return;auto& flights=nativeRequestFlights084A;{std::lock_guard<std::mutex> lock(flights.mutex);flights.keys.erase(key);}flights.done.notify_all();}} flight;
    static constexpr size_t maxEntry=64u*1024u*1024u;
    static void canonicalRequest(V& value){
        if(value.t==V::Obj){
            std::sort(value.obj.begin(),value.obj.end(),[](const auto& a,const auto& b){return a.first<b.first;});
            for(size_t i=0;i<value.obj.size();++i){if(i&&value.obj[i-1].first==value.obj[i].first)throw std::runtime_error("Duplicate native request field");canonicalRequest(value.obj[i].second);}
        }else if(value.t==V::Arr)for(auto& item:value.arr)canonicalRequest(item);
    }
    static bool digest(const V* value){return value&&value->t==V::Str&&value->str.size()==64&&value->str.find_first_not_of("0123456789abcdef")==std::string::npos;}
    static bool portableIdentity(const V& result,std::string& request,std::string& producer){
        const auto* receipt=result.find("native_cache_provenance");if(!receipt||receipt->t!=V::Obj||receipt->obj.size()!=3)return false;
        const auto* schema=receipt->find("schema");const auto* resolved=receipt->find("resolved_request_sha256");const auto* original=receipt->find("producer_sha256");
        if(!schema||schema->t!=V::Num||schema->num!=1||!digest(resolved)||!digest(original))return false;
        std::set<std::string> fields;for(const auto& field:receipt->obj)if(!fields.insert(field.first).second)return false;
        request=resolved->str;producer=original->str;return true;
    }
#ifdef _WIN32
    // Entry and temporary names add up to 96 characters. Without an extended
    // path, writes under a deep directory failed silently at MAX_PATH.
    static fs::path extendedPath(const fs::path& path){
        if(path.empty())return path;
        auto absolute=fs::absolute(path).lexically_normal();absolute.make_preferred();const auto& text=absolute.native();
        if(text.rfind(L"\\\\",0)==0)return absolute;
        return fs::path(L"\\\\?\\"+text);
    }
#endif
    static fs::path cacheDirectory(){
#ifdef _WIN32
        if(const wchar_t* custom=_wgetenv(L"ARK_NATIVE_CACHE_DIRECTORY");custom&&*custom)return extendedPath(custom);
        if(const wchar_t* local=_wgetenv(L"LOCALAPPDATA");local&&*local)return extendedPath(fs::path(local)/"ARK"/"cache"/"native-v1");
#endif
        return {};
    }
    static bool booleanSequence(const V& envelope){
        const auto* operation=envelope.find("operation"),*request=envelope.find("request");
        if(!operation||operation->t!=V::Str||operation->str!="model_boolean_sequence"||!request||request->t!=V::Obj||request->obj.size()!=3)return false;
        const auto* schema=request->find("schema"),*op=request->find("op"),*pieces=request->find("pieces");
        if(!schema||schema->t!=V::Num||schema->num!=1||!op||op->t!=V::Str||(op->str!="union"&&op->str!="cut"&&op->str!="common")||!pieces||pieces->t!=V::Arr||pieces->arr.size()<2||pieces->arr.size()>16)return false;
        for(const auto& piece:pieces->arr){
            if(piece.t!=V::Obj)return false;const auto* brep=piece.find("brep_base64"),*space=piece.find("namespace");
            if(!brep||brep->t!=V::Str||brep->str.empty()||brep->str.size()>maxEntry||!space||space->t!=V::Str||space->str.empty()||space->str.size()>512)return false;
            std::set<std::string> seen;for(const auto& field:piece.obj){if(!seen.insert(field.first).second)return false;if(field.first!="brep_base64"&&field.first!="namespace"&&field.first!="topology"&&field.first!="frame")return false;}
            if(const auto* topology=piece.find("topology");topology&&topology->t!=V::Obj)return false;
            if(const auto* frame=piece.find("frame")){if(frame->t!=V::Arr||frame->arr.size()!=16)return false;for(const auto& value:frame->arr)if(value.t!=V::Num||!std::isfinite(value.num))return false;}
        }
        return true;
    }
    static bool pure(const V& envelope){
        const auto* operation=envelope.find("operation"),*request=envelope.find("request");
        if(!operation||operation->t!=V::Str||!request||request->t!=V::Obj)return false;
        const auto* op=request->find("op");
        if(operation->str=="model_boolean_sequence")return booleanSequence(envelope);
        if(operation->str=="model_electronics"){
            const auto* kind=request->find("kind");
            return kind&&kind->t==V::Str&&(kind->str=="cable_route"||kind->str=="pcb");
        }
        if(operation->str=="model_solid"){
            if(!op||op->t!=V::Str)return false;
            static constexpr const char* allowed[]{"box","sphere","cylinder","cone","torus","extrude","union","cut","common","hole","fillet","chamfer","transform","linear_pattern","circular_pattern","mirror","shell","draft","split_plane","curve_pattern","hole_pattern","holes_orchestrator","vertex_pull","split_line","rib","gusset","mount_pad","boss","screw_support","nut_seat","lid_lip","lid_groove","split_surface","split_tool"};
            for(const char* name:allowed)if(op->str==name)return true;return op->str=="offset";
        }
        if(operation->str=="model"){
            if(!op||op->t!=V::Str)return false;
            static constexpr const char* allowed[]{"surface_nurbs","surface_fill","extrude_surface","revolve_surface","sweep","loft","thicken","offset_surface","sew","surface_extract_face","surface_trim_plane","surface_trim_wire","surface_untrim","surface_extend","surface_mutual_trim","surface_repair","helix","curve","curve_interpolate","curve_analytic","surface_spline","curve_project_surface","intersection_curve","bridge"};
            for(const char* name:allowed)if(op->str==name)return true;return false;
        }
        return false;
    }
    static std::string producer(const fs::path& worker){
        using File=NativeProducerFile078B;
        auto& state=nativeProducerState078;auto& known=state.known;
        OpenPhase084A waitPhase("native.producer.sub_mutex_wait");
        std::lock_guard<std::mutex> lock(state.mutex);
        waitPhase.stop();OpenPhase084A listPhase("native.producer.sub_list");
        std::vector<fs::path> files{worker};
#ifdef _WIN32
        const auto directoryBefore=nativeProducerDirectory084A(worker.parent_path());
        for(const auto& candidate:fs::directory_iterator(worker.parent_path()))if(candidate.is_regular_file()){
            auto ext=candidate.path().extension().wstring();std::transform(ext.begin(),ext.end(),ext.begin(),::towlower);
            if(ext==L".dll")files.push_back(candidate.path());
        }
#endif
        std::sort(files.begin(),files.end());std::string identity="ark-native-result-v1\n";
        listPhase.stop();
#ifdef _WIN32
        // 084A: every listed file of this census is still held by this process
        // through its pin: a handle opened without FILE_SHARE_WRITE or
        // FILE_SHARE_DELETE. While it is open no handle can write, truncate,
        // rename, replace or delete that file, so a name in the same directory
        // object keeps its bytes and binding. The directory object (volume serial
        // and file ID, reparse points followed) must be identical before and
        // after this census, and the census itself (added/removed DLLs) must be
        // identical to the verified one; otherwise the full checks below run.
        auto pinned=[&]{return std::all_of(files.begin(),files.end(),[&](const fs::path& file){const auto found=known.find(file);return found!=known.end()&&found->second.pin;});};
        if(!directoryBefore.empty())if(const auto memo=state.verified.find(worker);memo!=state.verified.end()&&memo->second.directory==directoryBefore&&memo->second.files==files&&pinned()&&nativeProducerDirectory084A(worker.parent_path())==directoryBefore){OpenPhase084A reusePhase("native.producer.sub_verified_census");return memo->second.identity;}
#endif
        OpenPhase084A filesPhase("native.producer.sub_files");
        // 084A: three passes with the original per-file rules. Files are
        // measured and pinned in order, new or changed files are digested in
        // parallel (each already pinned, streamed with bounded memory), then
        // the known table and the identity are assembled in order.
        std::vector<NativeProducerPending084A> pending(files.size());
        for(size_t index=0;index<files.size();++index){const auto& file=files[index];auto& entry=pending[index];entry.time=fs::last_write_time(file);entry.bytes=fs::file_size(file);const auto found=known.find(file);
#ifdef _WIN32
            // Retain a read-only sharing handle alongside each measured digest.
            // Size/mtime alone cannot identify replaced producer bytes.
            HANDLE handle=CreateFileW(file.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
            if(handle==INVALID_HANDLE_VALUE)throw std::runtime_error("Cannot pin native cache producer");
            entry.pin=std::shared_ptr<void>(handle,[](void* value){CloseHandle(value);});BY_HANDLE_FILE_INFORMATION info{};
            if(!GetFileInformationByHandle(handle,&info))throw std::runtime_error("Cannot identify native cache producer");
            entry.fileIdentity=std::to_string(info.dwVolumeSerialNumber)+":"+std::to_string(info.nFileIndexHigh)+":"+std::to_string(info.nFileIndexLow);
#endif
            entry.measure=found==known.end()||found->second.time!=entry.time||found->second.bytes!=entry.bytes||found->second.identity!=entry.fileIdentity;
            if(!entry.measure)entry.digest=found->second.digest;
        }
        measureProducerFiles084A(files,pending);
        for(size_t index=0;index<files.size();++index){const auto& file=files[index];auto& entry=pending[index];
            // A table reset during this pass drops entries that were unchanged;
            // they are retained again with the digest of their pinned bytes.
            if(entry.measure||!known.count(file)){if(known.size()>=256)known.clear();known.insert_or_assign(file,File{entry.time,entry.bytes,entry.digest,entry.fileIdentity,std::move(entry.pin)});}
            identity+=utf8(file.filename())+":"+entry.digest+"\n";
        }
        auto result=nativeCacheDigest(identity);
#ifdef _WIN32
        // Record only a census verified file by file while the same directory
        // object stayed in place and every file remained pinned.
        if(!directoryBefore.empty()&&pinned()&&nativeProducerDirectory084A(worker.parent_path())==directoryBefore){if(state.verified.size()>=16&&!state.verified.count(worker))state.verified.clear();state.verified[worker]={directoryBefore,files,result};}
        else state.verified.erase(worker);
#endif
        return result;
    }
    NativeResultCache(const V& request,const fs::path& worker){
#ifndef _WIN32
        // Persistent reuse awaits custody of the actual ELF dependency closure.
        return;
#endif
        if(const char* enabled=std::getenv("ARK_NATIVE_RESULT_CACHE");enabled&&std::string(enabled)=="0")return;
        try{
            {OpenPhase084A phase("native.cache_identity.sub_producer");producerIdentity=producer(worker);}
            if(!pure(request))return;
            OpenPhase084A requestPhase("native.cache_identity.sub_request_digest");
#ifdef _WIN32
            directory=cacheDirectory();
#else
            if(const char* custom=std::getenv("ARK_NATIVE_CACHE_DIRECTORY");custom&&*custom)directory=fs::u8path(custom);
            else if(const char* cache=std::getenv("XDG_CACHE_HOME");cache&&*cache)directory=fs::u8path(cache)/"ark"/"native-v1";
            else if(const char* home=std::getenv("HOME");home&&*home)directory=fs::u8path(home)/".cache"/"ark"/"native-v1";
#endif
            if(directory.empty())return;
            V canonical=request;
            // CPU scheduling changes as the dependency frontier narrows. Bind
            // persistent geometry to the resolved inputs, not that transient
            // allowance, just as portable snapshot identity already does.
            canonical.obj.erase(std::remove_if(canonical.obj.begin(),canonical.obj.end(),[](const auto& field){return field.first=="native_threads";}),canonical.obj.end());
            canonicalRequest(canonical);
            const auto encoded=canonical.dump();
            resolvedRequestIdentity=nativeCacheDigest("ark-resolved-native-request-v1\n"+encoded);
            key=nativeCacheDigest(producerIdentity+"\n"+encoded);entry=directory/(key+".arknative");
        }catch(...){entry.clear();}
        // 084A: one cacheable request per resolved key runs at a time in this
        // process. An identical request that arrives while it runs waits, then
        // follows the unchanged path (local lookup, staged saved result,
        // evaluation, store) and so sees what a serial order would: normally
        // the entry that the first one stored. Concurrent identical requests
        // previously raced for one staged saved result, so one was restored
        // and the other evaluated fresh, and which one depended on timing.
        // Waiting never holds native admission and stays cancellable; a
        // request never waits on its own key (native requests do not nest).
        if(!entry.empty()){
            auto& flights=nativeRequestFlights084A;std::unique_lock<std::mutex> lock(flights.mutex);
            while(flights.keys.count(key)){if(nativeCancelled())throw std::runtime_error(nativeCancelText);flights.done.wait_for(lock,std::chrono::milliseconds(50));}
            flights.keys.insert(key);flight.key=key;
        }
    }
    static bool checkedPayload(const std::string& expectedKey,const std::string& bytes,std::string& payload,std::string& payloadDigest){
        try{
            constexpr char magic[]="ARK-NATIVE-CACHE1\n";constexpr size_t start=sizeof(magic)-1,prefix=start+130;
            if(expectedKey.size()!=64||bytes.size()>maxEntry||bytes.size()<prefix||bytes.compare(0,start,magic)||bytes.compare(start,64,expectedKey)||bytes[start+64]!='\n'||bytes[prefix-1]!='\n')return false;
            payload=bytes.substr(prefix);payloadDigest=bytes.substr(start+65,64);
            return nativeCacheDigest(payload)==payloadDigest;
        }catch(...){return false;}
    }
    static bool decodePayload(const std::string& payload,V& value){
        try{
            checkDocumentJsonRead072(payload); // optional stored cache; resource rejection is a cache miss
            V result;if(!arkjson::parse(payload,result)||result.t!=V::Obj||result.find("error"))return false;
            const auto* local=result.find("native_cache_producer_local");if(!local||local->t!=V::Bool||!local->b)return false;
            const auto* report=result.find("report"),*brep=result.find("brep_base64"),*topology=result.find("topology");
            if(!report||!report->find("brep_valid")||!report->find("brep_valid")->b||!brep||brep->t!=V::Str||!topology||!topology->find("brep_sha256"))return false;
            value=std::move(result);return true;
        }catch(...){return false;}
    }
    static bool decode(const std::string& expectedKey,const std::string& bytes,V& value){
        std::string payload,digest;return checkedPayload(expectedKey,bytes,payload,digest)&&decodePayload(payload,value);
    }
    // Total bytes kept on disk. One metre-scale freeform document can need
    // hundreds of MiB, so the default retains several of them; 64 MiB..64 GiB.
    static uintmax_t capacityBytes(){
        uintmax_t megabytes=2048;
        if(const char* value=std::getenv("ARK_NATIVE_CACHE_MAX_MB")){char* end=nullptr;const long long requested=std::strtoll(value,&end,10);if(end!=value&&!*end&&requested>=64&&requested<=65536)megabytes=(uintmax_t)requested;}
        return megabytes*1024u*1024u;
    }
    bool lookup(V& value)const{
        if(entry.empty())return false;
        try{
            if(!fs::is_regular_file(entry)||fs::file_size(entry)>maxEntry)return false;
            std::string payload,payloadDigest;if(!checkedPayload(key,read(entry),payload,payloadDigest))return false;
            if(!NativeDecodedCache070::lookup(entry,payloadDigest,value)){
                if(!decodePayload(payload,value))return false;
                // Retention is optional. Memory pressure must not turn an
                // already authenticated disk hit into another kernel rebuild.
                try{NativeDecodedCache070::retain(entry,payloadDigest,value);}catch(...){}
            }
            // Eviction removes the least recently used entries, not merely the
            // oldest written: a hit refreshes the entry's time.
            std::error_code ignored;fs::last_write_time(entry,fs::file_time_type::clock::now(),ignored);identifyNativeResult074(key,payloadDigest,producerIdentity);return true;
        }catch(...){return false;}
    }
    V identified(V result)const{
        if(!entry.empty()){
            result.set("native_cache_key",V::makeStr(key));
            V provenance=V::makeObj();provenance.set("schema",V::makeNum(1));provenance.set("resolved_request_sha256",V::makeStr(resolvedRequestIdentity));provenance.set("producer_sha256",V::makeStr(producerIdentity));result.set("native_cache_provenance",std::move(provenance));
        }
        return result;
    }
    void store(const V& result)const{
        const auto* local=result.find("native_cache_producer_local");
        if(entry.empty()||!local||local->t!=V::Bool||!local->b||result.find("error")||!result.find("brep_base64"))return;
        fs::path temporary;
        try{
            const auto payload=result.dump();if(payload.size()+148>maxEntry)return;const auto payloadDigest=nativeCacheDigest(payload);identifyNativeResult074(key,payloadDigest,producerIdentity);
            fs::create_directories(directory);
            static std::atomic<unsigned long long> sequence{0};temporary=entry;temporary+="."+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+"-"+std::to_string(sequence++)+".tmp";
            {std::ofstream file(temporary,std::ios::binary|std::ios::trunc);file<<"ARK-NATIVE-CACHE1\n"<<key<<'\n'<<payloadDigest<<'\n';file.write(payload.data(),(std::streamsize)payload.size());if(!file)throw std::runtime_error("Native cache write failed");}
#ifdef _WIN32
            if(!MoveFileExW(temporary.c_str(),entry.c_str(),MOVEFILE_REPLACE_EXISTING))throw std::runtime_error("Native cache publication failed");
#else
            fs::rename(temporary,entry);
#endif
            trimAfterStore(directory,entry,payload.size()+148);
        }catch(...){if(!temporary.empty()){std::error_code error;fs::remove(temporary,error);}}
    }
    // Bound only our own flat cache entries; never traverse or remove caller
    // documents, directories or unrelated cache contents.
    //
    // 084A: the scan visits every entry (about 18 ms at the 8192-entry bound on
    // the 084A test machine), and it previously ran after every store, on the
    // feature's critical path. A full cache then evicted one entry per store.
    // The process now keeps the last scan's totals plus its own later stores.
    // While that estimate stays within both bounds, no entry would be evicted
    // and the scan is skipped. When a bound is exceeded, the same scan evicts
    // the same least-recently-used entries (current file times, never the entry
    // just written) down to a low-water mark 1/32 below each bound, so the next
    // stores need no scan. Every 256th store rescans to account for other
    // processes sharing the directory. The bound remains a disk-use ceiling for
    // this cache, re-established at each scan; geometry never depends on it.
    static void trimAfterStore(const fs::path& directory,const fs::path& written,uintmax_t writtenBytes){
        constexpr size_t maxEntries=8192,rescanStores=256;
        auto& state=nativeCacheTrimState084A;const auto capacity=capacityBytes();
        {
            std::lock_guard<std::mutex> lock(state.mutex);
            if(state.known&&state.directory==directory){
                state.bytes+=writtenBytes;++state.entries;++state.stores;
                if(state.scanning)return; // the running scan re-establishes the totals
                if(state.bytes<=capacity&&state.entries<=maxEntries&&state.stores<rescanStores)return;
            }
            if(state.scanning)return;
            state.scanning=true;
        }
        // A failed scan leaves the totals unknown, so the next store rescans.
        struct Done {NativeCacheTrimState084A& state;bool known=false;fs::path directory;uintmax_t bytes=0;size_t entries=0;
            ~Done(){std::lock_guard<std::mutex> lock(state.mutex);state.scanning=false;state.known=false;if(known)try{state.directory=directory;state.bytes=bytes;state.entries=entries;state.stores=0;state.known=true;}catch(...){}}} done{state};
        struct Item {fs::path path;fs::file_time_type time;uintmax_t bytes;};std::vector<Item> entries;uintmax_t total=0;
        for(const auto& file:fs::directory_iterator(directory))if(file.is_regular_file()&&!file.is_symlink()){
            const auto name=file.path().filename().string();if(name.size()!=74||name.substr(64)!=".arknative"||name.substr(0,64).find_first_not_of("0123456789abcdef")!=std::string::npos)continue;
            auto size=file.file_size();entries.push_back({file.path(),file.last_write_time(),size});total+=size;
        }
        std::sort(entries.begin(),entries.end(),[](const Item& a,const Item& b){return a.time<b.time;});size_t count=entries.size();
        if(total>capacity||count>maxEntries){
            const uintmax_t lowBytes=capacity-capacity/32;const size_t lowEntries=maxEntries-maxEntries/32;
            for(const auto& item:entries){if(item.path==written)continue;if(total<=lowBytes&&count<=lowEntries)break;std::error_code error;if(fs::remove(item.path,error)){total-=item.bytes;--count;}}
        }
        done.known=true;done.directory=directory;done.bytes=total;done.entries=count;
    }
};
