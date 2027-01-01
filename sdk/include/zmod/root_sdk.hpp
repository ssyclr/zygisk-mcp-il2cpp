#pragma once

// ZMod Header-Only Modern C++20 Root-Side SDK.
//
// Runs inside the Zygisk Root Companion / ModBroker process for mods that need
// privileged kernel driver access (/dev/* ioctl, /proc/<pid>/*, etc.).

#include "sdk.hpp"

namespace zmod {

class RootTargetContext {
public:
    RootTargetContext(const ZModRootHostApi* host, const ZModRootModContext* ctx) noexcept
        : host_(host), ctx_(ctx) {}

    std::string_view mod_id() const noexcept { return detail::to_sv(ctx_->mod_id); }
    std::string_view mod_version() const noexcept { return detail::to_sv(ctx_->mod_version); }
    std::string_view host_version() const noexcept { return detail::to_sv(ctx_->host_version); }
    std::string_view process_name() const noexcept { return detail::to_sv(ctx_->process_name); }
    std::string_view config_json() const noexcept { return detail::to_sv(ctx_->config_json); }
    int32_t target_pid() const noexcept { return ctx_->target_pid; }
    int32_t target_uid() const noexcept { return ctx_->target_uid; }

    void log(ZModLogLevel level, const std::string& msg) const noexcept {
        if (host_ && host_->log) host_->log(host_->host_cookie, level, msg.c_str());
    }
    void log_info(const std::string& msg) const noexcept { log(ZMOD_LOG_INFO, msg); }
    void log_warn(const std::string& msg) const noexcept { log(ZMOD_LOG_WARN, msg); }
    void log_error(const std::string& msg) const noexcept { log(ZMOD_LOG_ERROR, msg); }

private:
    const ZModRootHostApi*    host_ = nullptr;
    const ZModRootModContext* ctx_ = nullptr;
};

class RootCallContext {
public:
    explicit RootCallContext(const ZModRootCallArgs* args) noexcept : args_(args) {}

    uint32_t opcode() const noexcept { return args_->opcode; }
    const void* req_data() const noexcept { return args_->req_data; }
    size_t req_len() const noexcept { return args_->req_len; }
    void* shm_ptr() const noexcept { return args_->shm_ptr; }
    size_t shm_size() const noexcept { return args_->shm_size; }
    size_t shm_in_len() const noexcept { return args_->shm_in_len; }

    template <typename Req>
    bool read_request(Req& out) const noexcept {
        static_assert(std::is_trivially_copyable_v<Req>, "Req must be trivially copyable");
        if (!args_->req_data || args_->req_len != sizeof(Req)) return false;
        std::memcpy(&out, args_->req_data, sizeof(Req));
        return true;
    }

    Result reply_raw(const void* data, size_t len, size_t shm_out_len = 0) const {
        if (shm_out_len > args_->shm_size) return err(ZMOD_ERR_BUFFER_SMALL, "SHM_OUT_OVERFLOW");
        if (len > args_->resp_cap) return err(ZMOD_ERR_BUFFER_SMALL, "RESP_BUF_OVERFLOW");
        if (len && data && args_->resp_buf) std::memcpy(args_->resp_buf, data, len);
        if (args_->out_resp_len) *args_->out_resp_len = len;
        if (args_->out_shm_len) *args_->out_shm_len = shm_out_len;
        return ok();
    }

    template <typename Resp>
    Result reply(const Resp& resp, size_t shm_out_len = 0) const {
        static_assert(std::is_trivially_copyable_v<Resp>, "Resp must be trivially copyable");
        return reply_raw(&resp, sizeof(Resp), shm_out_len);
    }

private:
    const ZModRootCallArgs* args_ = nullptr;
};

class RootMod {
public:
    virtual ~RootMod() = default;
    virtual Result on_attach_target(RootTargetContext& ctx) = 0;
    virtual Result on_channel_call(RootCallContext& call) = 0;
    virtual void on_detach_target() {}

    // Phase 4: Optional Root Companion pre-specialize decision hook (requires capability "bootstrap.root").
    // Runs BEFORE target injection starts; modify `decision` to customize target selection,
    // delay_seconds, command_port, overlay_enabled, or defer_module_hiding.
    virtual Result on_companion_decide(RootTargetContext&, ZModCompanionDecision&) {
        return pass_through();
    }
};

namespace detail {

template <typename ModType>
ZModStatus root_entry_impl(const ZModRootHostApi* host,
                           const ZModRootModContext* ctx,
                           ZModRootModInstance* out_instance,
                           char* err_buf, size_t err_cap) noexcept {
    if (!host || !ctx || !out_instance || host->abi_version != ZMOD_ABI_VERSION) {
        write_err(err_buf, err_cap, "ZMOD_ABI_MISMATCH");
        return ZMOD_ERR_ABI_MISMATCH;
    }
    ModType* mod = nullptr;
#if defined(__cpp_exceptions)
    try { mod = new ModType(); } catch (...) {
        write_err(err_buf, err_cap, "ROOT_MOD_ALLOC_FAILED");
        return ZMOD_ERR_FAILED;
    }
#else
    mod = new ModType();
#endif
    out_instance->struct_size = sizeof(ZModRootModInstance);
    out_instance->abi_version = ZMOD_ABI_VERSION;
    out_instance->user_data = mod;
    out_instance->on_attach_target = [](void* ud, const ZModRootHostApi* h,
                                        const ZModRootModContext* c,
                                        char* eb, size_t ec) -> ZModStatus {
        return guard_boundary(eb, ec, [&] {
            RootTargetContext rctx(h, c);
            return static_cast<ModType*>(ud)->on_attach_target(rctx);
        });
    };
    out_instance->on_channel_call = [](void* ud, const ZModRootCallArgs* args,
                                       char* eb, size_t ec) -> ZModStatus {
        return guard_boundary(eb, ec, [&] {
            RootCallContext call(args);
            return static_cast<ModType*>(ud)->on_channel_call(call);
        });
    };
    out_instance->on_detach_target = [](void* ud) {
        auto* m = static_cast<ModType*>(ud);
#if defined(__cpp_exceptions)
        try { m->on_detach_target(); } catch (...) {}
#else
        m->on_detach_target();
#endif
        delete m;
    };
    out_instance->on_companion_decide = [](void* ud, const ZModRootHostApi* h,
                                           ZModStrView process_name, int32_t pid, int32_t uid,
                                           ZModCompanionDecision* decision,
                                           char* eb, size_t ec) -> ZModStatus {
        return guard_boundary(eb, ec, [&] {
            ZModRootModContext tmpCtx{};
            tmpCtx.struct_size = sizeof(tmpCtx);
            tmpCtx.abi_version = ZMOD_ABI_VERSION;
            tmpCtx.process_name = process_name;
            tmpCtx.target_pid = pid;
            tmpCtx.target_uid = uid;
            RootTargetContext rctx(h, &tmpCtx);
            return static_cast<ModType*>(ud)->on_companion_decide(rctx, *decision);
        });
    };
    return ZMOD_OK;
}

} // namespace detail

} // namespace zmod

#define ZMOD_REGISTER_ROOT_MOD(ModClass)                                                    \
    extern "C" ZMOD_EXPORT ZModStatus zmod_root_entry(                                      \
        const ZModRootHostApi* host, const ZModRootModContext* ctx,                         \
        ZModRootModInstance* out_instance, char* err_buf, size_t err_cap) {                 \
        return ::zmod::detail::root_entry_impl<ModClass>(host, ctx, out_instance,           \
                                                         err_buf, err_cap);                 \
    }
