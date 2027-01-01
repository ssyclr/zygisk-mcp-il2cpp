# ZMod 3.0.0 · App SDK 接口手册

**[修改内置 App 菜单](#menu) · [24 类扩展索引](#slots) · [返回值和错误码](#result) · [运行诊断](#debug) · [十类 Provider 方法对照](PROVIDERS.md) · [从零建工程](QUICKSTART.md)**

从 `#include <zmod/sdk.hpp>` 开始。下文的 `ctx` 是宿主传给 `on_init` 或 `on_ready` 的 `zmod::AppContext&`，`ui` 是绘制回调收到的 `zmod::ImGuiFrame&`。它们由宿主提供。没有工程时先跑[快速入门](QUICKSTART.md)，想看同一个数怎样在 App 和网页之间流动，打开 [Counter](examples/counter_mod/README.md)。

| 我想做什么 | 先看哪个接口 | 哪一方需要声明权限 |
| --- | --- | --- |
| 读首次配置，接收新配置 | [初始化与配置](#config) `config_json`、`on_config_changed` | App 端无需额外权限 |
| 给内置页面改名、排序、加入内容或替换正文 | [内置页面](#menu) `patch_menu`、`on_menu` | 修改菜单的 Mod 需要 `overlay.menu` |
| 让按钮被点击时执行 C++ | [原生绘制](#draw) `on_imgui` | 注册面板的 Mod 需要 `overlay.imgui` |
| 让网页读 App 数据 | [公共 API](#api) `export_api` → `ZMod.call` | 导出方需要 `api.export`、`webui.api`，页面需要 `webui.pages`、`webui.worker` |
| 让另一个 Mod 读数据并得到回复 | [公共 API](#api) `call_api` | 导出方需要 `api.export`，原生调用方无需此权限 |
| 告知其他 Mod 一件事，或让它们改写、取消请求 | [消息与事件](#events) `publish` 或 `dispatch_event` | 这些接口无需额外权限 |
| 贡献共享条目或读取包内资源 | [注册表与资源](#registry) `registry_put`、`read_resource` | 写注册表需 `registry.write`，随包提供资源需 `resources` |
| 保存设置以外的数据 | [私有存储](#storage) `storage_put`、`write_file` | 默认私有读写无需注册 Provider |
| 执行后台任务，替换某个服务 | [十类 Provider 逐项说明](PROVIDERS.md) | 排队需 `task.schedule`，实现服务按类别声明 `.override` 或 `.wrap` |
| 发布 MCP 工具或调用已注册工具 | [工具与服务](#tools) `register_mcp_tool`、`call_mod_tool` | 发布方需要 `mcp.tools`，调用方可声明 `host.exec` |
| 查看接口失败原因 | [返回值](#result) 与 [诊断表](#debug) | 从外部查看宿主状态无需给示例增加权限 |

<a id="result"></a>
## 先读懂一次调用

以 `ctx.storage_get("theme", value)` 为例。它查询当前 Mod 的私有键，成功时把字节写进第二个参数。函数本身返回 `zmod::Result`。在 `AppMod` 类里加入下面的方法即可试用。

```cpp
void on_ready(zmod::AppContext& ctx) override {
    std::string value;
    const auto r = ctx.storage_get("theme", value);
    if (r.code == ZMOD_ERR_NOT_FOUND) {
        value = "light";  // 首次使用，还没有保存过
    } else if (!r) {
        ctx.log_warn("storage_get: " + std::to_string(r.code) + " " + r.message);
        return;
    }
    ctx.log_info("theme = " + value);
}
```

- `if (r)` 和 `r.ok()` 仅在 `r.code == ZMOD_OK` 时为真。`r.message` 可能为空，程序分支应比较 `code`。一般只在成功后读输出，事件被取消时的输出见下文。
- `std::string_view` 是借用的输入。需要跨回调保存时复制成 `std::string`。`std::string& out` 是调用方提供的可写结果，可能是 JSON 文本、普通文本或含零字节的二进制，取决于具体方法。
- 自己实现回调时，成功返回 `zmod::ok()`，拒绝非法参数用 `zmod::err(ZMOD_ERR_INVALID_ARG, "BAD_STEP")`。在支持回退的 Provider 中，自己不处理的请求返回 `zmod::pass_through()`。不要在 `on_init` 中用它表示成功。

| `code` | 含义 | 下一步 |
| --- | --- | --- |
| `ZMOD_OK` 0 | 本次操作成功 | 异步接口另查完成通知 |
| `ZMOD_PASS_THROUGH` 1 | 请下一层处理 | 只用于支持回退的调用链，可用 `is_pass_through()` 判断 |
| `ZMOD_ERR_FAILED` -1 | 执行失败 | 记录接口名和 `message`，避免无条件重试 |
| `ZMOD_ERR_INVALID_ARG` -2 | 参数、JSON 或结果格式错误 | 同时检查调用入参和实现方写出的 `out` |
| `ZMOD_ERR_UNSUPPORTED` -3 | 入口或执行环境不可用 | 检查宿主版本、渲染帧或数据目录，给可选功能提供降级 |
| `ZMOD_ERR_CANCELLED` -4 | 已取消 | 结束当前动作，检查事件输出 |
| `ZMOD_ERR_NOT_FOUND` -5 | 键、方法、实现或任务未找到 | 核对名称、版本、提供方是否已加载 |
| `ZMOD_ERR_PERMISSION` -6 | 当前调用没有获得授权 | 根据 `CAPABILITY_DENIED` 核对实际调用方的清单 |
| `ZMOD_ERR_CONFLICT` -7 | 注册冲突、递归或容量限制 | 查看错误文本，检查是否重复进入同一请求 |
| `ZMOD_ERR_BUFFER_SMALL` -8 | 结果超出缓冲区 | 缩小响应，避免返回整份大文件 |
| `ZMOD_ERR_ABI_MISMATCH` -9 | 宿主与动态库的接口布局不兼容 | 用配套头文件重新构建并确认宿主版本 |
| `ZMOD_ERR_DISCONNECTED` -10 | 通道已断开 | 停止使用旧连接，检查对端状态 |

数值定义见 [abi.h](include/zmod/abi.h)。下文签名省略类名和成员函数末尾的 `const`，C++ 类型位于 `zmod` 命名空间。

<a id="config"></a>
## 初始化与配置

| 生命周期 | 返回值 | 适合做什么 |
| --- | --- | --- |
| `Result on_init(AppContext& ctx) override` | 必须实现。返回失败会中止这个 Mod 的初始化 | 校验初始配置，依次注册回调，每一步检查返回值 |
| `void on_ready(AppContext& ctx) override` | 可选，无返回值 | 读取其他 Mod 贡献的条目和本地状态。失败时记录日志或禁用对应功能 |
| `void on_shutdown() override` | 可选，无参数 | 停止自己的线程并等待退出，释放自管资源。宿主负责移除自己管理的注册 |

`ZMOD_REGISTER_APP_MOD(类名)` 放到全局作用域，每个 App 动态库只写一次。异步使用宿主提供的回调时按值捕获 `[ctx]`，避免引用 `on_init` 的栈变量。卸载以后不得继续使用它。

| 方法 | 返回内容 |
| --- | --- |
| `mod_id()`、`mod_version()` | `std::string_view`，本 Mod 清单的 ID 和版本 |
| `host_version()`、`process_name()` | `std::string_view`，例如 `3.0.0-zmod` 和当前目标进程名 |
| `target_pid()`、`target_uid()` | `int32_t`，当前进程 ID 和用户 ID |
| `log_info(msg)`、`log_warn(msg)`、`log_error(msg)` | `void`，参数为 `const std::string&`。不要逐帧输出或写入敏感内容 |
| `std::string_view config_json()` | 初始化快照，未配置时可能为空。后续热更新不会修改这份快照 |
| `Result on_config_changed(Notification callback)` | 返回注册结果。`callback` 的类型为 `std::function<Result(std::string_view)>`，参数是新配置的完整 JSON，回调的返回值才表示是否接受本次更改 |

**同一个接口会出现两次返回值。** 注册时成功只代表宿主记住了回调。稍后用户点「保存并热更新 App 端」，宿主才调用它。先解析到局部变量，范围检查通过后再替换运行中的状态。直接在回调开头清空旧状态，失败时就可能丢失原设置。

[Counter 的 configure](examples/counter_mod/src/app_mod.cpp) 同时处理首次加载和热更新。`{"step":3}` 会让下一次 Add 加 3，`{"step":0}` 返回 `STEP_OUT_OF_RANGE`，进程中的旧步长仍可用。仅保存文件需要重载或重启后才会读到新配置。

<a id="draw"></a>
## 原生绘制和输入

```cpp
using ImGuiHandler = std::function<void(ImGuiFrame&)>;
Result on_imgui(std::string_view id, std::string_view title, ImGuiHandler fn);
```

在 `on_init` 里注册一次，需要 `overlay.imgui`。`id` 是决定重名覆盖的稳定标识，建议使用组织前缀。`title` 是用户看到的标题。`fn` 在窗口绘制时反复调用，它不返回 `Result`。以下片段可以直接放入 `on_init`。

```cpp
return ctx.on_imgui("demo.volume", "Volume",
    [volume = 0.5f, enabled = true](zmod::ImGuiFrame& ui) mutable {
        ui.checkbox("Enabled", enabled);
        if (!enabled) return;
        ui.slider_float("Volume", volume, 0.f, 1.f);
        if (ui.button("Reset")) volume = 0.5f;
        ui.progress(volume);
    });
```

| `ui` 方法 | 参数和返回值 |
| --- | --- |
| `text(s)`、`same_line()`、`separator()` | 输出文本、让下个控件同一行显示、画分隔线。返回 `void` |
| `bool button(label)` | 点击生效的那一帧返回真，下一帧不会替你记住状态 |
| `bool checkbox(label, bool& value)` | 修改传入的变量，返回值表示这一帧是否发生变化。勾选状态要读 `value` |
| `bool slider_float(label, float& value, float lo, float hi)` | 在给定范围内修改变量，返回是否变化。跨帧的变量放在闭包或成员里 |
| `progress(float value)` | 传 0 到 1 的比例。例如 75% 传 `0.75f` |
| `bool shortcut_pressed(chord)` | 面板聚焦时查组合键，例如 `"Ctrl+L"`。判断双击要紧跟控件调用 `shortcut_pressed("DoubleTap")` |
| `frame_index()`、`delta_time()`、`width()`、`height()` | 帧号为 `uint64_t`，其余为 `float`。宽高是显示区域尺寸。时间单位为秒，计算帧率前先判断大于零 |
| `line(x,y,x2,y2,color,thickness)`、`rect_filled(x,y,x2,y2,color,rounding)` | 使用显示区域坐标，传两个端点或矩形对角点，默认线宽 1、圆角 0。颜色为 `uint32_t` |
| `circle_filled(x,y,radius,color)`、`draw_text(x,y,color,s)` | 传圆心和半径，或传文本位置与内容。调用效果只持续当前帧 |

`ui` 只在本次回调内有效。文件读写、耗时计算和跨 Mod 查询尽量放到绘制之外，绘制时仅取缓存。配置回调和页面请求可能并发，简单数值可用原子变量，多字段一致性要用同一把锁保护，调用外部接口前先释放锁。

<a id="controls"></a>
### 声明式控件

只想更新声明式控件时，声明 `overlay.ui`，通过 `ctx.overlay_set_panel(panel_json)` 创建面板，再用 `ctx.overlay_set_widget(widget_json)` 指向这个面板。两次调用都返回 `Result`。`overlay_set_primitive(primitive_json)` 提交渲染图元。这组方法不会收到 `ImGuiFrame`。

```cpp
auto r = ctx.overlay_set_panel(R"({"id":"demo","title":"Panel","visible":true})");
if (!r) return r;
return ctx.overlay_set_widget(R"({"id":"note","panel":"demo","type":"text","text":"Ready"})");
```

自定义面板、控件和图元分别最多 8、64、128 个。每次传入 JSON 对象，优先使用带 Mod 前缀的唯一 `id`。首次创建面板要给 `title`。创建控件需要已存在的 `panel` 和 `type`。之后可只传同一个 ID 和要改的字段，例如 `ctx.overlay_set_widget(R"({"id":"note","text":"Done"})")`。这里是对共享描述直接更新，不能套用内置菜单的自动分层恢复规则。

| 控件类型 | 描述中的关键参数 |
| --- | --- |
| `text` | `text` 写显示内容 |
| `button` | `label` 写按钮标题。需要直接执行 C++ 回调时用 `on_menu` 或 `on_imgui` 内的 `ui.button` |
| `toggle` | `value` 是布尔值，默认假 |
| `slider` | 提供数字 `min`、`max`、`value`，最大值须大于最小值 |
| `select` | `options` 是 1 至 32 个非空字符串，`value` 是从 0 开始的整数索引 |
| `input` | `value` 是文本，最多 4096 字节 |

若要修改宿主内置页面，用下方内置菜单接口。把 `panel` 写成 `tools` 不会将这个控件嵌入工具页。

<a id="api"></a>
## 公共 API 与 WebUI

```cpp
using McpToolHandler = std::function<Result(std::string_view args_json, std::string& out_json)>;
Result export_api(std::string_view api, uint32_t major, std::string_view method,
                  McpToolHandler handler, bool web_visible = false);
Result call_api(std::string_view api, uint32_t major, std::string_view method,
                std::string_view args, std::string& out);
Result list_apis(std::string& out);
```

以 `counter@1/status` 为例。`api` 填 `"counter"`，`major` 填整数 `1`，`method` 填 `"status"`。主版本必须大于 0，与清单版本 `1.0.0` 独立。名称、方法名分别限 1 到 64 个英文字母、数字、下划线、点或连字符。每个 Mod 最多导出 128 个方法，同一 Mod 重复注册相同组合会冲突。

**提供方**在 `on_init` 里调用 `export_api`，需要 `api.export`。以下是一个返回固定值的最小实现，实际计数器读取的是原子变量。`true` 还需要 `webui.api`。只给其他原生 Mod 使用时省略最后一个参数。

```cpp
return ctx.export_api("counter", 1, "status",
    [](std::string_view, std::string& out) {
        out = R"({"count":2,"step":1})";
        return zmod::ok();
    }, true);
```

**原生调用方**通常在 `on_ready` 或用户操作时查询。需要特定提供方时在清单加 `"depends":{"org.example.counter":"^1.0.0"}`。请求是最多 16 KiB 的 JSON 对象，无参数传 `"{}"`。成功后 `out` 是最多 64 KiB 的有效 JSON 文本，返回普通文字也要按 JSON 字符串编码。

```cpp
std::string out;
auto r = ctx.call_api("counter", 1, "status", "{}", out);
if (!r) ctx.log_warn("counter@1/status: " + r.message);
else ctx.log_info(out);
```

`list_apis(out)` 返回形如 `{"counter@1/status":{"owner":"org.example.counter","web":true,"failures":0}}` 的对象。多个 Mod 导出相同方法时，原生调用选择后加载的实现，其他方法不受影响。已经选中的方法执行失败时不会重新挑选旧版本。不要在处理方法时递归调用它自己。

**页面调用方**只能访问本 Mod 明确开放的方法。先核对 [mod.json](examples/counter_mod/mod.json) 的 `pages[].calls`，再核对 [HTML](examples/counter_mod/webui/counter.html) 的 `data-action` 和 `data-slot`。下面是 [Worker](examples/counter_mod/webui/counter.js) 的最小读数逻辑。

```js
ZMod.on("refresh", async () => {
  try {
    const data = await ZMod.call("counter@1/status", {});
    ZMod.text("count", data.count);
  } catch {
    ZMod.text("count", "读取失败");
  }
});
```

| [WebUI 接口](webui/zmod.d.ts) | 输入和输出 |
| --- | --- |
| `ZMod.on(action, callback)` | 用 `data-action` 的值匹配操作。回调接收字符串或布尔值，复选框传布尔值。可使用异步函数 |
| `ZMod.call<T>(api, args?)` | 返回 `Promise<T>`，成功值已解析，无需再 `JSON.parse`。请求最多 8 KiB，调用串行，间隔至少 250 毫秒。声明 `calls` 不会自动导出 C++ 方法 |
| `ZMod.text(slot, value)` | 更新所有同名 `data-slot`，写入纯文本，最多 4096 字符。Worker 中不能直接操作 DOM |
| `ZMod.config`、`ZMod.resources` | 只读配置快照与本页资源映射。文本按 UTF-8 提供，图片和字体为 Base64。修改局部变量不会保存到宿主 |

仅在页面内计算的独立 Worker 没有 App 接口。网页调用需要本地控制端口、在线目标，以及 `webui.pages`、`webui.worker`、`webui.api`、`api.export` 和 `app.so`。详见[页面权限与隔离](EXTENSIONS.md)。

<a id="events"></a>
## 消息、事件与回调

| 目的 | 注册 | 触发 | 调用方会拿到什么 |
| --- | --- | --- | --- |
| 收取宿主通知 | `on_notification(point, callback, priority=0)` | 由宿主触发 | 回调收到该通知的 JSON，例如 `task.completed` |
| 通知其他 Mod 刷新 | `subscribe(topic, callback)` | `publish(topic, json)` | 发布方拿到投递状态，没有业务响应体。无人订阅也可成功 |
| 允许订阅者改写或取消 | `on_event(topic, priority, fn, &handle)` | `dispatch_event(topic, input, out)` | 发布方得到显式回复，否则得到最终参数 |

方法均返回 `Result`。消息主题用 `"counter.updated"`，双方都不用手动添加 `message.` 前缀。`publish("counter.updated", R"({"count":2})")` 的订阅回调收到 `{"sender":"org.example.counter","data":{"count":2}}`。通知和消息回调签名为 `Result(std::string_view)`。自定义消息正文须为有效 JSON，最多 64 KiB。

**可取消事件的例子**。把以下订阅放到接收者的 `on_init`。事件回调签名为 `Result(zmod::Event&)`。`priority` 是有符号整数，数值大的先执行，同优先级按注册顺序。若需提前退订，将 `uint64_t` 成员的地址作为第四个参数，之后用 `ctx.unsubscribe(handle)`。

```cpp
return ctx.on_event("demo.before_save", 10, [](zmod::Event& event) {
    if (event.sender() != "org.example.counter") return zmod::ok();
    return event.reply(R"({"accepted":true})");
});
```

发送方执行 `ctx.dispatch_event("demo.before_save", "{}", out)`。来自示例 ID 时，以上处理器写出 `{"accepted":true}`。若无其他订阅者回复，其他来源得到原参数 `{}`。

- `sender()`、`payload()`、`response()` 分别读来源、当前参数、已有回复，视图只在回调内有效。`replace(json)` 修改后续订阅者收到的参数，`reply(json)` 修改给发送者的响应。两者均需检查 `Result`。
- `event.cancel()` 后返回 `zmod::ok()`，后续订阅者停止执行，发送方得到 `ZMOD_ERR_CANCELLED` 和已提交的输出。回调返回错误会丢弃它本次的编辑。
- 每次事件输入或修改最多 16 KiB。派发是同步的，回调返回前发送者会等待。避免持锁发布，也不要等接收者回调同一个正在被锁住的对象。

<a id="registry"></a>
## 注册表、资源和覆盖顺序

注册表保存当前进程的共享 JSON，适合让其他 Mod 追加条目。资源随安装包提供，适合图标和静态文案。两者均按键选择最后加载的贡献者。下例放在 `on_init`，清单声明 `registry.write`。

```cpp
auto r = ctx.define_registry("demo.colors");
if (!r) return r;
return ctx.registry_put("demo.colors", "accent", R"("#337755")");
```

| 方法，均返回 `Result` | 输入与成功结果 |
| --- | --- |
| `define_registry(name)` | 定义集合。名称和条目键限 1 到 96 个 ASCII 字母、数字、点、下划线或连字符 |
| `registry_put(name,key,json)` | 在当前 Mod 自己的层写入一个 JSON 值，最多 16 KiB。字符串也要带 JSON 引号 |
| `registry_get(name,key,out)` | 读当前值，示例返回带引号的 `"#337755"`。缺失时检查 `ZMOD_ERR_NOT_FOUND` |
| `registry_list("",out)`、`registry_list(name,out)` | 前者返回表名到定义者 ID 的映射，后者返回条目键到生效 Mod ID 的映射。要读值还需 `registry_get` |
| `registry_erase(name,key)` | 只删自己的贡献，下一层的值会重新可见。定义、写入和删除都需要 `registry.write` |
| `list_resources(out)` | 返回全局资源键到当前来源 Mod ID 的 JSON 映射 |
| `read_resource(key,bytes,owner={})` | 用逻辑键读取原始字节。省略来源按顺序选择，指定第三个参数可精确读取某个 Mod 的版本 |

例如 A 写入 `accent` 和 `background`，B 后加载且只写 `accent`。读取 `accent` 得到 B，`background` 仍来自 A。B 删除自己的 `accent` 后，A 的条目重新生效。依赖外部定义时先在清单声明 `depends`，统一查询放到 `on_ready`。网页只能读自己声明的本包资源。

<a id="storage"></a>
## 私有存储

| 场景 | 写 | 读 | 生命周期 |
| --- | --- | --- | --- |
| 用户调节步长 | 宿主设置编辑器 | `config_json` 和 `on_config_changed` | 用户配置，初始化和热更新分开处理 |
| 单个存档 | `zmod::save_state(ctx,bytes)` | `zmod::load_state(ctx,out)` | 引入 [storage.hpp](include/zmod/storage.hpp)，单文件最多 1 MiB |
| 多个独立值 | `ctx.storage_put(key,bytes)` | `ctx.storage_get(key,out)` | 默认按 Mod ID 保存到目标应用私有目录，键名只有一段 |
| 有目录层级的文件 | `ctx.write_file(path,bytes)` | `ctx.read_file(path,out)` | 传相对路径，例如 `"cards/one.bin"`。与键值存储分开 |
| 本次运行的临时计数 | 修改成员变量 | 在回调内读取 | 重载后重建，Counter 的计数属于这一类 |

单个存档、键值和文件接口返回 `Result`。`ctx.data_directory(out)` 查询当前 Mod 的数据目录，应用尚未提供目录时可能返回 `ZMOD_ERR_UNSUPPORTED`。默认读写无需 `storage.override` 或 `filesystem.override`。键列表、删除、路径约束和共享权限见 [Provider 手册](PROVIDERS.md)。

<a id="tools"></a>
## MCP 工具、服务与宿主状态

`register_mcp_tool` 和 `register_service` 对接 MCP 工具表。`export_api` 进入另一张公共 API 表，WebUI 的 `ZMod.call` 只查后者。发布工具用 `mcp.tools`。下例放在 `on_init`，对外返回固定的公开信息。

```cpp
return ctx.register_service("demo", 1, "Read demo status",
    [](std::string_view, std::string& out) {
        out = R"({"ready":true})";
        return zmod::ok();
    });
```

| `ctx` 方法，均返回 `Result` | 具体含义 |
| --- | --- |
| `register_mcp_tool(name,description,handler,schema_json,&handle)` | 名称、工具描述、处理函数、输入对象的 JSON Schema 和可选句柄指针。末两项可省略。处理函数与 `export_api` 同签名，需自行校验业务字段 |
| `register_service(name,major,description,handler,schema)` | 版本化工具，最后的 schema 可省略。示例注册的工具名是 `svc.demo.v1` |
| `list_mod_tools(out)`、`service_info("demo",1,out)` | 枚举已注册的工具，或查询这个主版本的工具描述 |
| `call_service("demo",1,"{}",out)` | 等价于 `call_mod_tool("svc.demo.v1","{}",out)`。示例的结果是 `{"ready":true}` |
| `runtime_capabilities(out)`、`zmod_status(out)` | 查询当前宿主能力和模组运行状态。成功时读取 `std::string` 中的 JSON |

表中查询与调用走宿主命令接口，需要调用方具备相应授权，可声明 `host.exec`。注册能力与调用能力分开检查。`call_mod_tool` 只按已注册的 Mod 工具名查找，电脑端 MCP 列表中的任意名称并不保证在这里存在。

<a id="debug"></a>
## 用运行状态定位失败

从 MCP 查询 `zmod_status`，先看 `app` 下的以下字段。以 Counter 为例，键名中的点是 ID 的一部分。

| 观察到的现象 | 检查位置 | 怎样判断 |
| --- | --- | --- |
| 没有面板 | `app.diagnostics["org.example.counter"]` | 找不到记录先检查是否启用、包名范围、目标位数和初始化结果 |
| 找到 Mod，但面板没反应 | 记录内的 `imgui["counter.main"]` | 展开后 `frames` 应增长。`failed` 为真说明绘制回调已失败 |
| 步长没有改变 | 记录内的 `config_updates` | 仅保存文件不会热更新。`NO_CONFIG_LISTENER` 表示未注册监听，`MOD_CONFIG_REJECTED` 表示未接受更新 |
| 网页读不到数 | `app.public_apis["counter@1/status"]` | 核对 `owner`、`web` 和页面 `calls`。`API_METHOD_UNAVAILABLE` 可能是方法不存在或网页无权访问该实现 |
| 方法已停用 | 同一记录的 `failures` | 三次 `ZMOD_ERR_FAILED` 且期间未成功会触发停用。修复无效 JSON 或执行错误后重载 |
| Provider 没被调用 | `app.service_providers` | 核对类别、实现者顺序、模式、调用数和失败数。私有读写还受共享开关限制 |

完整类型声明见 [sdk.hpp](include/zmod/sdk.hpp)、[providers.inc](include/zmod/providers.inc) 和 [WebUI 声明](webui/zmod.d.ts)。

<a id="slots"></a>
## 按类型找接口

先决定自己要改变哪一层。修改工具页标题、加按钮或接管正文，直接看[内置菜单](#menu)。如果逻辑需要响应点击，先选 UI 接口，再在按钮回调中调用对应的业务服务。仅仅显示一份数据，不需要替换该数据的提供者。

| 常见选择 | 如何判断 |
| --- | --- |
| 修改现有页面、弹独立窗口或复用一个组件 | 依次用 `on_menu`、`on_imgui`、`render_component`。前两个决定画在哪里，第三个只在当前帧绘制 |
| 传递一个值、查询一个结果或允许他人改写 | 广播用 `publish`，有明确接口名和版本的请求用 `call_api`，允许多人修改参数或取消用 `dispatch_event` |
| 读一份已有数据、扩充类型描述或接管请求 | 私有数据用文件或键值，公开静态描述用注册表，需要根据请求动态选择结果时才注册 Provider |
| 只读一个状态、长期提供服务或做耗时计算 | 一次查询直接调用并检查 `Result`，注册服务放在 `on_init`，耗时任务用 `schedule_task` 并接收完成通知 |

项目的「24 类」统计的是主要扩展类别。比如 `storage_get`、`storage_put`、`storage_keys` 和 `storage_erase` 都属于存储这一类。配置、事件、注册表、页面桥接等公共方法在本文按用途单列。

有两种方向。`ctx.register_…` 把实现交给宿主，等宿主发起请求。`ctx.call_…`、`ctx.storage_get` 等由你的代码主动发起请求。注册成功不会自动执行一次业务逻辑。

| 类别 | C++ 类型或入口 | 何时用到 |
| --- | --- | --- |
| 1 · 内存服务 | `MemoryProvider` | 宿主的内存服务抽象，与 Mod 的私有文件和键值存储分开 |
| 2 · 搜索服务 | `MemorySearchProvider` | 独立的搜索服务接口，提供者和内存服务可以分别存在 |
| 3 · Hook 服务 | `HookProvider` | 宿主的原生 Hook 后端，与消息订阅和界面回调分开 |
| 4 · MCP 工具 | [register_mcp_tool](#tools) | 发布带参数描述的 JSON 工具 |
| 5 · 声明式界面 | [overlay_set_panel / overlay_set_widget](#controls) | 提交描述某个面板或控件的 JSON |
| 6 · 断点服务 | `BreakpointProvider` | 宿主调试服务的一类后端，和界面事件无关 |
| 7 · Frida 运行时 | `FridaProvider` | 运行时适配接口，和独立 Python、Lua 服务分开 |
| 8 · IL2CPP | `Il2CppProvider` | 引擎适配层。元数据、布局和类型描述接口另见第 15 至 17 类 |
| 9 · Unreal | `UnrealProvider` | Unreal 引擎适配层 |
| 10 · 命令处理 | `CommandInterceptor` | 宿主命令分发层。仅提供自己的 JSON 方法时用公共 API |
| 11 · 启动阶段 | `InjectionProvider`、`RootMod` | 涉及宿主启动阶段。独立 SDK 中的 Root 端类型见 [root_sdk.hpp](include/zmod/root_sdk.hpp) |
| 12 · Python | [PythonProvider](#scripts) | 按操作名接收 Python 控制请求 |
| 13 · Lua | [LuaProvider](#scripts) | 按不同虚函数处理 Lua 状态、日志等请求 |
| 14 · 原生绘制 | [patch_menu / on_menu](#menu)、[on_imgui](#draw) | 前两者修改内置页，后者注册独立绘制回调。三者均属于 App 端原生 UI |
| 15 · 元数据 | [MetadataProvider](PROVIDERS.md#metadata) | `parse_metadata(format,bytes,out)` 将调用方已有的内容解释成 JSON |
| 16 · 布局 | [RuntimeLayoutProvider](PROVIDERS.md#layout) | `runtime_layout(runtime,version,out)` 查询指定版本的结构说明 |
| 17 · 类型 | [TypeProvider](PROVIDERS.md#type) | `describe_type(name,out)` 按类型名返回 JSON 对象 |
| 18 · 序列化 | [SerializationProvider](PROVIDERS.md#codec) | `serialize` 编码为字节，`deserialize` 解回 JSON，注意保留零字节 |
| 19 · 文件 | [FileSystemProvider](PROVIDERS.md#files) | `read_file` 和 `write_file` 用相对路径读写多层目录中的文件 |
| 20 · 键值 | [StorageProvider](PROVIDERS.md#kv) | `storage_get` 和 `storage_put` 按单一键名保存二进制值 |
| 21 · 组件 | [RendererProvider](PROVIDERS.md#renderer) | `render_component(name,props)` 根据命名组件和 JSON 属性在当前 ImGui 帧内绘制 |
| 22 · 翻译 | [LanguageProvider](PROVIDERS.md#language) | `translate(locale,key,out)` 返回普通文本。查不到时默认回退到键名 |
| 23 · 任务 | [TaskProvider](PROVIDERS.md#task) | `run_task` 同步得到结果，`schedule_task` 先拿到任务号再等通知 |
| 24 · 输入 | [InputProvider](PROVIDERS.md#input) | `input_shortcut` 解释已经识别的组合键，`input_action` 单独分发业务动作 |

<a id="menu"></a>
## 修改 App 端内置菜单

这里的 App UI 是模块在目标进程里绘制的悬浮菜单。改内置页面需要编译 `app.so`，在 `mod.json` 中声明 `"capabilities":["overlay.menu"]`。不需要额外申请 `host.exec`、`overlay.ui` 或 `overlay.imgui`。有些早期 3.0.0 宿主没有这组可选接口，以 `ctx.has_menu_api()` 为准。

| 想改哪里 | 用哪个入口 | 实际影响 |
| --- | --- | --- |
| 内置「工具」页的中英文名字、顺序 | `patch_menu("tools", style)` | 页签和跳转列表同步更新，当前选中页保持不变 |
| 保留原有控件，再增加按钮 | `on_menu("tools", MenuSlot::Before, fn)` 或 `After` | 在页面顶部或底部添加可滚动区域 |
| 接管内置页整个正文 | `on_menu("tools", MenuSlot::Body, fn)` | 选中此页时绘制你的正文，宿主原正文暂停绘制，其他区域仍保留 |
| 另开独立悬浮窗或画前景图形 | [on_imgui](#draw) | 使用 `overlay.imgui`，标题非空时创建独立窗口，空标题用于前景绘制 |
| 只想添加由宿主管理的表单 | [overlay_set_panel / overlay_set_widget](#controls) | 使用 `overlay.ui`，显示在「脚本与扩展 → 扩展控件」 |
| 在模块管理器里做 HTML 页面 | [WebUI 页面桥接](#api) | 页面运行在 WebUI 中，与原生菜单的页面 ID 分开 |

### 一次修改的完整过程

以下代码放到 `on_init` 里。它重命名「工具」页并把该页移到本组前面，在原有内容上面加一个按钮。计数器状态保存在闭包里，切换页面不会清空。完整可编译工程见 [Menu](examples/menu_mod/README.md)。

```cpp
if (!ctx.has_menu_api()) return zmod::err(ZMOD_ERR_UNSUPPORTED, "MENU_API_UNAVAILABLE");
auto r = ctx.patch_menu("tools", {.title_zh = "我的工具", .title_en = "My tools", .order = -10});
if (!r) return r;
return ctx.on_menu("tools", zmod::MenuSlot::Before,
    [count = 0u](zmod::ImGuiFrame& ui) mutable {
        if (ui.button("Add")) ++count;
        ui.same_line();
        ui.text("Count = " + std::to_string(count));
    });
```

| 方法 | 参数、默认行为与返回值 |
| --- | --- |
| `bool has_menu_api()` | 检查宿主 ABI 表的长度和可选函数指针。返回真表示有入口，权限在注册时检查 |
| `Result patch_menu(std::string_view page, const MenuStyle& style)` | `page` 取下表固定 ID。`MenuStyle` 可按顺序指定 `title_zh`、`title_en`、`order` 中的一项或多项。省略的字段保留原值。重复设置某个字段会更新本 Mod 在该字段的值 |
| `Result on_menu(std::string_view page, MenuSlot slot, ImGuiHandler fn)` | 注册回调，`fn` 的签名为 `void(zmod::ImGuiFrame&)`。仅选中并绘制该页时调用。一个 Mod 在同一页每个区域最多注册一次。可以分别注册三个区域，每次都要检查返回值 |

标题为 UTF-8 文本，每种语言最多 128 字节，不能使用换行、空白标题或 ImGui 的 `##` 隐藏标识。空字符串表示不修改。`order` 为 -1000 到 1000 的整数，未修改的页面是 0。小的排在前面，同值保留默认顺序。显式设置 `.order = 0` 可以覆盖前一个 Mod 的排序。标题改变后仍使用原始 ID 注册。

### 内置页面 ID

| 分组 | 按默认页签顺序排列的 ID |
| --- | --- |
| 浏览与对象 | `scene` 场景、`types` IL2CPP、`unreal` Unreal、`resources` Unity 资源、`rendering` 渲染 |
| 分析与调试 | `memory` 内存、`debug` 调试、`workflow` 调试项目、`tools` 工具 |
| 脚本与扩展 | `lua` Lua 脚本、`python` Python、`mods` ZMod 织入、`logic` AI 逻辑、`controls` 扩展控件 |
| 系统与记录 | `dump` Dump 数据、`logs` MCP 调用日志、`settings` 设置 |

`controls` 在有扩展面板或菜单绘制回调时才出现。仅改名不会自动生成内容。改名、排序和区域回调都作用于一级页面。此版本没有为每个内置按钮或二级页签分配可替换 ID，也不提供修改目标应用原生 View 树的接口。

### 两个 Mod 改同一页

假设 A 先加载，B 后加载。B 只改英文标题并接管正文。下表中每一行独立决定结果。

| 工具页区域或字段 | A | B | 生效结果 |
| --- | --- | --- | --- |
| 中文标题 | 我的工具 | 未设置 | 我的工具 |
| 英文标题 | My tools | Toolbox | Toolbox |
| 顺序 | -10 | 未设置 | -10 |
| Before | 计数器 | 未注册 | A 的计数器 |
| Body | 旧版工具页 | 新版工具页 | B 的新版工具页 |
| After | 未注册 | 未注册 | 没有额外底栏 |

同一页面的同一区域只运行最后一个可用回调，区域内的按钮不会逐个合并。停用 B 并重载后恢复 A 的正文和英文标题。两个 Mod 都移除后恢复宿主默认菜单。若回调抛出 SDK 能捕获的 C++ 异常，宿主停用该回调，其他区域仍工作。正文失败时当帧回到宿主正文，下一帧重新选择可用实现。原生崩溃和死锁不在此保护范围内。

### 排查注册与绘制

| 注册结果或现象 | 检查方式 |
| --- | --- |
| `MENU_API_UNAVAILABLE` | 更新宿主和 SDK。允许降级时，在 `has_menu_api()` 为假时跳过注册并返回 `zmod::ok()` |
| `CAPABILITY_DENIED:overlay.menu` | 检查当前生效的清单。单独声明 `overlay.imgui` 只允许增加独立绘制回调 |
| `UNKNOWN_MENU_PAGE` | 使用小写固定 ID，例如 `tools`，不要传显示标题或组名 |
| `INVALID_MENU_PATCH` | 检查标题、排序范围、样式是否为空和区域枚举 |
| `DUPLICATE_MENU_SLOT` | 同一个 Mod 对同一区域重复注册，返回 `ZMOD_ERR_CONFLICT`。把多个控件放在一个绘制回调中 |
| 注册成功但计数不动 | 查 `zmod_status` 的 `app.diagnostics["org.example.menu"].menu.tools.before`。打开页面后 `frames` 应增加。`failed` 为真时查日志，若为假则检查是否被后加载的同区域回调覆盖 |

<a id="scripts"></a>
## Python 和 Lua 回调怎样分流

两个接口分别接收宿主的脚本服务请求。它们都由 `app.so` 提供，安装计数示例不会额外安装语言运行时。想知道请求有没有到达，参考 [Studio](examples/studio_mod/src/app_mod.cpp) 里的 `PythonCounter` 和 `LuaCounter`。它们只更新各自的计数器并放行。

| 注册入口 | 对应回调 | 参数含义 |
| --- | --- | --- |
| `register_python_provider` | `handle_control(op, json, out, next)` | `op` 是操作名，`json` 是请求文本。Python 的各个操作进入同一个方法 |
| `register_lua_provider` | `status_json(out,next)`、`reset(out,next)` | 状态查询与重置分开派发，只需重写关心的方法 |
| 同上 | `logs(clear,out,next)` | `bool clear` 表示请求方是否要求清理日志 |
| 同上 | `execute(input,out,next)`、`execute_main_thread(input,timeout_ms,out,next)` | 后者额外携带 `int32_t` 类型的毫秒超时参数 |

两种注册方法的参数依次是对应基类的 `std::unique_ptr`、模式、优先级和可选句柄指针。默认模式为 `ZMOD_PROVIDER_OVERRIDE`，优先级默认 0。Studio 传 `ZMOD_PROVIDER_WRAP`，清单声明 `python.wrap` 与 `lua.wrap`。两者可以分开注册，缺少相应宿主入口会返回 `ZMOD_ERR_UNSUPPORTED`。

回调中的文本输入是 `std::string_view`，输出是 `std::string&`，最后的 `const Next&` 属于脚本服务。只观察请求时返回 `zmod::pass_through()`。想读取下层结果时先检查 `next.call(out)` 的返回值。脚本接口和十类通用 Provider 用的是不同注册表，不能把脚本句柄交给 `unregister_provider`。
