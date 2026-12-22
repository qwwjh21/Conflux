#pragma once

#include <functional>
#include <type_traits>
#include <utility>

namespace cfx {

// 作用域守卫：离开作用域时执行一次可调用对象，除非已 dismiss 或已 invoke。
//
// 不可拷贝、可移动构造；有意删除移动赋值——给一个仍激活的守卫赋值，要么
// 静默丢弃清理动作，要么在赋值表达式里执行清理，语义都很出人意料。
// 通过 makeScopeGuard() 或 CTAD 创建（如 ScopeGuard guard{[&]{ ... }};）。
//
// 析构函数为 noexcept；回调不得让异常逃逸，否则会触发 std::terminate。
template <class Fn>
class ScopeGuard {
public:
    explicit ScopeGuard(Fn fn) noexcept(std::is_nothrow_move_constructible_v<Fn>)
        : fn(std::move(fn))
        , active(true)
    {
    }

    ScopeGuard(const ScopeGuard&) = delete;
    ScopeGuard& operator=(const ScopeGuard&) = delete;
    ScopeGuard& operator=(ScopeGuard&&) = delete;

    ScopeGuard(ScopeGuard&& other) noexcept(std::is_nothrow_move_constructible_v<Fn>)
        : fn(std::move(other.fn))
        , active(other.active)
    {
        other.active = false;
    }

    ~ScopeGuard() noexcept
    {
        if (active)
        {
            active = false;
            std::invoke(fn);
        }
    }

    // 取消执行，不调用回调；幂等。
    void dismiss() noexcept
    {
        active = false;
    }

    // 若仍激活则立即调用回调，并置为非激活。调用前先取消激活，
    // 因此即使回调抛异常，析构时也不会二次调用。
    void invoke() noexcept(std::is_nothrow_invocable_v<Fn&>)
    {
        if (active)
        {
            active = false;
            std::invoke(fn);
        }
    }

    [[nodiscard]] bool isActive() const noexcept
    {
        return active;
    }

private:
    Fn fn;
    bool active;
};

template <class Fn>
[[nodiscard]] ScopeGuard<std::decay_t<Fn>> makeScopeGuard(Fn&& fn)
{
    return ScopeGuard<std::decay_t<Fn>>(std::forward<Fn>(fn));
}

}  // 命名空间 cfx
