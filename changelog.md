# Zygisk IL2CPP MCP v3.0.0 更新说明

本版新增 ZMod 模组管理和独立 App SDK。悬浮工作台改用 QUGUI，新增浮动工具栏、底部抽屉和可调节的玻璃效果。

## ZMod 模组

- 在 Web「ZMod 织入」安装和管理 `.zmod`，可调整加载顺序。多个模组处理同一操作时，后加载的模组优先，未处理的请求依次交给前面的模组或宿主。
- 模组可以声明版本依赖，通过事件和公共 API 交换数据，也可以随包提供 WebUI 页面和本地资源。详见[扩展开发指南](sdk/EXTENSIONS.md)。
- [内置菜单接口](sdk/API.md#menu)支持修改一级页签的中英文标题和顺序，扩展页面顶部、正文和底部。使用该接口需声明 `overlay.menu`，可用 `has_menu_api()` 检查宿主支持情况。
- [24 类扩展接口](sdk/API.md#slots)涵盖元数据、运行时布局、类型描述、序列化、虚拟文件系统、持久化存储、渲染组件、本地化、任务调度和输入事件等功能。[Provider Lab](sdk/examples/provider_lab_mod/README.md) 可用于检查数据往返和后台任务完成情况。

## App SDK 与打包工具

- [独立 App SDK](sdk/QUICKSTART.md) 新增可直接编译的 Welcome 计数面板。控制 App 或 Root 必须提供对应的 `.so`，双端 Mod 需要两份库。仅提供页面或本地资源的独立 Worker 可以免编译，例如 Palette。
- `zmod-pack.py --check` 可在写入前检查清单和文件，`--app` 和 `--root` 可指定各端已编译的动态库。打包器会检查声明的端别、权限和 ELF 动态库格式。相同环境下，输入内容相同的包不再因文件修改时间不同而改变哈希。
- SDK 为每个 Mod 保存一份初始化数据，后续回调能读取有效的进程名、宿主版本及初始配置。新增 `has_provider_api()` 和 `has_task_queue()`，开发者可在注册前判断宿主是否提供所需接口。

## 悬浮工作台与 MCP

- 默认主题改为浅色。浮动工具栏集中显示常用操作，底部抽屉可展开更多选项。修复高分屏下标题裁剪、弹窗文字重复缩放和抽屉遮罩冲突。
- `overlay_set` 新增 `glasense_dark` 和 `glasense_light` 两种主题，可通过 `glass_strength` 单独设置玻璃强度，范围为 0 到 2。`overlay_reset` 恢复中文和浅色主题，保留渲染对象。
- Python MCP、原生 HTTP MCP、WebUI 和悬浮工作台同步更新到 3.0.0。

## 升级说明

1. 主模块版本为 `v3.0.0`，versionCode 为 `300`。安装 `zygisk-il2cpp-mcp-v3.0.0-release.zip` 并按提示重启设备。模块 ID 和数据目录保持不变。
2. Mod 宿主版本为 `3.0.0-zmod`，C ABI 仍为 v1。旧清单若将宿主限制为 `<3`，请更新对应 Mod。使用 Studio 或 Provider Lab 的用户请安装本版配套的示例包，并按目标进程的位数选择架构。
3. 使用电脑端 Python MCP 的用户请从 WebUI 重新导出 `MCP.zip` 并更新客户端文件。

项目主体不公开源码。参阅[项目首页](README.md)、[MCP 使用说明](mcp/README.md)和 [ZMod SDK 快速入门](sdk/QUICKSTART.md)。
