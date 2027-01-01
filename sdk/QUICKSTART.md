# ZMod 3.0.0 快速入门

想直接改模块的 App 端悬浮菜单，先看 [Menu 示例](examples/menu_mod/README.md) 和 [17 个内置页面 ID](API.md#menu)。

想查函数的参数、返回值和权限，直接看 [App SDK 接口手册](API.md) 或 [Provider 逐项说明](PROVIDERS.md)。想看一个同时使用面板、配置热更新和网页调用的完整工程，打开 [Counter](examples/counter_mod/README.md)。

**先决定代码在哪一端执行，再编译对应的 `.so`。** `.zmod` 是安装包，里面装的是编译好的动态库、`mod.json` 和可选的页面资源。打包器不会替你编译 C++。

| Mod 要做什么 | 必须编译的库 | `mod.json` 中的声明 |
| --- | --- | --- |
| 在 App 中显示悬浮窗、注册 Provider 或响应页面请求 | `app.so` | `"sides": {"app": "app.so"}` |
| 只在 Root 端执行原生逻辑 | `root.so` | `"sides": {"root": "root.so"}` |
| App 和 Root 两端都执行原生逻辑 | 两份都要 | `"sides": {"app": "app.so", "root": "root.so"}` |
| 仅提供 WebUI 页面、页面内交互或本地资源 | 可以免编译 | `"isolation": "worker"`，不填 `sides` |

**有页面也可能需要编译。** 比如，按钮只切换页面上的配色，可以免编译。按钮要让 App 刷新悬浮窗，就需要 `app.so`。如果 App 还要与本 Mod 的 Root 端协作，就需要再编译 `root.so`。页面不能直接调用 Root。

## 1. 找到 ZMod SDK 和编译工具

**ZMod App SDK 是一套 C++20 头文件。** 工程通过 [ZModSDK.cmake](cmake/ZModSDK.cmake) 引入 SDK，源码通过 [`<zmod/sdk.hpp>`](include/zmod/sdk.hpp) 调用宿主接口。你只需要编译自己的 `app.so`，无需单独编译 SDK 或寻找 `libzmod.so`。

想自己写 Mod，按第 1、2 节操作。想先跑通现成示例，读完本节直接看第 3 节。只做独立 WebUI 页面或本地资源可以跳到第 5 节。

解压 `ZMod-App-SDK-v3.0.0.zip`，在解压出的 `sdk` 目录打开终端。用仓库源码时，在仓库根目录执行 `cd sdk`。下面的命令适用于 macOS 和 Linux，请在同一个终端运行。

```sh
export ZMOD_SDK_DIR="$(pwd -P)"
test -f "$ZMOD_SDK_DIR/include/zmod/sdk.hpp" && test -f "$ZMOD_SDK_DIR/cmake/ZModSDK.cmake" && echo "ZMod SDK OK"
```

看到 `ZMod SDK OK` 后，配置用于编译 Android 动态库的 NDK。如果还没安装，在 Android Studio 的 **Tools → SDK Manager → SDK Tools** 勾选 **NDK (Side by side)** 和 **CMake**，点击 **Apply**。详见 [Android 官方安装指南](https://developer.android.com/studio/projects/install-ndk?hl=zh-cn)。

把第一行换成 SDK Manager 显示的 **Android SDK Location**，再查看已安装的 NDK 版本。

```sh
export ANDROID_HOME="$HOME/Library/Android/sdk"
ls "$ANDROID_HOME/ndk"
```

把下面的 `31.0.16248370` 换成上一步列出的版本号。确认输出有 `NDK OK`，并能查到 CMake 3.18.1 或更高版本、Ninja 和 Python 3.9 或更高版本。

```sh
export ANDROID_NDK_HOME="$ANDROID_HOME/ndk/31.0.16248370"
test -f "$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" && echo "NDK OK"
cmake --version
ninja --version
python3 --version
```

如果找不到 `cmake` 或 `ninja`，用 `ls "$ANDROID_HOME/cmake"` 确认版本，再执行 `export PATH="$ANDROID_HOME/cmake/3.22.1/bin:$PATH"`，将 `3.22.1` 换成实际版本。

## 2. 在自己的工程里使用 ZMod SDK

下面做一个 **My Panel** 面板。打开时显示 Mod ID，点击按钮显示或隐藏进程名和宿主版本。工程与 `sdk` 目录并列，更新 SDK 时可以保留自己的源码。

```sh
project_dir="$ZMOD_SDK_DIR/../my_panel"
mkdir -p "$project_dir/src"
```

在 `my_panel` 下创建以下三个文件。已有 CMake 工程可以直接把第一个文件的最后三行加入定义 Mod 的 `CMakeLists.txt`，并改成自己的目标名和源码路径。

### CMakeLists.txt

```cmake
cmake_minimum_required(VERSION 3.18.1)
project(my_panel LANGUAGES CXX)
include("${ZMOD_SDK_DIR}/cmake/ZModSDK.cmake")
zmod_add_app_library(my_panel src/app_mod.cpp)
zmod_add_app_package(my_panel)
```

`ZMOD_SDK_DIR` 由下方编译命令的 `-D` 参数传入。第一条 `zmod_add_…` 命令配置头文件路径和 C++20，把 `my_panel` 编译成 `app.so`。第二条创建 `my_panel_package` 目标，用同目录的 `mod.json` 打包。

### mod.json

把 `com.example.demo` 换成自己的测试应用包名。这里用到绘制接口 `ctx.on_imgui`，因此要在 `capabilities` 中声明 `overlay.imgui`。

```json
{
  "schema_version": 1,
  "api_version": 1,
  "id": "org.example.panel",
  "name": "My Panel",
  "version": "1.0.0",
  "host_version": ">=3.0.0 <4",
  "sides": {"app": "app.so"},
  "capabilities": ["overlay.imgui"],
  "scope": {"packages": ["com.example.demo"]}
}
```

### src/app_mod.cpp

```cpp
#include <zmod/sdk.hpp>

class MyPanel final : public zmod::AppMod {
public:
    zmod::Result on_init(zmod::AppContext& ctx) override {
        return ctx.on_imgui("org.example.panel.main", "My Panel",
            [ctx, show = false](zmod::ImGuiFrame& ui) mutable {
                ui.text(ctx.mod_id());
                if (ui.button("Show / hide details")) show = !show;
                if (show) {
                    ui.text(ctx.process_name());
                    ui.text(ctx.host_version());
                }
            });
    }
};

ZMOD_REGISTER_APP_MOD(MyPanel)
```

**宿主怎样调用这段代码？**

1. `ZMOD_REGISTER_APP_MOD(MyPanel)` 导出宿主加载的入口 `zmod_app_entry`。每个 `app.so` 只写一次，放在类定义外。
2. 宿主调用 `on_init`，传入 `AppContext`。用 `ctx.on_imgui(面板 ID, 标题, 绘制回调)` 注册面板。直接返回它的 `zmod::Result`，宿主就能收到注册失败的原因。
3. 面板显示时，宿主逐帧调用绘制回调。用 `ui.text` 写文字，用 `ui.button` 的返回值判断是否点击。`show` 在帧之间保留，所以第二次点击能收起详情。
4. 回调会在 `on_init` 返回后运行，所以按值捕获 `ctx`。不要捕获局部变量的引用，也不要把当前帧的 `ui` 保存到下一帧。

### 编译并验证 My Panel

按目标 App 进程的位数选 ABI。64 位 ARM 用 `arm64-v8a`，32 位 ARM 用 `armeabi-v7a`。切换 ABI 后重新执行整个代码块。

```sh
abi=arm64-v8a
build="$project_dir/build/$abi"
cmake -S "$project_dir" -B "$build" -G Ninja \
  -DZMOD_SDK_DIR="$ZMOD_SDK_DIR" \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI="$abi" -DANDROID_PLATFORM=android-24 \
  -DANDROID_STL=c++_static -DCMAKE_BUILD_TYPE=Release
cmake --build "$build" --target my_panel_package
python3 "$ZMOD_SDK_DIR/tools/zmod-pack.py" "$project_dir" --app "$build/app.so" --check
```

64 位构建会在 `my_panel/build/arm64-v8a/` 下生成 `app.so` 和 `my_panel-arm64-v8a.zmod`。以后改完代码或清单，重新运行 `cmake --build "$build" --target my_panel_package` 即可。

1. 把 `.zmod` 复制到手机的 Download 目录。在 WebUI →「ZMod 织入」填入 `/sdcard/Download/my_panel-arm64-v8a.zmod`，安装并启用。32 位构建换成对应文件名。
2. 在「目标设置」中添加与 `scope.packages` 一致的测试应用，开启悬浮窗并重启测试应用。
3. 打开 **My Panel**，应看到 `org.example.panel`。点击 **Show / hide details**，确认进程名和宿主版本出现，再点一次确认它们消失。

## 3. 用 Welcome 验证编译环境

示例已经包含三个文件，无需从头建项目。

| 文件 | 你需要做什么 |
| --- | --- |
| [examples/welcome_mod/mod.json](examples/welcome_mod/mod.json) | 把 `scope.packages` 中的 `com.example.demo` 换成自己的测试应用包名。确认 `sides.app` 是 `app.so` |
| [examples/welcome_mod/src/app_mod.cpp](examples/welcome_mod/src/app_mod.cpp) | 查看面板代码。它显示进程名、宿主版本和一个计数按钮 |
| [examples/welcome_mod/CMakeLists.txt](examples/welcome_mod/CMakeLists.txt) | 已定义编译目标 `welcome_app` 和打包目标 `welcome_app_package` |

### 先编译 app.so

Welcome 按相对路径引用 SDK。保持示例在 `sdk/examples/welcome_mod` 下，从 `sdk` 目录执行。32 位 ARM 进程请把 `abi` 改为 `armeabi-v7a`。

```sh
abi=arm64-v8a
build="build/welcome-$abi"
cmake -S examples/welcome_mod -B "$build" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI="$abi" -DANDROID_PLATFORM=android-24 \
  -DANDROID_STL=c++_static -DCMAKE_BUILD_TYPE=Release
cmake --build "$build" --target welcome_app
```

现在应有 `build/welcome-arm64-v8a/app.so`。这就是 App 端要加载的动态库。

### 再检查并打包

继续在同一个终端执行。

```sh
python3 tools/zmod-pack.py examples/welcome_mod --app "$build/app.so" --check
cmake --build "$build" --target welcome_app_package
```

得到 `build/welcome-arm64-v8a/welcome_app-arm64-v8a.zmod`。打包目标会先编译有改动的代码，再读取清单和资源。以后修改代码或清单，直接执行第二行即可。

### 安装并验证

1. 把生成的 `.zmod` 文件复制到手机 Download 目录。在 WebUI →「ZMod 织入」填入完整路径，例如 `/sdcard/Download/welcome_app-arm64-v8a.zmod`，安装并启用。
2. 在「目标设置」中确认已添加与 `scope.packages` 一致的测试应用，并开启悬浮窗。重新启动测试应用。
3. 打开 **Welcome** 面板。确认进程名正确，点击 **Count**，计数应从 0 变为 1。想移到 SDK 目录外开发，按第 2 节修改 CMake 引用路径，并更换 Mod ID。同一 ID 的新包会替换旧包。

## 4. 只做 Root 端或同时做两端

新版 `ZMod-App-SDK-v3.0.0.zip` 同时包含 [App 端头文件](include/zmod/sdk.hpp) 和 [Root 端头文件](include/zmod/root_sdk.hpp)。如果解压后只有 `sdk.hpp`，请重新下载同版本的新包，并检查 `sdk/SHA256SUMS.txt` 是否列出了 `include/zmod/root_sdk.hpp`。

| 工程目标 | 源码引入 | CMake 函数 | 产物 |
| --- | --- | --- | --- |
| App | `#include <zmod/sdk.hpp>` | `zmod_add_app_library` | `app.so` |
| Root | `#include <zmod/root_sdk.hpp>` | `zmod_add_root_library` | `root.so` |

两端各有自己的入口和生命周期，不能把同一份库改名充当另一端。第 2 节的 `zmod_add_app_package` 只传入 App 端产物。双端工程请使用下方的打包命令。

- **只做 Root 端**时，清单只填 `sides.root`，普通 Root 模组声明 `root.native`。不需要额外编译空的 `app.so`。
- **做双端**时，在同一份清单中声明两端，各自编译，放入同一个 `.zmod`。例如 App 端画面板、Root 端提供本 Mod 的后台服务，清单中的相关字段如下。

```json
{
  "sides": {"app": "app.so", "root": "root.so"},
  "capabilities": ["overlay.imgui", "root.native"]
}
```

上面仅展示相关字段，其余基础字段参照 Welcome。包内路径由 `sides` 指定，`--app` 和 `--root` 指向各自已编译好的文件。假设你的工程在 `examples/my_mod`，两份产物位于 `build/my_mod`，即可这样检查和打包。

```sh
python3 tools/zmod-pack.py examples/my_mod \
  --app build/my_mod/app.so --root build/my_mod/root.so --check
python3 tools/zmod-pack.py examples/my_mod \
  --app build/my_mod/app.so --root build/my_mod/root.so -o build/my_mod.zmod
```

只做 Root 端时去掉两行中的 `--app build/my_mod/app.so`。如果动态库已经放在 Mod 目录内的清单路径，可以省略对应的路径参数。Root 端仍需宿主的独立信任校验，成功打包不等于获得授权。

## 5. 唯一免编译的情况

[Palette](examples/palette_mod/mod.json) 在 WebUI 内显示色卡、处理点击并读取包内资源。它不访问 App 或 Root，使用 `"isolation": "worker"`。这类 Mod 至少要提供一个页面或一项资源，权限仅限 `webui.pages`、`webui.worker` 和 `resources`，不需要 NDK。

```sh
python3 tools/zmod-pack.py examples/palette_mod --check
python3 tools/zmod-pack.py examples/palette_mod -o build/palette.zmod
```

如果要在页面中用 `ZMod.call` 调用本 Mod 导出的 App API，参考 [Studio](examples/studio_mod/src/app_mod.cpp)，切换到原生模式并编译 `app.so`。仅添加权限或移除 `worker` 字段不会产生原生功能。

## 6. 常见问题

| 提示或现象 | 处理方法 |
| --- | --- |
| 找不到 `ZModSDK.cmake` 或 `zmod/sdk.hpp` | `ZMOD_SDK_DIR` 应指向同时含有 `cmake` 和 `include` 的目录。确认配置 CMake 时传了 `-DZMOD_SDK_DIR="$ZMOD_SDK_DIR"`，并用 `zmod_add_app_library` 创建目标 |
| 找不到 `android.toolchain.cmake` | `ANDROID_NDK_HOME` 要指到 `ndk` 下含版本号的目录。按第 1 节检查 `NDK OK` |
| 找不到 `my_panel_package` 目标 | 打包目标仅在 Android 构建中创建。若之前用桌面编译器配置过，请换一个空的构建目录，带上 NDK 工具链重新运行 CMake |
| 找不到 `app.so` 或 `root.so` | 确认目标编译成功，核对 `sides` 和传给打包器的实际文件路径 |
| `requires a compiled ELF shared library` | 请传入 NDK 编译的共享库。源码、文本、压缩包和改名的桌面动态库无法代替 Android 动态库 |
| `HOST_VERSION_MISMATCH` | 3.0.0 宿主按数字版本比较。旧清单的 `<3` 会排除 3.0.0。只支持 3.x 时用 `>=3.0.0 <4` |
| 有页面但 App 回调没有触发 | 核对 `sides.app`、目标进程位数、作用范围和 [页面 API 声明](EXTENSIONS.md) |
| 改了配置仍读到旧值 | `ctx.config_json()` 返回初始化快照。用 `ctx.on_config_changed(...)` 接收更新 |

`--check` 校验清单、权限与端别、文件大小和 ELF 基本结构。它不执行代码，不能确认导出入口、设备兼容性或运行时授权。生成的 `mod.json` 和 `config.json` 各不超过 128 KiB，每份动态库不超过 64 MiB。

## 接下来可以做什么

- [Provider Lab](examples/provider_lab_mod/README.md) 演示组件、翻译、存储、任务和输入。接口签名见 [Provider 指南](PROVIDERS.md)。
- [Studio](examples/studio_mod/README.md) 演示页面与 App 通信。[Profile](examples/profile_mod/src/app_mod.cpp) 演示配置和状态保存。
- 调整 Mod 顺序后重载或重启。后加载的 Mod 优先处理同一请求，返回 `zmod::pass_through()` 会交给前面的实现。
