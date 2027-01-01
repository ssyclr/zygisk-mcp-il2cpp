#include <zmod/sdk.hpp>

class Menu final : public zmod::AppMod {
public:
    zmod::Result on_init(zmod::AppContext& ctx) override {
        if (!ctx.has_menu_api()) return zmod::err(ZMOD_ERR_UNSUPPORTED, "MENU_API_UNAVAILABLE");
        auto r = ctx.patch_menu("tools", {.title_zh = "我的工具", .title_en = "My tools", .order = -10});
        if (!r) return r;
        return ctx.on_menu("tools", zmod::MenuSlot::Before,
            [count = 0u](zmod::ImGuiFrame& ui) mutable {
                if (ui.button("Add")) ++count;
                ui.same_line();
                if (ui.button("Reset")) count = 0;
                ui.text("Count = " + std::to_string(count));
            });
    }
};

ZMOD_REGISTER_APP_MOD(Menu)
