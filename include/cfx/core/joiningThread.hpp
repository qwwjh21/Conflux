#pragma once

#include <concepts>
#include <functional>
#include <stop_token>
#include <thread>
#include <tuple>
#include <type_traits>
#include <utility>

namespace cfx {

// 不可 detach 的线程封装：析构时先请求停止，再 join。
//
// 协作式取消使用 std::stop_token。若可调用对象能以
// (std::stop_token, Args...) 调用，则注入 token；否则只传 Args...。
//
// join() 等待线程自然结束，不发出停止请求；requestStop() 与 join() 幂等，
// 对 moved-from 对象同样安全。析构顺序为先 requestStop() 再 join()。
class JoiningThread {
public:
    JoiningThread() noexcept = default;
    ~JoiningThread() noexcept;

    JoiningThread(const JoiningThread&) = delete;
    JoiningThread& operator=(const JoiningThread&) = delete;
    JoiningThread(JoiningThread&& other) noexcept;
    JoiningThread& operator=(JoiningThread&& other) noexcept;

    template <class Fn, class... Args>
        requires (!std::same_as<std::remove_cvref_t<Fn>, JoiningThread>)
    explicit JoiningThread(Fn&& fn, Args&&... args)
    {
        using FnType = std::decay_t<Fn>;
        using ArgsType = std::tuple<std::decay_t<Args>...>;

        const std::stop_token token = stopSource.get_token();

        worker = std::thread(
            [func = FnType(std::forward<Fn>(fn)),
             argsTuple = ArgsType(std::forward<Args>(args)...),
             token]() mutable
            {
                std::apply(
                    [&](auto&&... unpackedArgs)
                    {
                        if constexpr (std::is_invocable_v<FnType&, std::stop_token,
                                                          decltype(unpackedArgs)...>)
                        {
                            // 优先注入 stop_token
                            std::invoke(
                                func,
                                token,
                                std::forward<decltype(unpackedArgs)>(unpackedArgs)...);
                        }
                        else
                        {
                            // 普通函数调用
                            std::invoke(
                                func,
                                std::forward<decltype(unpackedArgs)>(unpackedArgs)...);
                        }
                    },
                    std::move(argsTuple));
            });
    }

    // 传递停止请求；幂等，对空对象与 moved-from 对象安全。
    void requestStop() noexcept;

    // 等待线程自然结束，不发出停止请求；非 joinable 时直接返回。
    void join();

    [[nodiscard]] bool joinable() const noexcept;
    [[nodiscard]] std::stop_token getStopToken() const noexcept;
    [[nodiscard]] std::thread::id getId() const noexcept;

private:
    std::thread worker;
    std::stop_source stopSource;
};

}  // 命名空间 cfx
