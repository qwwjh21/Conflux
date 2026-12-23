add_executable(cfx_core_tests
    DoctestMain.cpp
    core/TestScopeGuard.cpp
    core/TestJoiningThread.cpp
    core/TestThreadPool.cpp
    core/TestSpscRing.cpp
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

# 独立压测可执行文件：不依赖 doctest，ctest 中以 stress 标签区分；
# 也可手动运行并传参：cfx_spsc_ring_stress [iterations] [capacity]。
add_executable(cfx_spsc_ring_stress core/StressSpscRing.cpp)
target_link_libraries(cfx_spsc_ring_stress PRIVATE cfx::core cfx::warnings)

add_test(NAME cfx_spsc_ring_stress COMMAND cfx_spsc_ring_stress)
set_tests_properties(cfx_spsc_ring_stress PROPERTIES
    LABELS stress
    TIMEOUT 120
)

# SpscRing 保持 C++11 兼容：用严格 C++11 单独编译其用例。不链接 cfx::core
# （它会传递 cxx_std_20），SpscRing 本身是 header-only。MSVC 没有 C++11
# 标准开关，因此仅在 GCC/Clang 等工具链上启用。
if(NOT MSVC)
    add_executable(cfx_spsc_ring_cxx11_tests
        DoctestMain.cpp
        core/TestSpscRing.cpp
    )
    target_link_libraries(cfx_spsc_ring_cxx11_tests PRIVATE cfx::warnings)
    set_target_properties(cfx_spsc_ring_cxx11_tests PROPERTIES
        CXX_STANDARD 11
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
    )
    target_compile_definitions(cfx_spsc_ring_cxx11_tests PRIVATE
        DOCTEST_CONFIG_USE_STD_HEADERS)
    target_include_directories(cfx_spsc_ring_cxx11_tests PRIVATE
        "${PROJECT_SOURCE_DIR}/include")
    target_include_directories(cfx_spsc_ring_cxx11_tests SYSTEM PRIVATE
        "${PROJECT_SOURCE_DIR}/third_party")

    add_test(NAME cfx_spsc_ring_cxx11_tests COMMAND cfx_spsc_ring_cxx11_tests)
    set_tests_properties(cfx_spsc_ring_cxx11_tests PROPERTIES TIMEOUT 60)
endif()
