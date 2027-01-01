# ZMod 扩展开发指南

查 C++ 接口的参数和返回值见 [App SDK 接口手册](API.md)，联调参考 [Counter](examples/counter_mod/README.md)。

使用前先按[快速入门](QUICKSTART.md)确定运行端。控制 App 要编译 `app.so`，控制 Root 要编译 `root.so`，双端都参与时必须同时提供两份库。

[Studio](examples/studio_mod) 的页面会调用本 Mod 导出的 App API，因此需要 `app.so`。[Palette](examples/palette_mod) 只在页面里读取随包资源，不调用原生 API，属于免编译的独立 Worker。

## 依赖与兼容范围

```json
{
  "host_version": ">=2.10.0 <4",
  "depends": {"org.zmod.studio": "^1.1.0"},
  "optional_depends": {"org.zmod.palette": "~1.0.0 || ^2.0.0"}
}
```

- 原有的 `["org.zmod.studio"]` 列表等价于要求该 ID 存在，版本范围为 `*`。
- 支持一到三段数字版本，可带前缀 `v`，缺失段补零。支持精确版本、`=`、`<`、`<=`、`>`、`>=`、`^`、`~` 和 `*`。多个比较用空格表示同时满足，用 `||` 表示任选一组。比较符紧贴版本号。尚未实现预发布版本比较。
- v3.0.0 的 Mod 宿主报告 `3.0.0-zmod`，版本约束使用数字部分 `3.0.0` 比较。旧清单中的 `<3` 会阻止加载，确认兼容后再调整范围并重新打包。ABI 仍为 1，调用新接口时检查返回值。
- 缺失、版本不匹配、初始化失败的必需依赖会阻止依赖者启动。可选依赖只在版本兼容且不产生环时优先加载。消费者仍应处理接口不可用的情况。WebUI 显示声明，实际解析结果以当前目标的 `zmod_status` 为准。

## 注册表

注册表在当前目标进程内共享。创建、修改和删除需要声明 `registry.write`。名称和条目键限 1–96 个英文字母、数字、点、下划线或连字符。建议给名称加上组织前缀。

```cpp
auto result = ctx.define_registry("studio.metrics");
if (!result) return result;
return ctx.registry_put("studio.metrics", "requests", R"({"unit":"calls"})");
```

其他 Mod 可以向同一注册表添加条目。先用 `depends` 确保定义者完成初始化。在 `on_ready` 查询全部已加载的贡献。

| 方法 | 用途 |
| --- | --- |
| `registry_list("", out)` | 返回注册表名称到定义者 ID 的 JSON 映射 |
| `registry_list(name, out)` | 返回键到当前生效的 Mod ID 的映射 |
| `registry_get(name, key, out)` | 读取当前生效的 JSON 值 |
| `registry_put(name, key, json)` | 在自己的层写入或更新一项，最多 16 KiB |
| `registry_erase(name, key)` | 删除自己的条目，恢复前一个贡献者的值 |

每个 Mod 最多定义 64 个注册表，贡献 256 个条目。加载顺序靠后的同名键生效，不影响其他键。初始化失败、卸载时自动清理。只存放可以公开的数据。

## 事件

```cpp
return ctx.on_event("studio.counts", 50, [](zmod::Event& event) {
    if (event.sender() != "org.zmod.studio") return zmod::ok();
    return event.replace(event.payload());
});
```

`ctx.dispatch_event(topic, json, out)` 同步调用订阅者。优先级从高到低，同优先级按注册先后。输入和每次提交的 JSON 最多 16 KiB。事件和通知共享 8 层嵌套上限。

- `event.sender()`、`payload()`、`response()` 是本次回调入口的快照。不要保存视图。
- `replace(json)` 修改后续订阅者收到的参数，`reply(json)` 指定返回值。未提供返回值时，发布者得到最终参数。
- 调用 `cancel()` 会停止后续传播，发布者收到 `ZMOD_ERR_CANCELLED` 及已提交的输出。
- 订阅时将句柄地址作为 `on_event` 的第四个参数，随后可用 `ctx.unsubscribe(handle)` 退订。回调失败时丢弃本次编辑，连续三次失败后暂停此订阅，重载恢复。诊断见 `app.event_faults`。
- 生命周期通知包括 `mod.loaded`、`host.ready`、`config.changed` 和 `mod.unloading`。使用 `on_notification` 订阅。这些通知与自定义可取消事件分开处理。

## 版本化公共 API

导出需要 `api.export`。公共接口独立于 MCP 工具表。按名称、主版本和方法逐项选择最后加载的实现，其他方法继续生效。接口名和方法名分别最多 64 个英文字母、数字、点、下划线或连字符。导出示例见 [Studio 源码](examples/studio_mod/src/app_mod.cpp)。

```cpp
return ctx.export_api("sample", 1, "info",
    [](std::string_view args, std::string& out) {
        out = R"({"version":1})";
        return zmod::ok();
    });
```

消费者用 `ctx.list_apis(out)` 发现接口，用 `ctx.call_api("sample", 1, "info", "{}", out)` 调用。请求为 JSON 对象，最大 16 KiB，响应为有效 JSON，最大 64 KiB。拒绝递归调用。连续三次 `ZMOD_ERR_FAILED` 会暂停该方法直至重载。普通参数错误应返回 `ZMOD_ERR_INVALID_ARG`。诊断见 `app.public_apis`。

若需要网页访问，在原生 Mod 中额外声明 `webui.api`，导出时将最后一个参数设为 `true`。页面还须显式声明 `calls`。网页只能调用本 Mod 开放的方法。将这些方法视为本地控制端口可访问的公共入口，验证参数，避免暴露通用命令执行器或敏感信息。

## 资源包与页面脚本

下面是页面相关的清单片段。独立示例可直接打包。

```json
{
  "isolation": "worker",
  "capabilities": ["resources","webui.pages","webui.worker"],
  "resources": {"palette.names":"assets/names.json","palette.theme":"assets/theme.css"},
  "webui": {"pages":[{
    "id":"palette", "title":"色卡", "file":"webui/index.html",
    "worker":"webui/index.js", "resources":["palette.names","palette.theme"]
  }]}
}
```

```sh
python3 sdk/tools/zmod-pack.py sdk/examples/palette_mod -o out/mods/palette-1.0.0.zmod
```

资源限 `assets/` 直接子文件，支持 PNG、JPG、WebP、WOFF2、TTF、JSON、CSS、TXT。文件名主体限英文字母、数字、下划线和连字符。每个包最多 128 个资源，单个 2 MiB。页面只加载自己声明的本包资源，最多 16 个、合计 512 KiB。打包工具生成 SHA-256 校验表。原生 Mod 在 `on_ready` 用 `ctx.list_resources(out)` 查询全局映射，`ctx.read_resource(key, bytes)` 按加载顺序读取，传第三个参数可指定来源 Mod ID。二进制字符串可能含零字节。

页面用 `<style data-resource="palette.theme"></style>` 应用 CSS 或注册字体，字体族名为资源键。图片用 `<img data-resource="logo.icon" alt="Logo">`。文本或 JSON 资源可直接绑定到普通元素。

```html
<button data-action="refresh">刷新</button>
<p data-slot="status"></p>
```

```js
ZMod.on("refresh", async () => {
  const result = await ZMod.call("studio@1/counts");
  ZMod.text("status", result.python + " / " + result.lua);
});
```

这个调用示例需要使用 Studio 的原生宿主，并在页面声明 `"calls":["studio@1/counts"]`。独立 Worker 只能使用本地资源和页面交互。脚本大小上限 128 KiB，单个 Web API 请求最多 8 KiB，串行且间隔至少 250 毫秒。详见 [类型声明](webui/zmod.d.ts)。

- `ZMod.config` 为当前配置快照，`ZMod.resources` 提供页面资源，文本为字符串，图片和字体为 Base64。
- `ZMod.on` 接收点击和表单变更。复选框值是布尔值，其他控件使用字符串。文本、数字、滑块、单选框和下拉框均可使用 `data-action`。
- `ZMod.text` 只写文本，每次最多 4096 个字符。配置预览或重新打开页面会重建 Worker，持久化配置通过宿主编辑器保存。

## 隔离边界

独立 Worker 模组不能声明原生载荷或原生权限。页面在沙箱 iframe 内显示，脚本在独立 Web Worker 执行，不能直接使用 DOM 或 Root 桥。控制器监测心跳、脚本异常和消息频率，超时会终止当前 Worker。重新选择页面可恢复。它依赖 WebView 支持 Blob Worker，并未提供独立 Android 进程或内存配额。

原生 Mod 仍是受信任代码。事件和公共 API 有独立故障计数，ImGui 回调失败时单独停用。原生段错误、死锁或内存破坏仍可能影响整个宿主。
