# ZMod 3.0.0 · 十类 Provider 接口

**调用一个服务**时，在 App Mod 里直接写 `ctx.translate("zh-CN", "demo.start", text)`。**改变服务的实现**时，才需要继承 `zmod::LanguageProvider` 并调用 `ctx.register_language_provider(...)`。安装了别人的语言包，自己的 Mod 只想显示翻译，就只写第一种代码。

下文沿用 [App SDK 接口手册](API.md) 的 `ctx` 和 [Result 约定](API.md#result)。所有方法通过 `<zmod/sdk.hpp>` 引入，完整类型定义在 [providers.inc](include/zmod/providers.inc)。[Provider Lab](examples/provider_lab_mod/src/app_mod.cpp) 同时提供下面十种实现和调用示例。

## 注册一次，处理哪些请求由回调决定

假设 A 提供了 `demo.start` 和 `demo.stop` 的中文翻译。B 后加载，只想修改中文的「开始」。B 的清单加 `"capabilities":["language.override"]`，在自己的 `src/app_mod.cpp` 中实现以下代码。

```cpp
#include <zmod/sdk.hpp>

struct Labels final : zmod::LanguageProvider {
    zmod::Result translate(std::string_view locale, std::string_view key,
                           std::string& out, const Next&) override {
        if (locale != "zh-CN" || key != "demo.start") return zmod::pass_through();
        out = "开始";
        return zmod::ok();
    }
};

class LanguagePack final : public zmod::AppMod {
    uint64_t handle_ = 0;
public:
    zmod::Result on_init(zmod::AppContext& ctx) override {
        return ctx.register_language_provider(std::make_unique<Labels>(),
                                             ZMOD_PROVIDER_OVERRIDE, 0, &handle_);
    }
};

ZMOD_REGISTER_APP_MOD(LanguagePack)
```

| 传给注册方法的参数 | 谁拥有它，什么时候用 |
| --- | --- |
| `std::unique_ptr<LanguageProvider> provider` | 必填。以 `std::make_unique` 构造并移交。注册成功后由宿主管理，失败后 SDK 释放，调用者不能继续使用原指针 |
| `ZModProviderMode mode` | 默认 `ZMOD_PROVIDER_OVERRIDE`。包裹现有实现时传 `ZMOD_PROVIDER_WRAP` 并声明 `language.wrap`。只声明 wrap 权限却省略 mode 会尝试注册 override 并被拒绝 |
| `int32_t priority` | 默认 0。先比较 Mod 加载顺序，靠后的先处理。同一 Mod 内 wrap 在 override 前，同模式优先级高的先，同分后注册的先 |
| `uint64_t* handle` | 默认 `nullptr`。需要主动注销时传出参地址。成功后用 `ctx.unregister_provider(handle_)` 撤销自己的注册。它不会撤销正在执行的回调 |

上述四个参数的顺序和默认值适用于本页全部十类注册方法。`ctx.has_provider_api()` 返回 `bool`，只检查宿主表里有没有注册、调用和移除入口。它无法判断权限或某个自定义格式是否可用。每类最多注册 64 个实现，初始化失败或卸载时宿主清理注册。

| B 的回调行为 | 调用者实际得到的结果 |
| --- | --- |
| 请求中文的 `demo.start`，填写 `out` 后返回 `ok()` | 返回 B 的「开始」，不执行 A |
| 请求 `demo.stop`，返回 `pass_through()` | 转给 A，若 A 也放行则查内置翻译 |
| B 返回 `err(ZMOD_ERR_INVALID_ARG, "BAD_KEY")` | 本次调用立即失败，A 不执行 |
| 先 `next.call(out)`，在成功后修改结果并返回 `ok()` | 调用者得到 B 加工过的下层结果 |
| 已执行 `next.call(out)` 又返回 `pass_through()` | 使用下层的原始结果。对 `out` 的修改不会生效，下层只执行一次 |

**想在已有翻译前加前缀**，把上例的 `translate` 换成下列方法，并改用 wrap 模式。`next.caller()` 可读取发起请求的 Mod ID。`next` 仅在当前回调中有效，写入、删除和绘制这类无返回数据的操作用 `next.call()`。

```cpp
zmod::Result translate(std::string_view locale, std::string_view key,
                       std::string& out, const Next& next) override {
    if (locale != "zh-CN" || key != "demo.start") return zmod::pass_through();
    auto r = next.call(out);
    if (!r) return r;
    out = "[B] " + out;
    return zmod::ok();
}
```

## 调用端与实现端对照

以下所有调用和实现方法均返回 `zmod::Result`。调用端 `out` 为 `std::string&`，失败时本页同步服务会清空它。其他文本或二进制输入均为 `std::string_view`。实现端的最后一个参数均为 `const Next&`。只重写自己关心的方法，未重写的方法默认放行。

| 调用方写 `ctx.方法` | 提供方继承的类型和重写的方法 | 注册方法与权限前缀 |
| --- | --- | --- |
| [parse_metadata](#metadata) | `MetadataProvider::parse(format,bytes,out,next)` | `register_metadata_provider` · `metadata` |
| [runtime_layout](#layout) | `RuntimeLayoutProvider::describe(runtime,version,out,next)` | `register_runtime_layout_provider` · `runtime_layout` |
| [describe_type](#type) | `TypeProvider::describe(name,out,next)` | `register_type_provider` · `type` |
| [serialize / deserialize](#codec) | `SerializationProvider::encode(format,json,out,next)`、`decode(format,bytes,out,next)` | `register_serialization_provider` · `serialization` |
| [read_file / write_file / remove_file / list_files](#files) | `FileSystemProvider::read(path,out,next)`、`write(path,bytes,next)`、`remove(path,next)`、`list(dir,out,next)` | `register_filesystem_provider` · `filesystem` |
| [storage_get / storage_put / storage_erase / storage_keys](#kv) | `StorageProvider::get(key,out,next)`、`put(key,bytes,next)`、`erase(key,next)`、`keys(out,next)` | `register_storage_provider` · `storage` |
| [render_component](#renderer) | `RendererProvider::draw(name,props,ui,next)` | `register_renderer_provider` · `renderer` |
| [translate](#language) | `LanguageProvider::translate(locale,key,out,next)` | `register_language_provider` · `language` |
| [run_task / schedule_task / cancel_task](#task) | `TaskProvider::run(name,json,out,next)`，调度和取消由宿主管理 | `register_task_provider` · `task` |
| [input_action / input_shortcut](#input) | `InputProvider::action(name,json,out,next)`、`shortcut(chord,json,out,next)` | `register_input_provider` · `input` |

清单中把第三列前缀和 `.override` 或 `.wrap` 拼在一起。只有实现服务才需要这两种权限。下面每个例子中的 `lab.*`、`virtual/title` 由 Provider Lab 提供。使用外部实现时先加载它或声明依赖。默认格式名、语言名、翻译键、版本名、类型名、任务名和动作名限 1 到 96 个 ASCII 字母、数字、点、下划线或连字符。

<a id="metadata"></a>
## 1. parse_metadata(format, bytes, out)

`format` 选择解析器，`bytes` 是已经拿到的原始数据，`out` 必须是有效 JSON。内置 `"json"` 验证后原样返回。`ctx.parse_metadata("lab.title","Sample card",out)` 由示例转成 `{"title":"Sample card"}`。如果传 `"json"` 和未带引号的 `Sample card`，返回 `ZMOD_ERR_INVALID_ARG`。

<a id="layout"></a>
## 2. runtime_layout(runtime, version, out)

`runtime` 是命名空间，`version` 传字符串。`ctx.runtime_layout("lab","2",out)` 返回 `{"fields":["title","locale"]}`，版本 `"1"` 只包含 `title`。回退实现查注册表 `layout.lab` 的键 `2`。找不到返回 `ZMOD_ERR_NOT_FOUND`，返回值必须为 JSON 对象。

<a id="type"></a>
## 3. describe_type(name, out)

`ctx.describe_type("i32",out)` 默认得到 `{"type":"i32"}`。宿主先查 `types` 注册表，再尝试内置的 `bool`、`i32`、`i64`、`f32`、`f64`、`string`、`bytes`。提供方可为 `lab.Card` 等自定义名称返回包含属性说明的 JSON 对象。前面三种接口都处理调用者提供的数据或已注册的描述，不会自动恢复混淆符号。

<a id="codec"></a>
## 4. serialize(format, json, out) 和 deserialize(format, bytes, out)

编码要求输入有效 JSON，可输出任意字节。解码反过来，输出要能通过 JSON 校验。内置 `json` 保留原文。下面在返回 `zmod::Result` 的函数中做一次往返，换成示例格式 `lab.card` 时会经过带零字节的二进制头。

```cpp
std::string encoded, decoded;
auto r = ctx.serialize("json", R"({"score":7})", encoded);
if (!r) return r;
r = ctx.deserialize("json", encoded, decoded);
if (!r) return r;
return decoded == R"({"score":7})" ? zmod::ok()
                                    : zmod::err(ZMOD_ERR_FAILED, "ROUND_TRIP_FAILED");
```

传二进制时保留长度，例如 `std::string_view(ptr, size)`。用只有指针的构造函数会在第一个零字节处截断。

<a id="files"></a>
## 5. 文件接口

| 调用 | 成功结果 |
| --- | --- |
| `ctx.write_file("cards/a.bin", bytes)` | 默认创建所需目录，写临时文件后替换目标 |
| `ctx.read_file("cards/a.bin", out)` | `out` 是原始字节，文件不存在时返回 `ZMOD_ERR_NOT_FOUND` |
| `ctx.list_files("", out)`、`ctx.list_files("cards", out)` | 列根目录或指定目录。默认排序，目录名带 `/`，例如 `["cards/"]` 和 `["a.bin"]`。列表只含直接子项 |
| `ctx.remove_file("cards/a.bin")` | 删除指定文件，无输出参数 |

默认根目录是目标应用 files 下的 `zmod/<调用方ID>/files`。路径总长最多 240 个字符，每段最多 96。用 `/` 分段，段内限 ASCII 字母、数字、下划线、连字符和点，不允许空段、点开头或符号链接跳转。列表返回的目录名带尾斜杠，再传给 `list_files` 前要去掉尾斜杠。

<a id="kv"></a>
## 6. 键值接口

`ctx.storage_put("theme", "dark")` 保存原始字节，`ctx.storage_get("theme", out)` 得到普通文本 `dark`。`ctx.storage_keys(out)` 返回 JSON 数组，例如 `["theme"]`。`ctx.storage_erase("theme")` 删除该键。读不存在的键返回 `ZMOD_ERR_NOT_FOUND`，可按[首次启动示例](API.md#result)填默认值。

默认目录为 `zmod/<调用方ID>/kv`。键采用文件路径的单段规则，不能含 `/`。文件与键值单次数据上限 1 MiB。**跨 Mod 共享由调用者决定**。只有调用方声明 `filesystem.share` 或 `storage.share` 才让其他 Mod 的对应 Provider 参与处理。启用后对方可能读取或改变数据。同进程原生代码之间没有进程级隔离。

<a id="renderer"></a>
## 7. render_component(name, props)

只能在当前 `on_imgui` 回调内调用，`props` 为不超过 16 KiB 的 JSON 对象。内置 `text` 要求 `text` 字段是字符串。实际绘制发生在 `RendererProvider::draw` 收到的 `zmod::ImGuiFrame& ui` 上，不需要返回字符串。

```cpp
return ctx.on_imgui("demo.banner", "Banner", [ctx](zmod::ImGuiFrame& ui) {
    auto r = ctx.render_component("text", R"({"text":"Ready"})");
    if (!r) ui.text("Component unavailable");
});
```

注册面板需 `overlay.imgui`。在 `on_ready` 或后台线程调用会收到 `ZMOD_ERR_UNSUPPORTED` 和 `NO_ACTIVE_IMGUI_FRAME`。

<a id="language"></a>
## 8. translate(locale, key, out)

`ctx.translate("zh-CN","demo.start",out)` 得到普通文本。未命中 Provider 时依次查 `i18n.zh-CN`、`i18n.zh`、`i18n.en` 的同名键。注册表值必须是 JSON 字符串。如果都没找到，调用仍成功，`out` 等于 `demo.start`。界面直接显示键名时先检查拼写和语言数据。

<a id="task"></a>
## 9. 任务接口

| 接口 | 执行位置及返回值 |
| --- | --- |
| `ctx.run_task(name, json, out)` | 在调用线程同步执行 `TaskProvider::run`，返回执行结果。未安装对应实现时通常得到 `ZMOD_ERR_NOT_FOUND` |
| `ctx.schedule_task(name, json, delay_ms, id)` | `delay_ms` 为 `uint32_t` 毫秒，0 表示尽快执行。`uint64_t& id` 成功时写入任务号。此时只确认入队，调用方需 `task.schedule` |
| `ctx.cancel_task(id)` | 只能取消自己尚未开始的任务。任务已开始、已结束或不属于自己时返回 `ZMOD_ERR_NOT_FOUND` |

`json` 必须是最多 16 KiB 的对象，完成结果是最多 16 KiB 的 JSON。`ctx.has_task_queue()` 只检查排队和取消入口。先在 `on_init` 注册通知，再在 `on_ready` 或用户点击时提交任务。下例需要 Provider Lab 提供 `lab.measure`。把两段放在同一个 `AppMod` 子类中。

```cpp
zmod::Result on_init(zmod::AppContext& ctx) override {
    return ctx.on_notification("task.completed", [ctx](std::string_view payload) {
        ctx.log_info(std::string(payload));
        return zmod::ok();
    });
}

void on_ready(zmod::AppContext& ctx) override {
    uint64_t id = 0;
    auto r = ctx.schedule_task("lab.measure", "{}", 0, id);
    if (!r) ctx.log_warn("schedule_task: " + r.message);
}
```

`task.completed` 只通知提交者。以下 `id` 为示意值，`bytes` 等于输入 `{}` 的字节数。并发提交时按任务号匹配，不能假设通知顺序。

```json
{"id":7,"name":"lab.measure","status":0,"result":{"bytes":2},"error":""}
```

`status` 为实际执行状态码。失败时 `result` 为 `null`，查看 `error`。单个工作线程在宿主就绪后按到期时间处理，可能与前台并发。每个 Mod 最多排队 32 个任务，总计 256 个，延迟上限 24 小时。队列满返回 `ZMOD_ERR_CONFLICT`。卸载会清理未开始的任务，运行中的任务结束后才能卸载，不跨进程重启保留。

<a id="input"></a>
## 10. input_shortcut(chord, json, out) 和 input_action(name, json, out)

`ui.shortcut_pressed("Ctrl+L")` 负责检测按键。`ctx.input_shortcut("Ctrl+L","{}",out)` 负责解释一个已经发生的快捷键。Provider Lab 返回 `{"action":"lab.check"}`。调用方取出 `action` 字段后主动调用 `ctx.input_action("lab.check","{}",out)`，示例返回 `{"accepted":true}`。这两步不会自动串联。

`chord` 允许 1 到 64 个 ASCII 字母、数字、点、下划线、加号或连字符。两者输入都要求最多 16 KiB 的 JSON 对象，输出为 JSON。未被处理时转发到事件 `shortcut.Ctrl+L` 或 `input.lab.check`。实际按键检测依赖输入后端和焦点。

## 调用失败时检查什么

- `INVALID_PROVIDER_REQUEST` 表示进入回调前已被拒绝。先查名称、尺寸、JSON 类型。`INVALID_PROVIDER_RESPONSE` 表示实现返回成功但输出格式错误，例如类型描述返回了数组。
- `PROVIDER_OPERATION_UNHANDLED` 表示没有实现接手且没有内置结果。确认所需 Mod 已启用，查看 `app.service_providers` 的类别、所有者、句柄、顺序、调用数和失败数。
- `PROVIDER_RECURSION` 表示调用链过深或重复进入同一个操作。要取得下层结果用 `next.call`，避免在自己的回调里再次发起相同请求。
- 用 [Provider Lab 联调清单](examples/provider_lab_mod/README.md) 检查实际结果。拥有完整仓库时也可以运行 `bash tests/run_zmod_system.sh`。
