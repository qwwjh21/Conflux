# 02 · 1.2 阻塞线程池 v1（进行中）

> 状态：已完成（2026-12-22；复盘参考答案初版见文末）。30/30 用例、98 断言；MSVC Debug/Release、MSVC `/WX`、GCC + `-Werror`，每种配置连跑 15 次无失败。

## 你要实现的两个文件

1. `include/cfx/core/ThreadPool.hpp` —— 补私有成员与所需标准头文件；在头文件末尾（或类内）定义 `submit` 模板
2. `src/core/ThreadPool.cpp` —— 非模板成员：默认构造、`ThreadPool(size_t)`、析构、`threadCount`

测试：`tests/core/TestThreadPool.cpp`（13 个用例）。公共 API 签名与测试不要改；认为契约有问题先讨论。

## 契约

- **构造**
  - `ThreadPool()`：工作线程数取 `std::thread::hardware_concurrency()`，返回 0 时取 1。
  - `ThreadPool(std::size_t threadCount)`：`threadCount == 0` 抛 `std::invalid_argument`；否则启动对应数量的工作线程。
  - 若创建工作线程过程中抛异常（例如线程数过多、资源不足），必须收尾已创建的线程后再把异常抛出，不能泄漏或让 `std::thread` 析构时 `std::terminate`。
- **submit(fn, args...)**
  - 立即返回 `std::future<R>`，其中 `R = std::invoke_result_t<std::decay_t<Fn>, std::decay_t<Args>...>`；不阻塞等待任务完成。
  - `fn` 与参数按值 decay-copy，调用时作为右值传给可调用对象；需要引用语义由调用方显式 `std::ref`。支持 move-only 可调用对象、move-only 参数、move-only 返回值。
  - 任务内抛出的异常保存在 future 中，由 `get()` 重新抛出；工作线程不能因此退出或卡死，后续任务必须继续执行。
  - 允许在工作线程的任务里再次 `submit`，但任务不能等待“只有自己才能执行”的工作（线程饥饿死锁，属调用方责任）。
- **threadCount()**：返回工作线程数，构造后不变。
- **析构**
  - 不再接受新任务；把队列中所有已提交任务以及正在运行的任务全部执行完，再退出工作线程并 join 全部线程。
  - 析构可能阻塞，耗时取决于已提交任务；不能丢任务，不能让 future 变成 `broken_promise`。
- **不可拷贝**（拷贝构造/拷贝赋值删除）。

## 验收用例（13 个）

`ThreadPool validates its thread count and reports it`、`submit runs a callable and returns its result`、`submit accepts plain function pointers`、`submit supports move-only callables, arguments and results`、`submit decays arguments; std::ref shares caller state`、`task exceptions are rethrown from future and the worker survives`、`tasks execute on worker threads rather than the caller`、`ThreadPool runs tasks concurrently across its workers`、`many concurrent tasks each run exactly once with the right result`、`a worker task can submit nested work and wait for it`、`destructor drains queued tasks before workers exit`、`destructor blocks until the running task finishes`、`ThreadPool is non-copyable`。

其中两个析构用例用了你 1.1 写的 `ScopeGuard` 与 `JoiningThread`；ctest 已给测试加 60 秒超时，嵌套提交用例如果卡死会被判超时失败。

## 实现提示（不是答案）

- 状态骨架：`std::queue<std::function<void()>>` 任务队列、`std::mutex`、`std::condition_variable`、`bool` 停止标志、工作线程容器。记得在头文件里补 `<mutex>`、`<condition_variable>`、`<queue>` 等。
- 工作线程循环：`unique_lock` 上 `cv.wait(lock, 谓词)`，谓词必须同时覆盖“停止标志”和“队列非空”；被唤醒后在锁内取任务，**解锁之后**再执行任务（否则任务里再 `submit` 或并行执行都会出问题）。
- `std::packaged_task<R()>` 是 move-only，`std::function` 要求可拷贝：典型做法是用 `std::shared_ptr<std::packaged_task<R()>>` 包一层，lambda 捕获这个 `shared_ptr` 放进 `std::function<void()>`。先 `get_future()` 再把任务入队，最后返回 future。`packaged_task` 被销毁时会自动给未执行的 future 设 `broken_promise`，所以别让它意外析构。
- `submit` 模板：完美转发 + `std::decay_t` 存值；把 `fn` 与 `args...` 绑进一个可调用对象（`std::tuple` + `std::apply`、或 lambda 捕获 + `std::invoke` 都可以）。注意 `std::apply` 传进来的参数要按右值转给 `std::invoke`；`std::ref` 能被 `std::invoke` 自动解包。
- 析构顺序：先把停止标志置位并 `notify_all()`，再 join 所有仍在运行的工作线程；**成员声明顺序**要保证工作线程最后析构（容器析构时会 join，队列/互斥量必须在它们退出后才销毁）。成员函数体先于成员析构执行，体里先唤醒再 join 最稳妥。
- 构造函数的线程创建失败回滚：记录已创建的线程；catch 里置停止、唤醒、join 已创建的线程，再重新抛出。注意工作线程如果在线程创建循环尚未结束时就访问容器/队列，要确保它们能看到已经存在的容器（容器先于线程存在，扩容前用 `reserve` 避免移动?——想清楚你用 `emplace_back` 时是否在后台线程读取 `workers`）。
- `threadCount()` 直接返回 `workers.size()`；如果线程容器会被析构前访问，注意 `noexcept` 与数据竞争（构造后只读，安全）。
- 默认线程数：`hardware_concurrency()` 可能返回 0，按契约兜底为 1。

## 运行命令

```bash
cmake --preset msvc
cmake --build --preset msvc-debug
ctest --preset msvc-debug --output-on-failure
cmake --build --preset msvc-release
ctest --preset msvc-release --output-on-failure
```

GCC 侧：

```bash
cmake --build build/gcc-debug
ctest --test-dir build/gcc-debug --output-on-failure
```

当前状态：已通过（见文首状态）。

## 复盘问题（完成后讨论）

1. 工作线程 `cv.wait` 为什么必须带谓词？只用 `if (!tasks.empty())` 会碰到哪两类问题？
2. 为什么任务必须在解锁之后执行？验收用例里哪一条能暴露“持锁执行任务”的问题？
3. `std::function<void()>` 为何不能直接存 `std::packaged_task<R()>`？用 `shared_ptr` 包装后，future 在什么时机变为就绪，`broken_promise` 在什么情况下出现？
4. 析构里停止标志、`notify_all()`、join 三者的顺序能否调整？如果只置标志不 notify 会怎样？
5. 构造函数里第 k 个线程创建失败，不处理会引发什么后果？正确回滚要做什么？
6. 我们已经有 `JoiningThread`（内部有 `stop_token`），线程池为什么还需要自己的“停止标志 + 条件变量”？如果将来提供显式 `shutdown()` 接口，语义怎么设计才能兼顾“排空”和“立即取消”？

## 复盘参考答案（2026-12-22，初版）

1. **`wait` 谓词**
   - 虚假唤醒：条件变量即使没人 `notify` 也可能返回，只判断 `if` 会在队列空时继续 `pop` 空队列（UB/崩溃），或提前退出。
   - 丢失唤醒/漏停止：检查条件和进入等待之间存在空窗；谓词写成 `mStopping || !mTasks.empty()` 并与同一把锁配合，保证条件不满足才睡、停止时也能把等待者叫醒。

2. **解锁后执行任务**
   - 用户任务可能耗时阻塞或再次 `submit`；持锁执行会让其他 worker 全部串行化，且嵌套 `submit` 对同一把非递归 `mutex` 加锁会自死锁。
   - 用例：`a worker task can submit nested work and wait for it`（持锁会死锁到 60 秒超时）；`ThreadPool runs tasks concurrently across its workers`（持锁时 `arrived` 到不了 3，5 秒超时报错）。

3. **`packaged_task`、future 与 `broken_promise`**
   - `std::packaged_task<R()>` 是 move-only，而 `std::function<void()>` 要求目标可拷贝；用 `shared_ptr<packaged_task>` 包一层后 lambda 捕获 `shared_ptr` 就变成可拷贝的 `std::function`（move-only 的 callable 被移进 `packaged_task`）。
   - future 就绪：`packaged_task::operator()` 执行完，把返回值或异常写入共享状态时，future 变为 ready；`get()` 取结果或重新抛出异常。
   - `broken_promise`：`packaged_task` 在设置结果之前被销毁（任务没执行就被丢弃、队列被清空等）；`future.get()` 抛 `std::future_error`（错误码 `broken_promise`）。正常析构会排空队列，不应出现；将来“立即取消未执行任务”时会遇到。

4. **析构顺序**
   - 正确顺序：锁内置 `mStopping = true` → 解锁 → `notify_all()` → `join` 全部 worker。
   - 先 notify 再置标志不行：worker 被叫醒后发现条件不满足继续睡，随后标志置位却没人再叫它，永久阻塞（丢失唤醒）。
   - 只置标志不 notify：worker 可能一直睡在条件变量上，`join` 跟着永久阻塞。
   - 先 join 更不行：没有停止信号 worker 不退出。锁内改标志保证与 wait 的谓词检查互斥，通知必须在 join 之前，join 放锁外。

5. **构造线程失败的回滚**
   - 不处理的话，已创建线程的 `std::thread` 成员随对象析构，而 `std::thread` 析构时 `joinable()==true` 会直接 `std::terminate()`，程序异常终止，原异常也传不出去；线程还可能一直阻塞在条件变量上。
   - 回滚：`catch (...)` 里锁内置 `mStopping`，`notify_all()` 唤醒已创建线程（`mStopping && mTasks.empty()` 时退出），逐个 `join`，再 `rethrow`。必须先唤醒再 join，否则 catch 里同样会挂死；前面的 `reserve` 避免扩容干扰。

6. **线程池自己的停止状态与 `shutdown()` 语义**
   - `JoiningThread` 的 `stop_token` 是单线程协作取消；线程池需要所有 worker 共享的“停止接收并排空”状态，worker 阻塞在条件变量上，需要 `notify_all` 批量唤醒（`stop_token` 不能直接唤醒 `cv.wait`，除非再配 `stop_callback`）。而且池需要“停止但继续排空队列”，与 `JoiningThread` 析构“请求停止后 join”不同；池内部可以把线程交给 `JoiningThread` 管理，但退出条件仍由池的停止标志和队列决定。
   - 显式 `shutdown()` 可拆成两种模式（或两个方法）：
     - 优雅关闭/排空（`shutdown()` / `drain`）：置“停止接收”，`notify_all`，等待全部已入队任务完成并 `join`（或返回可等待对象），幂等；析构兜底调用它。
     - 立即取消（`shutdown(cancelPending)` / `cancel`）：拒绝新任务，锁内清空未执行队列，让对应 future 变为 `broken_promise`（或显式 `set_exception` 取消异常），再等待正在执行的任务结束——C++ 不能安全强杀线程，运行中任务只能协作取消或等它自然完成。
   - 状态机：Running → Stopping/Draining → Stopped；停止后 `submit` 抛 `std::runtime_error`；`wait()`/`shutdown()` 的返回值提供确定性同步点。
