#include <zmod/sdk.hpp>
#include "overlay/json.h"
#include <atomic>
#include <mutex>

namespace {
struct Counters {
    std::atomic<unsigned> python{0}, lua{0};
};

// Observe operations, never store source text or change execution results.
class PythonCounter final : public zmod::PythonProvider {
    Counters& counts;
public:
    explicit PythonCounter(Counters& c) : counts(c) {}
    zmod::Result handle_control(std::string_view, std::string_view, std::string&, const Next&) override {
        ++counts.python;
        return zmod::pass_through();
    }
};

class LuaCounter final : public zmod::LuaProvider {
    Counters& counts;
    zmod::Result count() { ++counts.lua; return zmod::pass_through(); }
public:
    explicit LuaCounter(Counters& c) : counts(c) {}
    zmod::Result status_json(std::string&, const Next&) override { return count(); }
    zmod::Result execute(std::string_view, std::string&, const Next&) override { return count(); }
    zmod::Result execute_main_thread(std::string_view, int32_t, std::string&, const Next&) override { return count(); }
    zmod::Result logs(bool, std::string&, const Next&) override { return count(); }
    zmod::Result reset(std::string&, const Next&) override { return count(); }
};

class Studio final : public zmod::AppMod {
    Counters counts;
    std::mutex mutex;
    std::string title = "Studio";
    bool meter = true;
    float scale = 60;
    zmod::Result update(std::string_view data) {
        OverlayJson::Value v;
        if (!OverlayJson::parse(std::string(data), v) || v["title"].str().empty() ||
            v["title"].string.size() > 144 || v["show_meter"].kind != OverlayJson::Value::Bool)
            return zmod::err(ZMOD_ERR_INVALID_ARG, "INVALID_STUDIO_CONFIG");
        std::lock_guard lock(mutex);
        title = v["title"].str();
        meter = v["show_meter"].flag;
        return zmod::ok();
    }
public:
    zmod::Result on_init(zmod::AppContext& ctx) override {
        if (!ctx.config_json().empty()) {
            if (auto r = update(ctx.config_json()); !r) return r;
        }
        auto r = ctx.on_config_changed([this](std::string_view json) { return update(json); });
        if (!r) return r;
        r = ctx.define_registry("studio.metrics");
        if (!r) return r;
        r = ctx.registry_put("studio.metrics", "requests", R"({"unit":"calls"})");
        if (!r) return r;
        r = ctx.export_api("studio", 1, "counts", [this,ctx](std::string_view, std::string& out) {
            std::string data = "{\"python\":" + std::to_string(counts.python.load()) +
                               ",\"lua\":" + std::to_string(counts.lua.load()) + "}";
            return ctx.dispatch_event("studio.counts", data, out);
        }, true);
        if (!r) return r;
        r = ctx.register_python_provider(std::make_unique<PythonCounter>(counts), ZMOD_PROVIDER_WRAP);
        if (!r) return r;
        r = ctx.register_lua_provider(std::make_unique<LuaCounter>(counts), ZMOD_PROVIDER_WRAP);
        if (!r) return r;
        return ctx.on_imgui("studio.dashboard", "ZMod Studio", [this](zmod::ImGuiFrame& ui) {
            std::lock_guard lock(mutex);
            ui.text(title);
            ui.separator();
            ui.text("Python   " + std::to_string(counts.python.load()) + "    Lua   " + std::to_string(counts.lua.load()));
            if (ui.button("Reset counters")) { counts.python = 0; counts.lua = 0; }
            ui.checkbox("Frame meter", meter);
            if (meter) {
                ui.slider_float("Target FPS", scale, 15, 120);
                const float ratio = ui.delta_time() > 0 ? 1.f / (ui.delta_time() * scale) : 0.f;
                ui.progress(ratio);
                ui.rect_filled(12, 12, 132, 17, 0x80413830u, 2);
                ui.rect_filled(12, 12, 12 + 120 * std::min(ratio, 1.f), 17, 0xff8ce3a0u, 2);
            }
        });
    }
};
}
ZMOD_REGISTER_APP_MOD(Studio)
