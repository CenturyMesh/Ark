// One sleeping numerical worker per Studio. A running solve owns its immutable
// gesture baseline. New pointer samples replace the pending coordinate; the
// UI thread alone publishes matrices, cable buffers and the final transaction.
class JointPoseWorker088 {
public:
    struct Result {u64 gesture=0,sequence=0;double delta=0;AssemblyManipulationPreview pose;std::string error;};
    JointPoseWorker088():thread_([this]{run();}){}
    ~JointPoseWorker088(){stop();}
    void submit(u64 gesture,u64 sequence,double delta,const std::shared_ptr<AssemblyManipulationPath>& path,HWND window){
        std::lock_guard lock(mutex_);
        if(stopping_)throw std::runtime_error("Joint worker is closing");
        active_=gesture;pending_=Job{gesture,sequence,delta,path,window};changed_.notify_one();
    }
    std::optional<Result> take(u64 gesture){
        std::lock_guard lock(mutex_);
        if(!ready_||ready_->gesture!=gesture)return {};
        return std::exchange(ready_,{});
    }
    Result wait(u64 gesture,u64 sequence){
        std::unique_lock lock(mutex_);
        finished_.wait(lock,[&]{return stopping_||active_!=gesture||(ready_&&ready_->gesture==gesture&&ready_->sequence==sequence);});
        if(stopping_||active_!=gesture)throw std::runtime_error("Joint preview was cancelled");
        auto result=std::move(*ready_);ready_.reset();return result;
    }
    void cancel(u64 gesture){
        std::lock_guard lock(mutex_);
        if(active_!=gesture)return;
        active_=0;pending_.reset();ready_.reset();finished_.notify_all();
    }
    void stop(){
        {std::lock_guard lock(mutex_);stopping_=true;pending_.reset();changed_.notify_all();finished_.notify_all();}
        if(thread_.joinable())thread_.join();
    }
private:
    struct Job {u64 gesture,sequence;double delta;std::shared_ptr<AssemblyManipulationPath> path;HWND window;};
    std::mutex mutex_;std::condition_variable changed_,finished_;
    bool stopping_=false;u64 active_=0;
    std::optional<Job> pending_;std::optional<Result> ready_;std::thread thread_;
    void run(){
        for(;;){
            std::unique_lock lock(mutex_);
            changed_.wait(lock,[&]{return stopping_||pending_.has_value();});
            if(stopping_)return;
            auto job=std::move(*pending_);pending_.reset();lock.unlock();
            Result result;result.gesture=job.gesture;result.sequence=job.sequence;result.delta=job.delta;
            try{
                if(!job.path->previewPose(job.delta,result.pose,result.error)&&result.error.empty())result.error="Joint preview failed";
            }catch(const std::exception& e){result.error=e.what();}
            lock.lock();
            if(!stopping_&&active_==job.gesture){
                ready_=std::move(result);finished_.notify_all();
                PostMessageW(job.window,WM_APP+47,0,0);
            }
        }
    }
};

static std::unique_ptr<JointPoseWorker088> g_jointWorker088;
static u64 g_jointGestureSerial088=0;
static bool g_testJointPipeline088=false;
static void cancelJointWork088(u64 token){if(token&&g_jointWorker088)g_jointWorker088->cancel(token);}
static void shutdownJointWork088(){if(g_jointWorker088)g_jointWorker088.reset();}
static void submitJointWork088(ComponentMove& move,double delta){
    if(!g_jointWorker088)g_jointWorker088=std::make_unique<JointPoseWorker088>();
    if(!move.workerToken)move.workerToken=++g_jointGestureSerial088;
    move.requestedDelta=delta;
    g_jointWorker088->submit(move.workerToken,++move.requestSequence,delta,move.path,g_window);
}
