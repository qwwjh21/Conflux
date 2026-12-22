#include <cfx/core/ThreadPool.hpp>

namespace {

std::size_t defaultThreadCount() noexcept
{
    const unsigned int count = std::thread::hardware_concurrency();
    return count == 0 ? 1 : count;
}

}  // 匿名命名空间

cfx::ThreadPool::ThreadPool()
    : ThreadPool(defaultThreadCount())
{
}

cfx::ThreadPool::ThreadPool(std::size_t threadCount)
    : mThreadCount(threadCount)
{
    if (threadCount == 0)
    {
        throw std::invalid_argument("ThreadPool threadCount must be greater than 0.");
    }

    try
    {
        mWorkers.reserve(threadCount);

        for (std::size_t i = 0; i < threadCount; ++i)
        {
            mWorkers.emplace_back([this]() { workerLoop(); });
        }
    }
    catch (...)
    {
        // 创建线程失败时，需要通知已经创建的线程退出。
        {
            std::lock_guard<std::mutex> lock(mMutex);
            mStopping = true;
        }

        mCondition.notify_all();

        // 等待已经创建的线程全部退出。
        for (auto& worker : mWorkers)
        {
            if (worker.joinable())
            {
                worker.join();
            }
        }

        throw;
    }
}

cfx::ThreadPool::~ThreadPool()
{
    {
        std::lock_guard<std::mutex> lock(mMutex);
        mStopping = true;
    }

    mCondition.notify_all();

    for (auto& worker : mWorkers)
    {
        if (worker.joinable())
        {
            worker.join();
        }
    }
}

std::size_t cfx::ThreadPool::threadCount() const noexcept
{
    return mThreadCount;
}

void cfx::ThreadPool::workerLoop()
{
    while (true)
    {
        std::function<void()> task;

        {
            std::unique_lock<std::mutex> lock(mMutex);
            mCondition.wait(lock, [this] {
                return mStopping || !mTasks.empty();
            });

            if (mStopping && mTasks.empty())
            {
                return;
            }

            task = std::move(mTasks.front());
            mTasks.pop();
        }

        task();
    }
}
