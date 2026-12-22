# 00 · M0 骨架与工具链

> 状态：已完成（2026-12-22 调整：按你的要求去掉 version 占位与示例，`third_party/` 暂不入 git）。之后进入 1.1，当前仓库处于 1.1 的红阶段。

## 最终保留的内容

- 顶层 `CMakeLists.txt`：C++20、`CFX_BUILD_TESTS` / `CFX_BUILD_EXAMPLES` / `CFX_WARNINGS_AS_ERRORS` 选项，统一告警接口 target `cfx::warnings`。
- `CMakePresets.json`：`msvc` 配置预设（Visual Studio 17 2022，x64，多配置生成器），`msvc-debug` / `msvc-release` 构建与测试预设。
- `cfx_core` 静态库、`cfx::core` 别名、PUBLIC 头文件根 `include/`。
- 测试：`doctest` v2.4.11 放在 `third_party/doctest/`（本地，不入 git），测试 target 定义了 `DOCTEST_CONFIG_USE_STD_HEADERS`。
- `examples/CMakeLists.txt` 暂时为空，等 1.1 完成后再放示例。
- `.gitignore`：忽略 `build/`、`out/`、`.vs/`、`.workbuddy/`、`CMakeUserPresets.json`、`third_party/`。

## 本地第三方库（不入 git）

| 目录 | 内容 | 当前用途 |
|---|---|---|
| `third_party/doctest/` | doctest 2.4.11 单头文件 | 单元测试 |
| `third_party/boost/` | Boost 1.82（头文件 + `lib/` 预编译库） | 预留，尚未接入任何 target |
| `third_party/nlohmann/` | nlohmann/json 单头文件 | 预留，尚未接入任何 target |

注意：`cfx_core` 保持零第三方依赖，不链接 Boost 也不包含 JSON；它们只会在后续示例、工具或业务侧用到时接入。由于 `third_party/` 被忽略，新 clone 的仓库默认没有 doctest，构建测试前需要另行放入（后续可改成只提交 doctest 或使用 FetchContent）。

## 值得回看的取舍

1. **为什么用 VS 生成器，而不是 Ninja**
   Windows 上直接 `cmake --preset msvc` 不需要先开 `vcvars`，多配置生成器一个构建目录同时容纳 Debug/Release。
   代价：`CMAKE_BUILD_TYPE` 不起作用（构建预设用 `configuration`）；VS 生成器不产出 `compile_commands.json`（影响 clangd 等工具时再补 Ninja 预设）。

2. **PUBLIC / PRIVATE 的边界**
   `cxx_std_20` 与头文件根是 PUBLIC：谁用 `cfx::core` 的头文件谁就需要。
   告警选项是 PRIVATE：只是本库自己编译时的诊断设置；测试与示例各自显式链接 `cfx::warnings`。

3. **告警开关**
   MSVC：`/W4`、`/utf-8`（源码含中文注释必须）、`/permissive-`（标准一致性）、`/Zc:__cplusplus`（让 `__cplusplus` 正确反映 C++20）。
   GCC/Clang：`-Wall -Wextra -Wpedantic`。`CFX_WARNINGS_AS_ERRORS` 默认 OFF；M0 时用 GCC + `-Werror` 验证过零告警。

4. **踩到的真实坑：doctest 与 MSVC 14.44 STL**
   默认配置下 doctest 只前向声明 `std::basic_ostream`，MSVC 14.44 的 `<string_view>` 在流输出运算符里实例化了不完整类型 `basic_ostream`，报 C2027。
   解决：测试 target 定义 `DOCTEST_CONFIG_USE_STD_HEADERS`，让 doctest 包含真正的标准头。
   教训：第三方头文件的前向声明会和 STL 版本演进打架；`SYSTEM` include 只是压告警，解决不了语义问题。

## 验证记录（M0 阶段）

| 工具链 | 配置 | 结果 |
|---|---|---|
| MSVC 19.44.35227（VS 2022 17.14，Windows SDK 10.0.26100） | Debug | 构建通过，`ctest` 通过 |
| 同上 | Release | 构建通过，`ctest` 通过 |
| MinGW g++ 13.2 + Ninja | Debug，`CFX_WARNINGS_AS_ERRORS=ON` | 零告警构建通过，`ctest` 通过 |

（以上版本占位已按你的意见移除；当前 `cfx_core_tests` 因 1.1 尚未实现而处于预期的失败状态。）

命令：

```bash
cmake --preset msvc
cmake --build --preset msvc-debug
ctest --preset msvc-debug
```

## 留给你复查的问题

1. `target_compile_features(cfx_core PUBLIC cxx_std_20)` 与 `target_link_libraries(cfx_core PRIVATE cfx::warnings)`，为什么一个是 PUBLIC 一个是 PRIVATE？
2. 用 VS 生成器时，为什么同一个 `build/msvc` 目录里既有 Debug 又有 Release？此时 `CMAKE_BUILD_TYPE` 有任何作用吗？
3. `third_party/` 整个被 `.gitignore` 后，干净 clone 会遇到什么问题？如果以后只打算把 doctest 纳入版本管理，有哪些做法？
