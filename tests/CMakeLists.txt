add_executable(cfx_core_tests
    DoctestMain.cpp
    core/TestScopeGuard.cpp
    core/TestJoiningThread.cpp
    core/TestThreadPool.cpp
)
target_link_libraries(cfx_core_tests PRIVATE cfx::core cfx::warnings)

# doctest 默认只前向声明 std::ostream，会与新版 MSVC STL 的
# <string_view>/<ostream> 冲突；定义该宏让 doctest 使用完整的标准库头文件。
target_compile_definitions(cfx_core_tests PRIVATE DOCTEST_CONFIG_USE_STD_HEADERS)

# SYSTEM：第三方头文件不计入我们的 /W4、-Wall 诊断。
target_include_directories(cfx_core_tests SYSTEM PRIVATE
    "${PROJECT_SOURCE_DIR}/third_party"
)

add_test(NAME cfx_core_tests COMMAND cfx_core_tests)
set_tests_properties(cfx_core_tests PROPERTIES TIMEOUT 60)
