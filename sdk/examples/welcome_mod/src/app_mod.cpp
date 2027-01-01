#include <zmod/sdk.hpp>

class Welcome final : public zmod::AppMod {
public:
    zmod::Result on_init(zmod::AppContext& ctx) override {
        return ctx.on_imgui("welcome.panel", "Welcome", [ctx, count = 0u](zmod::ImGuiFrame& ui) mutable {
            ui.text(ctx.process_name());
            ui.text(ctx.host_version());
            if (ui.button("Count")) ++count;
            ui.text("Count = " + std::to_string(count));
        });
    }
};

ZMOD_REGISTER_APP_MOD(Welcome)
