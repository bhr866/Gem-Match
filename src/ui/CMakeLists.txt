# 图形界面版（当前为 Win32 GDI demo，无第三方依赖）
# 之后替换成 raylib 时，只改这里的链接库，源码里的渲染调用整体替换。
file(GLOB UI_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")

add_executable(spring5_ui ${UI_SOURCES})
target_link_libraries(spring5_ui PRIVATE core gdi32 user32)
target_compile_options(spring5_ui PRIVATE -Wall -Wextra -Wpedantic)
# 静态链接 gcc/c++ 运行时，让 exe 双击即可运行（不依赖 PATH 里的 mingw64\bin）
target_link_options(spring5_ui PRIVATE -static-libgcc -static-libstdc++)
