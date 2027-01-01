# Provider Lab 联调指南

## 从独立 App SDK 编译

按[快速入门第 1 节](../../QUICKSTART.md)设置环境，在解压出的 `sdk` 目录执行。已安装兼容的 3.0.0 宿主时，无需另找测试套件。32 位 ARM 目标把第一行改为 `abi=armeabi-v7a`。

```sh
abi=arm64-v8a
build="build/provider_lab-$abi"
cmake -S examples/provider_lab_mod -B "$build" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI="$abi" -DANDROID_PLATFORM=android-24 \
  -DANDROID_STL=c++_static -DCMAKE_BUILD_TYPE=Release
cmake --build "$build" --target provider_lab_app_package
python3 tools/zmod-pack.py examples/provider_lab_mod --app "$build/app.so" --check
```

把 `build/provider_lab-arm64-v8a/provider_lab_app-arm64-v8a.zmod`（或对应 32 位包）复制到手机，直接按下方第 3 步安装。使用预编译测试包时才需要前两步。

## 安装与验证

1. 解压外层 `ZMod-Provider-Lab.zip`。用模块管理器安装里面的 `zygisk-il2cpp-mcp-v3.0.0-release.zip` 并重启。旧版 Provider Lab 的清单限制宿主版本低于 3，请一并更新示例。
2. 根据**目标应用进程**选择一个文件。64 位 ARM 用 `providerlab-1.0.0-arm64-v8a.zmod`，32 位 ARM 用 `providerlab-1.0.0-armeabi-v7a.zmod`。两者 ID 相同，安装其中一个即可。
3. 把选好的文件放入手机 Download 目录。在 WebUI → ZMod 织入里输入完整路径，如 `/sdcard/Download/providerlab-1.0.0-arm64-v8a.zmod`，点「安装 .zmod」并启用。示例作用于已配置的所有目标，建议先只启用一个测试目标。
4. 启用悬浮窗并重启目标应用。在 **Provider Lab** 窗口勾选 **zh-CN**，标题应变成「接口自测」。切回英文应显示 **Provider checks**。
5. 点击 **Run checks**，或双击提示文字。面板显示 **Round trip OK** 后，**Tasks completed** 应增加 1，**Last payload** 显示 **23 bytes**。如果宿主向 ImGui 传递键盘输入，窗口获得焦点后也可按 Ctrl+L。
6. 重载或重启后，计数从 0 开始。重复测试会更新本 Mod 私有目录下的 `files/cards/example.bin` 和 `kv/last-card`。停用并重载后面板应消失。测试数据会保留。

## 每次自测做什么

输入 Provider 将快捷键映射为动作。自测从虚拟文件取标题、解析元数据、查询布局版本和类型描述，再把带有零字节的二进制数据写入文件与键值存储，读回后解码并核对。任务 Provider 在后台计算 JSON 字节数，完成通知更新面板。本地化和渲染由窗口逐帧调用。

如果出现错误，可在宿主状态 JSON 的 `service_providers` 查看各类 Provider 的调用数和失败数。联调 API 为 `lab@1/check` 与 `lab@1/status`，参数均为 `{}`。示例源码位于 `sdk/examples/provider_lab_mod/src/app_mod.cpp`。
