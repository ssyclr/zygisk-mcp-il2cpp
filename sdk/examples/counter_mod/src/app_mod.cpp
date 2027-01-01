#include <zmod/sdk.hpp>
#include "overlay/json.h"
#include <atomic>
#include <cmath>

class Counter final : public zmod::AppMod {
    // 配置、绘制和页面请求可能并发。这里两个数可以独立读取。
    std::atomic<unsigned> step_{1};
    std::atomic<unsigned> count_{0};

    zmod::Result configure(std::string_view json) {
        OverlayJson::Value config;
        if (!OverlayJson::parse(std::string(json), config))
            return zmod::err(ZMOD_ERR_INVALID_ARG, "INVALID_JSON");
        const double step = config["step"].num();
        if (!(step >= 1 && step <= 10 && std::floor(step) == step))
            return zmod::err(ZMOD_ERR_INVALID_ARG, "STEP_OUT_OF_RANGE");
        step_ = static_cast<unsigned>(step);
        return zmod::ok();
    }

public:
    zmod::Result on_init(zmod::AppContext& ctx) override {
        if (!ctx.config_json().empty()) {
            if (auto r = configure(ctx.config_json()); !r) return r;
        }
        auto r = ctx.on_config_changed([this](std::string_view json) {
            return configure(json);
        });
        if (!r) return r;

        // 网页只读取数字，不接收或执行命令。
        r = ctx.export_api("counter", 1, "status",
            [this](std::string_view, std::string& out) {
                out = "{\"count\":" + std::to_string(count_.load()) +
                      ",\"step\":" + std::to_string(step_.load()) + "}";
                return zmod::ok();
            }, true);
        if (!r) return r;

        return ctx.on_imgui("counter.main", "Counter", [this](zmod::ImGuiFrame& ui) {
            const unsigned step = step_.load();
            ui.text("Step = " + std::to_string(step));
            if (ui.button("Add")) count_ += step;
            ui.same_line();
            if (ui.button("Reset")) count_ = 0;
            ui.text("Count = " + std::to_string(count_.load()));
        });
    }

    void on_ready(zmod::AppContext& ctx) override {
        ctx.log_info("Counter ready");
    }
};

ZMOD_REGISTER_APP_MOD(Counter)
