# 01 · 1.1 RAII 与线程生命周期（进行中）

> 状态：已完成（2026-12-22 复盘通过）。17/17 用例、57 断言；MSVC Debug/Release、GCC + `-Werror`，每种配置连跑 15 次无失败。

## 本单元实现的两个文件

1. `include/cfx/core/ScopeGuard.hpp` —— header-only 的 `ScopeGuard<Fn>` 与 `makeScopeGuard`
2. `include/cfx/core/JoiningThread.hpp`（构造函数模板在头文件）+ `src/core/JoiningThread.cpp`（非模板成员）

测试：`tests/core/TestScopeGuard.cpp`、`tests/core/TestJoiningThread.cpp`。

## ScopeGuard 契约

- 析构：仅当 `active` 时调用一次 `fn`；析构函数 `noexcept`。回调抛异常离开析构函数会 `std::terminate`，契约要求回调不抛。
- `dismiss()`：置为非激活，幂等，不调用回调。
- `invoke()`：若仍激活，先置为非激活再调用 `fn`；回调抛异常时对象保持非激活（不会在析构时二次调用）。`noexcept` 规格按头文件里的条件。
- 移动构造：转移回调与激活状态，源对象变为非激活；在 moved-from 对象上调用 `dismiss()` / `invoke()` / 析构都必须安全，且不得再执行回调。
- 删除拷贝构造、拷贝赋值、移动赋值（为什么删移动赋值，复盘时讨论）。
- 移动构造的 `noexcept` 随 `Fn` 的移动构造而定。
- `makeScopeGuard(fn)`：接受任意可调用对象（含 move-only lambda、左值/右值），用 `std::decay_t` 存放并返回对应 `ScopeGuard`。支持 CTAD：`ScopeGuard guard{[&]{ ... }};`。
- 测试里还有一个 `NoexceptCallable` 的 traits 断言组，注意 `invoke()` 的 `noexcept` 条件要与声明一致。

## JoiningThread 契约

- 构造 `JoiningThread(fn, args...)` 对标 `std::thread` / `std::jthread`：
  - `fn` 与 `args` 按值（decay-copy）进入线程，调用时以右值传入（引用传参请显式用 `std::ref` 或指针，和 `std::thread` 一致）。
  - 若 `fn` 能以 `(std::stop_token, Args...)` 调用，则把本对象 `stopSource` 的 token 作为第一个参数注入；否则按 `(Args...)` 调用。
  - 构造函数模板不得劫持拷贝/移动构造（头文件已有 `requires`）。
- 析构：若底层线程 `joinable()`，先 `requestStop()` 再 `join()`；绝不 `detach`；析构 `noexcept`。
- `requestStop()`：传递停止请求，幂等；对默认构造、已 join、moved-from 对象安全。
- `join()`：等待线程自然结束，**不**发出停止请求；幂等——非 joinable 时直接返回，不抛异常。
- `joinable()` / `getId()` / `getStopToken()`：与底层状态一致；非 joinable 时 `getId()` 为默认构造的 `std::thread::id`。
- 移动构造：转移线程与停止状态；源对象 `joinable() == false`，之后在源上 `requestStop()` / `join()` 不得影响已移出的线程。
- 移动赋值：若目标原有线程仍 `joinable()`，必须先 `requestStop() + join()` 收尾，再接管源；自移动安全；整体 `noexcept`。
- 类型特征：不可拷贝、可移动且移动构造/赋值 `noexcept`（测试中有 `static_assert`）。

## 实现提示（想清楚再写，不直接给答案）

- `JoiningThread` 的 worker lambda 不要捕获 `this`：对象可以被移动，源对象析构后 `this` 悬空；应该捕获 token 的值副本（`stop_token` 共享同一 stop state，很轻）。
- 只传 `stop_token` 不够：`requestStop` 要作用在本对象持有的 `stop_source` 上，移动时要连 `stopSource` 一起转移，否则移动后无法停止线程。
- 底层用 `std::thread` 时，对一个仍 joinable 的 `std::thread` 赋值或析构会直接 `std::terminate`，所以移动赋值、析构必须先自行收尾。
- 析构顺序不能反：先 `requestStop()` 再 `join()`，否则一个靠 `stop_token` 退出的循环永远等不到停止请求。
- 构造函数模板的参数转发与 `if constexpr` 分支小心最低求值规则：`if constexpr` 的分支条件必须是编译期常量，`std::invoke` 所在分支只在可调用时才实例化。
- `if constexpr` 判定“能否带 token 调用”时，注意 `Fn` / `Args` 可能是引用类型，用 `std::decay_t` 或 lambda 捕获后的实际类型去判断。
- 参数包捕获（C++20 允许 init-capture 里展开 `...args = std::forward<Args>(args)`）或者用 `std::tuple + std::apply`，两种都行，选你能解释清楚的。

## 运行命令

```bash
cmake --preset msvc
cmake --build --preset msvc-debug
ctest --preset msvc-debug
cmake --build --preset msvc-release
ctest --preset msvc-release
```

GCC 侧现成的构建目录（配置时已开 `CFX_WARNINGS_AS_ERRORS=ON`）：

```bash
cmake --build build/gcc-debug
ctest --test-dir build/gcc-debug --output-on-failure
```

当前状态：已通过（见文首状态）。

## 完成后我会抽查的问题

1. 为什么 `ScopeGuard` 删掉 move assignment，而不是实现它？如果实现，赋值表达式里的旧守卫应该执行还是丢弃，异常怎么处理？
2. `invoke()` 为什么要在调用前先置为非激活？如果在调用后才置，会发生什么？
3. 如果 worker lambda 捕获了 `this`，`JoiningThread` 被移动后会发生什么？为什么捕获 token 副本没事？
4. `JoiningThread` 的析构里 `requestStop()` 和 `join()` 顺序能否颠倒？如果用户回调不检查 `stop_token`，析构会怎样，这算 bug 还是契约？
5. 用 `std::jthread` 实现同样接口可以少写哪些代码？它的 `join()` / 析构语义和我们的契约有哪些差异？
6. 移动赋值里的自移动为什么必须处理？若 `target = std::move(source)` 时 `target` 有活跃线程且 `source` 就是 `target`，不处理会怎样？

## 复盘补记（2026-12-22）

- 口述通过：`ScopeGuard` 删除移动赋值不是不能实现，而是必须明确“覆盖旧守卫”时旧回调怎么处理；通用工具类保留删除更干净。`invoke()` 先置非激活再回调，保证回调重入或抛异常时不会重复执行。`JoiningThread` 移动赋值前必须先收尾旧线程，否则丢失对旧线程的管理，甚至触发 `std::terminate`；自移动要单独判 `this == &other`。析构先请求停止再等待属于协作式取消而非强制终止，回调不检查停止请求时析构可能一直阻塞，这是契约边界。
- 第 5 题要点：自实现覆盖了 `std::jthread` 的大部分机制（`stop_source`/`stop_token` 传递、decay-copy 参数、条件注入 token、移动与析构语义），可以直接换成“薄包 `std::jthread`”；差异在于本封装 `join()` 幂等（非 joinable 直接返回，而 `jthread::join()` 会抛 `std::system_error`）、`requestStop()` 返回 `void`、构造约束更宽。自写的价值在于亲手处理 token 生命周期与移动语义，生产代码用 `std::jthread` 更省事。
