#include "physics/ParallelFor.hpp"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

namespace gravity {
namespace {

// Not OpenMP, because Visual Studio's version needs a DLL that a clean PC does not have.
class WorkerPool {
public:
    WorkerPool() {
        const unsigned cores = std::max(1u, std::thread::hardware_concurrency());
        for (unsigned i = 1; i < cores; ++i) threads_.emplace_back([this] { serve(); });
    }

    ~WorkerPool() {
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            stop_ = true;
        }
        wake_.notify_all();
        for (std::thread& t : threads_) t.join();
    }

    void run(int count, int grain, int maxThreads, const std::function<void(int, int)>& work) {
        const int helpers = maxThreads > 0 ? maxThreads - 1 : static_cast<int>(threads_.size());
        const std::unique_lock<std::mutex> turn(turn_, std::try_to_lock);
        if (helpers == 0 || count <= grain || !turn) {  // one job at a time; a second caller does its own work
            work(0, count);
            return;
        }
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            work_ = &work;
            count_ = count;
            grain_ = grain;
            next_ = 0;
            places_ = helpers;
            ++job_;
        }
        wake_.notify_all();
        takeRanges();
        std::unique_lock<std::mutex> lock(mutex_);
        places_ = 0;  // threads that wake up only now have nothing left to do
        idle_.wait(lock, [this] { return busy_ == 0; });
    }

private:
    void takeRanges() {
        for (int first; (first = next_.fetch_add(grain_)) < count_;) (*work_)(first, std::min(first + grain_, count_));
    }

    void serve() {
        unsigned long long done = 0;
        std::unique_lock<std::mutex> lock(mutex_);
        for (;;) {
            wake_.wait(lock, [&] { return stop_ || (places_ > 0 && job_ != done); });
            if (stop_) return;
            done = job_;
            --places_;
            ++busy_;
            lock.unlock();
            takeRanges();
            lock.lock();
            if (--busy_ == 0) idle_.notify_one();
        }
    }

    std::mutex turn_, mutex_;  // mutex_ guards everything below but next_
    std::condition_variable wake_, idle_;
    const std::function<void(int, int)>* work_ = nullptr;
    int count_ = 0, grain_ = 1, places_ = 0, busy_ = 0;
    unsigned long long job_ = 0;
    bool stop_ = false;
    std::atomic<int> next_{0};
    std::vector<std::thread> threads_;
};

}

void ParallelFor(int count, int grain, int maxThreads, const std::function<void(int, int)>& work) {
    static WorkerPool pool;
    pool.run(count, grain, maxThreads, work);
}

}
