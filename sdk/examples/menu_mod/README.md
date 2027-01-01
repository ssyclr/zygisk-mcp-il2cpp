# Menu · 直接改宿主的「工具」页

本例把模块悬浮菜单中「分析与调试」组的「工具」改成「我的工具」，移到本组最前面，在顶部添加可交互的计数器。原有按钮和结果区域保留。它不会修改目标应用自己的界面。

## 构建和安装

1. 使用带 `overlay.menu` 接口的宿主。早期 3.0.0 宿主可能没有这个入口，示例会在初始化时报告 `MENU_API_UNAVAILABLE`。
2. [mod.json](mod.json) 的 `scope.packages` 默认为 `["*"]`，作用于所有已配置目标。只想在一个测试应用里看效果时，先替换成它的包名。权限只需 `overlay.menu`。
3. 按[快速入门第 1 节](../../QUICKSTART.md)设置环境，在 `sdk` 目录执行下面的命令。32 位 ARM 进程把第一行改为 `abi=armeabi-v7a`。

```sh
abi=arm64-v8a
build="build/menu-$abi"
cmake -S examples/menu_mod -B "$build" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI="$abi" -DANDROID_PLATFORM=android-24 \
  -DANDROID_STL=c++_static -DCMAKE_BUILD_TYPE=Release
cmake --build "$build" --target menu_app_package
python3 tools/zmod-pack.py examples/menu_mod --app "$build/app.so" --check
```

把 `build/menu-arm64-v8a/menu_app-arm64-v8a.zmod` 或对应的 32 位包复制到手机。在 WebUI →「ZMod 织入」安装、启用。确认目标已开启悬浮窗，重启测试应用。两种架构的包使用同一个 Mod ID，每个目标环境选一份。

## 检查效果

| 操作 | 应看到的结果 |
| --- | --- |
| 打开悬浮菜单，切换到「分析与调试」 | 第一个页签为「我的工具」。调整排序不会强制切换当前选中的页签 |
| 打开「我的工具」，按两次 Add | 顶部显示 Count = 2，Reset 清零，下方仍能看到宿主原来的工具 |
| 切换英文 | 页签和快速跳转列表显示 My tools |
| 停用示例后重载或重启 | 计数器消失，工具页恢复原名和顺序，其他 Mod 的修改仍按顺序生效 |

## 改成自己的界面

打开 [src/app_mod.cpp](src/app_mod.cpp)。`patch_menu` 只改标题和组内顺序。把 `on_menu` 的 `Before` 改成 `After`，计数器移到底部。改成 `Body`，计数器取代原有页面正文。重新编译并安装后生效。若要保留其他 Mod 的标题，只注册绘制回调即可。

所有页面 ID、权限、故障诊断和覆盖示例见[内置页面接口](../../API.md#menu)。
