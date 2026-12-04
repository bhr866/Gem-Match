# tests/*.cpp 自动收录，新增测试文件不用改这里
file(GLOB TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")

add_executable(core_tests ${TEST_SOURCES})
target_link_libraries(core_tests PRIVATE core)
target_compile_options(core_tests PRIVATE -Wall -Wextra -Wpedantic)

add_test(NAME core_tests COMMAND core_tests)
