# ZMod Studio 联调指南

## 从独立 App SDK 编译

按[快速入门第 1 节](../../QUICKSTART.md)设置环境，在解压出的 `sdk` 目录执行。已安装兼容的 3.0.0 宿主时，无需另找测试套件。32 位 ARM 目标把第一行改为 `abi=armeabi-v7a`。

```sh
abi=arm64-v8a
build="build/studio-$abi"
cmake -S examples/studio_mod -B "$build" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI="$abi" -DANDROID_PLATFORM=android-24 \
  -DANDROID_STL=c++_static -DCMAKE_BUILD_TYPE=Release
cmake --build "$build" --target studio_app_package
python3 tools/zmod-pack.py examples/studio_mod --app "$build/app.so" --check
```

把 `build/studio-arm64-v8a/studio_app-arm64-v8a.zmod`（或对应 32 位包）复制到手机，直接按下方第 3 步安装。使用预编译测试包时才需要前两步。

## 安装与验证

1. 先解压外层 `ZMod-Studio-test-kit.zip`。在模块管理器中安装里面的 `zygisk-il2cpp-mcp-v3.0.0-release.zip`，按提示重启。旧版 Studio 的清单限制宿主版本低于 3，请一并更新示例。
2. 按**目标进程**的位数选一个示例。64 位 ARM 用 `studio-1.1.0-arm64-v8a.zmod`，32 位 ARM 用 `studio-1.1.0-armeabi-v7a.zmod`。两份 ID 都是 `org.zmod.studio`，安装另一份会覆盖当前版本。
3. 把选好的文件放进手机 Download 文件夹。打开 WebUI → ZMod 织入，填入设备绝对路径，例如 `/sdcard/Download/studio-1.1.0-arm64-v8a.zmod`，点“安装 .zmod”，确认已启用。示例只有 App 载荷，包名范围为所有已配置目标。测试时建议仅保留一个目标在线。
4. 启用目标的悬浮窗，重新启动目标应用。已经在运行的目标也可尝试重载普通模组，若提示忙，请等当前回调结束再试。
5. 可选安装 `palette-1.0.0.zmod`。它可以与 Studio 同时启用，两个架构共用一份。切到“模组页面”并刷新列表即可打开色卡。若要检查宿主资源列表，重载模组或重启目标应用。

## 联调清单

| 操作 | 预期结果 |
| --- | --- |
| WebUI → 模组页面 → Studio 工作台，切换“悬浮窗”和“脚本计数”，再打开“联调清单” | 两页均可切换，清单可勾选，刷新后勾选状态重置 |
| 在目标应用前台展开 ZMod Studio，切换 Frame meter，拖动 Target FPS | 窗口进度条和屏幕左上角绿条随开关显示或隐藏，滑块只改变参考值 |
| 点击 Reset counters，分别查询 MCP 的 `python_status` 和 `lua_status` | 对应计数增加。后台状态查询也可能触发计数。未安装 Python 扩展时可尝试悬浮窗的 Python 状态刷新，后端可能返回不可用 |
| 回到 Studio 工作台，修改工作台名称和绘制帧率条，点“保存并热更新 App 端” | 输入时页面标题实时预览，热更新成功后原生窗口内容同步改变。只点“保存 config.json”则需重载或重启目标 |
| 模组页面 → 实时计数 → 刷新计数 | 显示原生窗口的 Python 和 Lua 计数。每次点击读取一次，需开启本地控制端口并连接单个目标 |
| 打开“色卡”并点击“砂岩” | 显示砂岩和 `#BB583F`，无需启动目标应用。此页使用独立 Worker 及本地 JSON 和 CSS 资源 |
| 查看 `zmod_status` | `app.python_providers` 和 `app.lua_providers` 均有示例。`app.public_apis` 包含 `studio@1/counts`，`app.registries` 包含 `studio.metrics`，`app.resources` 包含 `studio.theme`。窗口展开时，`app.diagnostics["org.zmod.studio"].imgui["studio.dashboard"].frames` 持续增加 |
| 禁用示例并重启目标，刷新模组页面列表 | 示例窗口、页面和两个 Provider 均移除 |

示例只统计请求次数，脚本内容不会写入计数器。两个 Provider 都向下传递原请求。需要执行 Python 脚本时需另装项目的 Python 扩展。

此次联调包的 ARM64 和 ARM32 宿主均已包含 Lua 字节码反编译器。若已安装上一份同版本测试包，请更新宿主并重启。本次需要同时更新宿主和 Studio 1.1.0，旧宿主缺少新接口。

原生 Mod 在应用进程中执行，需信任其来源。独立 Worker 只在页面打开时运行。若页面提示 Worker 超时，重新选择页面可启动新实例。

若要反馈问题，请记录目标进程位数、复现步骤、对应错误信息，以及上述状态字段。无需附带脚本正文。
