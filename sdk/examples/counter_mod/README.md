# Counter · 从按钮到 WebUI 读数

目标是在 App 面板中点击 Add，随后用 WebUI 读到同一个数。所有读写都发生在目标进程中，网页只在点击时读取。重启或重载后计数归零，已保存的步长配置仍然有效。

## 运行

按[快速入门第 1 节](../../QUICKSTART.md)设置工具路径，回到解压出的 `sdk` 目录。把 [mod.json](mod.json) 的 `com.example.demo` 改成测试应用包名。命令以 64 位 ARM 进程为例，32 位 ARM 改第一行为 `abi=armeabi-v7a`。

```sh
abi=arm64-v8a
build="build/counter-$abi"
cmake -S examples/counter_mod -B "$build" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI="$abi" -DANDROID_PLATFORM=android-24 \
  -DANDROID_STL=c++_static -DCMAKE_BUILD_TYPE=Release
cmake --build "$build" --target counter_app_package
python3 tools/zmod-pack.py examples/counter_mod --app "$build/app.so" --check
```

把 `build/counter-arm64-v8a/counter_app-arm64-v8a.zmod` 放到手机 Download，在 WebUI →「ZMod 织入」按完整路径安装并启用。确认「目标设置」中有该包名，开启悬浮窗、本地控制端口，重启测试应用，联调时只连接这一个目标。

## 沿一次点击读懂六个接口

| 操作 | 代码在哪里 | 首次安装的预期结果 |
| --- | --- | --- |
| 启动 App | [C++](src/app_mod.cpp) 的 `on_init` 用 `config_json()` 读取 [config.json](config.json) | 打开 Counter，`Step = 1`，`Count = 0` |
| 点击 Add 两次 | `on_imgui` 回调中的 `ui.button("Add")` 只在点击时为真 | `Count = 2` |
| 打开「模组页面 → 计数器」，点「读取 App 计数」 | [HTML](webui/counter.html) 的 `data-action="refresh"` 对应 [Worker](webui/counter.js) 的 `ZMod.on("refresh", ...)` | Worker 发起一次 `ZMod.call("counter@1/status")` |
| 等待页面响应 | C++ 的 `export_api("counter",1,"status",…,true)` 把结果写入 `out` | 返回 `{"count":2,"step":1}`，`ZMod.text("count", result.count)` 更新 `data-slot="count"` |
| 在设置里把步长改为 3，点「保存并热更新 App 端」 | [表单规则](config.schema.json) 限制整数范围，`on_config_changed` 再由 C++ 校验一次 | `Step = 3`，当前计数仍为 2 |
| 再点一次 Add，再读取 | 绘制回调读取最新的 `step_`，API 读取 `count_` | App 与网页均显示 5。点击 Reset 并重读得到 0 |

## 对照权限定位断点

- 看不到窗口，检查 `overlay.imgui` 和 `app.diagnostics["org.example.counter"].imgui["counter.main"]`。
- 页面一直显示「正在加载页面脚本」，检查 `webui.worker`、`pages[].worker` 是否指向脚本。页面本身还需要 `webui.pages`。
- 页面已经能响应点击，但拿不到数据，核对 `api.export`、`webui.api`、导出末尾的 `true` 和 `pages[].calls`。名称、主版本、方法三者须一致，`counter.main` 是面板 ID，不能填入 `calls`。
- 要改成自己的 Mod，可把整个目录复制出去。配置 CMake 时另传 `-DZMOD_SDK_DIR="$ZMOD_SDK_DIR"`，修改清单 ID、目标包名、面板 ID，并同步修改 C++、清单和 Worker 中的 API 名称。

详细的[参数与错误码](../../API.md)和[页面协议](../../EXTENSIONS.md)可独立查阅。
