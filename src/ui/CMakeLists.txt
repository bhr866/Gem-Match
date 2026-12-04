# 第 13 周由界面负责人填写。
# 这里要定义一个链接 core 的可执行目标（例如 gem_crush_gui），
# 第三方 GUI 库通过 find_package 或 add_subdirectory 引入，不要写死绝对路径。

message(FATAL_ERROR
    "BUILD_GUI=ON，但 src/ui 还没有实现。\n"
    "现在请用 -DBUILD_GUI=OFF（或直接 cmake --preset debug）构建核心与控制台版。")
