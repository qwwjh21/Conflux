add_library(cfx_core STATIC
    JoiningThread.cpp
    ThreadPool.cpp
)
add_library(cfx::core ALIAS cfx_core)

# PUBLIC：使用本库头文件的目标同样需要 C++20 与头文件根目录。
target_compile_features(cfx_core PUBLIC cxx_std_20)
target_include_directories(cfx_core
    PUBLIC
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

# PRIVATE：告警选项是本 target 自己的编译细节。
target_link_libraries(cfx_core PRIVATE cfx::warnings)
