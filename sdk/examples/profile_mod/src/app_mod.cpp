#include <zmod/storage.hpp>
#include <charconv>
#include <mutex>

// This example deliberately publishes its entire public profile. Keep secrets out of config.json.
class Profile final : public zmod::AppMod {
    std::mutex mutex_;
    std::string profile_;
    uint64_t visits_ = 0;
public:
    zmod::Result on_init(zmod::AppContext& ctx) override {
        profile_ = ctx.config_json().empty() ? "{}" : std::string(ctx.config_json());
        auto result = ctx.on_config_changed([this, ctx](std::string_view json) {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                profile_.assign(json);
            }
            ctx.publish("profile.updated", "{}");
            return zmod::ok();
        });
        if (!result) return result;
        return ctx.register_service("profile", 1, "Read the public profile and visit count",
            [this](std::string_view, std::string& out) {
                std::lock_guard<std::mutex> lock(mutex_);
                out = "{\"visits\":" + std::to_string(visits_) + ",\"profile\":" + profile_ + "}";
                return zmod::ok();
            });
    }

    void on_ready(zmod::AppContext& ctx) override {
        std::string saved;
        uint64_t count = 0;
        if (zmod::load_state(ctx, saved)) {
            std::from_chars(saved.data(), saved.data() + saved.size(), count);
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            visits_ = ++count;
        }
        if (!zmod::save_state(ctx, std::to_string(count))) ctx.log_warn("Visit counter unavailable");
        ctx.log_info("Profile ready");
        ctx.publish("profile.ready", "{}");
    }
};

ZMOD_REGISTER_APP_MOD(Profile)
