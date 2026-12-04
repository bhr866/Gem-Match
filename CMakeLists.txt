cmake_minimum_required(VERSION 3.21)
project(spring5 VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(BUILD_GUI   "构建图形界面（第 13 周再打开）" OFF)
option(BUILD_TESTS "构建测试"                       ON)

# ---------- 核心库 ----------
# src/core/*.cpp 自动收录：新加文件不用改这里，也不用担心四个人改同一个 CMakeLists。
file(GLOB CORE_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/core/*.cpp")

if(NOT CORE_SOURCES)
    message(FATAL_ERROR "src/core 下没有找到任何 .cpp 文件")
endif()

add_library(core STATIC ${CORE_SOURCES})
target_include_directories(core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_options(core PRIVATE -Wall -Wextra -Wpedantic)

# ---------- 控制台版 ----------
# 日常开发验证靠它；万一图形界面来不及时，它也是能演示的兜底。
add_executable(spring5 src/main.cpp)
target_link_libraries(spring5 PRIVATE core)
target_compile_options(spring5 PRIVATE -Wall -Wextra -Wpedantic)

# ---------- 图形界面（先留空）----------
if(BUILD_GUI)
    add_subdirectory(src/ui)
endif()

# ---------- 测试 ----------
if(BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
