#pragma once

#include <condition_variable>
#include <cstddef>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <queue>
#include <stdexcept>
#include <thread>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace cfx {

// 固定大小线程池 v1：互斥量 + 条件变量 + std::function 任务队列。
//
// 任务通过 submit() 提交并立即返回 std::future。callable 与参数按值
// decay-copy 进任务（需要引用语义请用 std::ref）；结果的传递与异常传播
// 遵循 std::async / std::packaged_task 的规则：任务抛出的异常保存在
// future 中，由 get() 重新抛出，工作线程继续处理后续任务。
//
// 析构语义：不再接收新任务，排空队列中所有已提交任务并等待正在执行的
// 任务完成，然后退出并 join 全部工作线程。析构可能阻塞，耗时取决于已提交
// 任务。工作线程数必须 >= 1；构造时传 0 抛 std::invalid_argument；默认构造
// 使用 std::thread::hardware_concurrency()，若返回 0 则取 1。
//
// 不可拷贝。允许在工作线程的任务里再次 submit（不要等待依赖自身才能执行
// 的任务，否则会因线程饥饿死锁）。
class ThreadPool {
public:
    ThreadPool();
    explicit ThreadPool(std::size_t threadCount);
    ~ThreadPool();

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    // 提交可调用对象与参数；结果由返回的 future 提供。
    // 若线程池已进入停止状态，抛出 std::runtime_error。
    template <class Fn, class... Args>
    [[nodiscard]] std::future<std::invoke_result_t<std::decay_t<Fn>, std::decay_t<Args>...>>
    submit(Fn&& fn, Args&&... args)
    {
        using ResultType =
            std::invoke_result_t<std::decay_t<Fn>, std::decay_t<Args>...>;

        // 将任务包装成 packaged_task，负责保存返回值和异常。
        auto task = std::make_shared<std::packaged_task<ResultType()>>(
            [func = std::decay_t<Fn>(std::forward<Fn>(fn)),
             params = std::make_tuple(std::forward<Args>(args)...)]() mutable -> ResultType
            {
                return std::apply(
                    [&func](auto&&... unpackedArgs) -> ResultType
                    {
                        return std::invoke(
                            func,
                            std::forward<decltype(unpackedArgs)>(unpackedArgs)...);
                    },
                    std::move(params));
            });

        // 获取 future。
        std::future<ResultType> result = task->get_future();

        {
            std::lock_guard<std::mutex> lock(mMutex);

            // 线程池已经停止，不允许继续提交任务。
            if (mStopping)
            {
                throw std::runtime_error("ThreadPool has stopped.");
            }

            // 放入任务队列。
            mTasks.emplace([task]() { (*task)(); });
        }

        // 通知一个工作线程。
        mCondition.notify_one();

        return result;
    }

    [[nodiscard]] std::size_t threadCount() const noexcept;

private:
    // 工作线程执行入口。
    void workerLoop();

    // 保护线程池状态与任务队列。
    std::mutex mMutex;

    // 通知工作线程有新任务或线程池停止。
    std::condition_variable mCondition;

    // 待执行任务队列。
    std::queue<std::function<void()>> mTasks;

    // 是否停止接收新任务。
    bool mStopping = false;

    // 工作线程。
    std::vector<std::thread> mWorkers;

    // 固定线程数量。
    std::size_t mThreadCount = 0;
};

}  // 命名空间 cfx
