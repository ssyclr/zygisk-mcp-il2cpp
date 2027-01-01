#include <zmod/sdk.hpp>
#include "overlay/json.h"
#include <atomic>

namespace {
using namespace zmod;
using View = std::string_view;
using OverlayProtocol::quote;

struct Metadata final : MetadataProvider {
    Result parse(View format, View bytes, std::string& out, const Next&) override {
        if (format != "lab.title") return pass_through();
        out = "{\"title\":" + quote(std::string(bytes)) + "}";
        return ok();
    }
};

struct Layout final : RuntimeLayoutProvider {
    Result describe(View runtime, View version, std::string& out, const Next&) override {
        if (runtime != "lab" || (version != "1" && version != "2")) return pass_through();
        out = version == "1" ? R"({"fields":["title"]})" : R"({"fields":["title","locale"]})";
        return ok();
    }
};

struct Types final : TypeProvider {
    Result describe(View name, std::string& out, const Next&) override {
        if (name != "lab.Card") return pass_through();
        out = R"({"type":"object","properties":{"title":{"type":"string"}}})";
        return ok();
    }
};

struct Codec final : SerializationProvider {
    Result encode(View format, View json, std::string& out, const Next&) override {
        if (format != "lab.card") return pass_through();
        out.assign("LAB\0",4);
        out.append(json);
        return ok();
    }
    Result decode(View format, View bytes, std::string& out, const Next&) override {
        if (format != "lab.card") return pass_through();
        if (!bytes.starts_with(View("LAB\0",4))) return err(ZMOD_ERR_INVALID_ARG,"BAD_CARD_HEADER");
        out = bytes.substr(4);
        return ok();
    }
};

struct Files final : FileSystemProvider {
    Result read(View path, std::string& out, const Next& next) override {
        if (path != "virtual/title") return next.call(out);
        out = "Sample card";
        return ok();
    }
};

struct Storage final : StorageProvider {
    Result put(View key, View bytes, const Next& next) override {
        if (key == "last-card" && bytes.size() > 4096) return err(ZMOD_ERR_INVALID_ARG,"CARD_TOO_LARGE");
        return next.call();
    }
};

struct Banner final : RendererProvider {
    Result draw(View name, View props, ImGuiFrame& ui, const Next&) override {
        if (name != "lab.banner") return pass_through();
        OverlayJson::Value v;
        if (!OverlayJson::parse(std::string(props),v)) return err(ZMOD_ERR_INVALID_ARG);
        ui.text(v["text"].str());
        ui.separator();
        return ok();
    }
};

struct Language final : LanguageProvider {
    Result translate(View locale, View key, std::string& out, const Next&) override {
        if (key != "lab.title") return pass_through();
        out = locale.starts_with("zh") ? "接口自测" : "Provider checks";
        return ok();
    }
};

struct Tasks final : TaskProvider {
    Result run(View name, View payload, std::string& out, const Next&) override {
        if (name != "lab.measure") return pass_through();
        out = "{\"bytes\":" + std::to_string(payload.size()) + "}";
        return ok();
    }
};

struct Input final : InputProvider {
    Result shortcut(View chord, View, std::string& out, const Next&) override {
        if (chord != "Ctrl+L" && chord != "DoubleTap") return pass_through();
        out = R"({"action":"lab.check"})";
        return ok();
    }
    Result action(View action, View, std::string& out, const Next&) override {
        if (action != "lab.check") return pass_through();
        out = R"({"accepted":true})";
        return ok();
    }
};

class Lab final : public AppMod {
    std::atomic<unsigned> completed{0};
    std::atomic<int> lastBytes{0};
    bool chinese = false;
    std::string feedback = "Ready";

    Result check(const AppContext& ctx, std::string& out, View chord = "Ctrl+L") {
        std::string title, card, layout, schema, encoded, file, saved, decoded, label, shortcut, action;
        if (auto r = ctx.input_shortcut(chord,"{}",shortcut); !r) return r;
        OverlayJson::Value binding;
        if (!OverlayJson::parse(shortcut,binding)) return err(ZMOD_ERR_INVALID_ARG);
        if (auto r = ctx.input_action(binding["action"].str(),"{}",action); !r) return r;
        if (auto r = ctx.read_file("virtual/title",title); !r) return r;
        if (auto r = ctx.parse_metadata("lab.title",title,card); !r) return r;
        if (auto r = ctx.runtime_layout("lab","2",layout); !r) return r;
        if (auto r = ctx.describe_type("lab.Card",schema); !r) return r;
        if (auto r = ctx.serialize("lab.card",card,encoded); !r) return r;
        if (auto r = ctx.write_file("cards/example.bin",encoded); !r) return r;
        if (auto r = ctx.read_file("cards/example.bin",file); !r) return r;
        if (auto r = ctx.storage_put("last-card",file); !r) return r;
        if (auto r = ctx.storage_get("last-card",saved); !r) return r;
        if (auto r = ctx.deserialize("lab.card",saved,decoded); !r) return r;
        if (decoded != card) return err(ZMOD_ERR_FAILED,"ROUND_TRIP_FAILED");
        if (auto r = ctx.translate("zh-CN","lab.title",label); !r) return r;
        uint64_t job = 0;
        if (auto r = ctx.schedule_task("lab.measure",card,0,job); !r) return r;
        out = "{\"card\":" + decoded + ",\"layout\":" + layout + ",\"schema\":" + schema +
              ",\"label\":" + quote(label) + ",\"input\":" + action + ",\"job\":" + std::to_string(job) + "}";
        return ok();
    }

public:
    Result on_init(AppContext& ctx) override {
        if (!ctx.has_provider_api() || !ctx.has_task_queue())
            return err(ZMOD_ERR_UNSUPPORTED, "Provider Lab requires the v3 provider API and task queue");
        if (auto r = ctx.register_metadata_provider(std::make_unique<Metadata>()); !r) return r;
        if (auto r = ctx.register_runtime_layout_provider(std::make_unique<Layout>()); !r) return r;
        if (auto r = ctx.register_type_provider(std::make_unique<Types>()); !r) return r;
        if (auto r = ctx.register_serialization_provider(std::make_unique<Codec>()); !r) return r;
        if (auto r = ctx.register_filesystem_provider(std::make_unique<Files>(),ZMOD_PROVIDER_WRAP); !r) return r;
        if (auto r = ctx.register_storage_provider(std::make_unique<Storage>(),ZMOD_PROVIDER_WRAP); !r) return r;
        if (auto r = ctx.register_renderer_provider(std::make_unique<Banner>()); !r) return r;
        if (auto r = ctx.register_language_provider(std::make_unique<Language>()); !r) return r;
        if (auto r = ctx.register_task_provider(std::make_unique<Tasks>()); !r) return r;
        if (auto r = ctx.register_input_provider(std::make_unique<Input>()); !r) return r;
        if (auto r = ctx.on_notification("task.completed",[this](View payload) {
            OverlayJson::Value event;
            if (!OverlayJson::parse(std::string(payload),event)) return err(ZMOD_ERR_INVALID_ARG);
            if (event["name"].str() == "lab.measure" && event["status"].num(-1) == 0) {
                lastBytes = int(event["result"]["bytes"].num());
                ++completed;
            }
            return ok();
        }); !r) return r;
        if (auto r = ctx.export_api("lab",1,"check",[this,ctx](View,std::string& out) {
            return check(ctx,out);
        },true); !r) return r;
        if (auto r = ctx.export_api("lab",1,"status",[this](View,std::string& out) {
            out = "{\"completed\":" + std::to_string(completed.load()) +
                  ",\"bytes\":" + std::to_string(lastBytes.load()) + "}";
            return ok();
        },true); !r) return r;
        return ctx.on_imgui("lab.panel","Provider Lab",[this,ctx](ImGuiFrame& ui) {
            std::string label, reply;
            if (ctx.translate(chinese ? "zh-CN" : "en","lab.title",label))
                ctx.render_component("lab.banner","{\"text\":" + quote(label) + "}");
            ui.checkbox("zh-CN",chinese);
            ui.text("Double-tap here or press Ctrl+L");
            const bool tapped = ui.shortcut_pressed("DoubleTap");
            if (ui.button("Run checks") || tapped || ui.shortcut_pressed("Ctrl+L")) {
                auto r = check(ctx,reply,tapped ? "DoubleTap" : "Ctrl+L");
                feedback = r ? "Round trip OK" : "Error " + std::to_string(r.code) + " " + r.message;
            }
            ui.text(feedback);
            ui.text("Tasks completed: " + std::to_string(completed.load()));
            ui.text("Last payload: " + std::to_string(lastBytes.load()) + " bytes");
        });
    }
};
}
ZMOD_REGISTER_APP_MOD(Lab)
