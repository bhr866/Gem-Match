# 图形界面版（Win32 GDI + GDI+ 抗锯齿宝石绘制）
file(GLOB UI_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")

add_executable(spring5_ui ${UI_SOURCES} bgm.rc)
target_link_libraries(spring5_ui PRIVATE core gdi32 user32 gdiplus ole32 winmm)
target_compile_options(spring5_ui PRIVATE -Wall -Wextra -Wpedantic)
# 即使使用 Debug 预设，界面层也开启优化，避免 GDI+/动画循环停留在 -O0 调试速度。
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(spring5_ui PRIVATE -O2)
endif()
# 静态链接 gcc/c++ 运行时，让 exe 双击即可运行（不依赖 PATH 里的 mingw64\bin）
target_link_options(spring5_ui PRIVATE -static-libgcc -static-libstdc++)
