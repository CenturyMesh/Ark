#pragma once
// 084A: optional, read-only phase observer for document-open diagnostics.
// No sink is installed by default; a timer then reads no clock and records
// nothing. Installing a sink never changes document state, validation or
// ordering: it only receives elapsed wall time per named phase. Phases that
// run on several threads are reported per call and summed by the sink.
#include <atomic>
#include <chrono>

namespace ark {
struct OpenPhaseSink084A {
    virtual ~OpenPhaseSink084A()=default;
    // Must be thread-safe; called from any thread that executes a phase.
    virtual void phase(const char* name,double milliseconds) noexcept=0;
};
inline std::atomic<OpenPhaseSink084A*> openPhaseSink084A{nullptr};
class OpenPhase084A {
    OpenPhaseSink084A* sink_;
    const char* name_;
    std::chrono::steady_clock::time_point start_{};
public:
    explicit OpenPhase084A(const char* name) noexcept:sink_(openPhaseSink084A.load(std::memory_order_acquire)),name_(name){if(sink_)start_=std::chrono::steady_clock::now();}
    OpenPhase084A(const OpenPhase084A&)=delete;
    OpenPhase084A& operator=(const OpenPhase084A&)=delete;
    void stop() noexcept{if(!sink_)return;sink_->phase(name_,std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start_).count());sink_=nullptr;}
    ~OpenPhase084A(){stop();}
};
}
