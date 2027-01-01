#pragma once

// ZMod Header-Only Modern C++20 App-Side SDK.
//
// Wraps the stable C ABI in <zmod/abi.h> into ergonomic C++20 interfaces while
// guaranteeing that no C++ exceptions, STL types, or RTTI ever cross the DSO
// boundary. Mods compiled with any NDK / STL / exception mode work seamlessly
// with the obfuscated, -fno-exceptions host binary.

#include "abi.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace zmod {

struct Result {
    ZModStatus  code = ZMOD_OK;
    std::string message;

    bool ok() const noexcept { return code == ZMOD_OK; }
    bool is_pass_through() const noexcept { return code == ZMOD_PASS_THROUGH; }
    explicit operator bool() const noexcept { return ok(); }
};

inline Result ok() { return {ZMOD_OK, {}}; }
inline Result pass_through() { return {ZMOD_PASS_THROUGH, {}}; }
inline Result err(ZModStatus code, std::string msg = {}) { return {code, std::move(msg)}; }

namespace detail {

inline void write_err(char* buf, size_t cap, std::string_view msg) noexcept {
    if (!buf || cap == 0) return;
    const size_t n = std::min(msg.size(), cap - 1);
    if (n > 0) std::memcpy(buf, msg.data(), n);
    buf[n] = '\0';
}

inline std::string_view to_sv(ZModStrView s) noexcept {
    return (s.data && s.len) ? std::string_view(s.data, s.len) : std::string_view{};
}

inline ZModStrView from_sv(std::string_view s) noexcept {
    return ZModStrView{s.data(), s.size()};
}

template <typename Fn>
ZModStatus guard_boundary(char* err_buf, size_t err_cap, Fn&& fn) noexcept {
#if defined(__cpp_exceptions)
    try {
        Result r = fn();
        if (!r.ok() && !r.is_pass_through() && !r.message.empty()) {
            write_err(err_buf, err_cap, r.message);
        }
        return r.code;
    } catch (const std::exception& e) {
        write_err(err_buf, err_cap, e.what() ? e.what() : "STD_EXCEPTION");
        return ZMOD_ERR_FAILED;
    } catch (...) {
        write_err(err_buf, err_cap, "UNKNOWN_CPP_EXCEPTION");
        return ZMOD_ERR_FAILED;
    }
#else
    Result r = fn();
    if (!r.ok() && !r.is_pass_through() && !r.message.empty()) {
        write_err(err_buf, err_cap, r.message);
    }
    return r.code;
#endif
}

} // namespace detail

struct MemoryRegion {
    uintptr_t   start = 0;
    uintptr_t   end = 0;
    uint64_t    offset = 0;
    uint64_t    inode = 0;
    uint32_t    perms = 0;
    std::string device;
    std::string path;
};

// ============================================================================
// MemoryProvider: Replace or wrap KittyMemory across the entire tool
// ============================================================================
class MemoryNext {
public:
    explicit MemoryNext(const ZModMemoryVTable* vt) noexcept : vt_(vt) {}
    bool available() const noexcept { return vt_ != nullptr; }

    Result read(uintptr_t addr, void* out, size_t size) const {
        if (!vt_ || !vt_->read) return err(ZMOD_ERR_UNSUPPORTED, "NO_NEXT_MEMORY_READ");
        char e[256]{};
        const auto st = vt_->read(vt_->user_data, addr, out, size, nullptr, e, sizeof(e));
        return {st, e};
    }

    Result read_parallel(uintptr_t addr, void* out, size_t size) const {
        if (!vt_ || !vt_->read_parallel) return read(addr, out, size);
        char e[256]{};
        const auto st = vt_->read_parallel(vt_->user_data, addr, out, size, nullptr, e, sizeof(e));
        return {st, e};
    }

    Result write(uintptr_t addr, const void* in, size_t size) const {
        if (!vt_ || !vt_->write) return err(ZMOD_ERR_UNSUPPORTED, "NO_NEXT_MEMORY_WRITE");
        char e[256]{};
        const auto st = vt_->write(vt_->user_data, addr, in, size, nullptr, e, sizeof(e));
        return {st, e};
    }

    Result patch(uintptr_t addr, const void* in, size_t size) const {
        if (!vt_ || !vt_->patch) return err(ZMOD_ERR_UNSUPPORTED, "NO_NEXT_MEMORY_PATCH");
        char e[256]{};
        const auto st = vt_->patch(vt_->user_data, addr, in, size, nullptr, e, sizeof(e));
        return {st, e};
    }

    Result protect(uintptr_t addr, size_t size, uint32_t new_perms, uint32_t* old_perms = nullptr) const {
        if (!vt_ || !vt_->protect) return err(ZMOD_ERR_UNSUPPORTED, "NO_NEXT_MEMORY_PROTECT");
        char e[256]{};
        const auto st = vt_->protect(vt_->user_data, addr, size, new_perms, old_perms, nullptr, e, sizeof(e));
        return {st, e};
    }

    Result read_maps(const std::function<bool(const MemoryRegion&)>& emit) const {
        if (!vt_ || !vt_->read_maps) return err(ZMOD_ERR_UNSUPPORTED, "NO_NEXT_MEMORY_MAPS");
        struct Ctx { const std::function<bool(const MemoryRegion&)>* fn; };
        Ctx ctx{&emit};
        auto trampoline = [](const ZModMemoryRegion* r, void* ud) -> bool {
            auto* c = static_cast<Ctx*>(ud);
            MemoryRegion out;
            out.start = r->start;
            out.end = r->end;
            out.offset = r->offset;
            out.inode = r->inode;
            out.perms = r->perms;
            out.device = std::string(detail::to_sv(r->device));
            out.path = std::string(detail::to_sv(r->path));
            return (*c->fn)(out);
        };
        char e[256]{};
        const auto st = vt_->read_maps(vt_->user_data, trampoline, &ctx, nullptr, e, sizeof(e));
        return {st, e};
    }

    size_t find_pattern(const uint8_t* data, size_t size,
                        const uint8_t* bytes, const uint8_t* masks, size_t pat_len,
                        size_t start, size_t alignment) const {
        if (!vt_ || !vt_->find_pattern) return size;
        size_t offset = size;
        const auto st = vt_->find_pattern(vt_->user_data, data, size, bytes, masks, pat_len,
                                          start, alignment, &offset, nullptr);
        return st == ZMOD_OK ? offset : size;
    }

    std::string status_json() const {
        if (!vt_ || !vt_->status_json) return {};
        char buf[1024]{};
        size_t len = 0;
        if (vt_->status_json(vt_->user_data, buf, sizeof(buf), &len, nullptr) == ZMOD_OK) {
            return std::string(buf, std::min(len, sizeof(buf) - 1));
        }
        return {};
    }

private:
    const ZModMemoryVTable* vt_ = nullptr;
};

class MemoryProvider {
public:
    using Next = MemoryNext;
    using MapEmitter = std::function<bool(const MemoryRegion&)>;

    virtual ~MemoryProvider() = default;

    // Return zmod::pass_through() from any method to delegate cleanly to `next`.
    virtual Result read(uintptr_t, void*, size_t, const Next&) { return pass_through(); }
    virtual Result read_parallel(uintptr_t addr, void* out, size_t size, const Next& next) {
        return read(addr, out, size, next);
    }
    virtual Result write(uintptr_t, const void*, size_t, const Next&) { return pass_through(); }
    virtual Result patch(uintptr_t, const void*, size_t, const Next&) { return pass_through(); }
    virtual Result protect(uintptr_t, size_t, uint32_t, uint32_t*, const Next&) { return pass_through(); }
    virtual Result read_maps(const MapEmitter&, const Next&) { return pass_through(); }
    virtual bool find_pattern(const uint8_t*, size_t, const uint8_t*, const uint8_t*, size_t,
                              size_t, size_t, size_t&, const Next&) {
        return false; // false -> pass through to next
    }
    virtual std::string status_json(const Next&) { return {}; }
};

// ============================================================================
// MemorySearchProvider: Replace or wrap high-level memory search & refine
// ============================================================================
struct SearchQuery {
    bool        fuzzy = false;
    bool        is_group = false;
    bool        ordered_group = false;
    uint32_t    group_span = 0;
    std::string expression;
    std::string value_type;
    std::string regions_csv;
    uintptr_t   range_start = 1;
    uintptr_t   range_end = UINTPTR_MAX;
    size_t      alignment = 0;
    size_t      max_results = 10000;
    size_t      max_bytes = 64 * 1024 * 1024;
    uint64_t    timeout_ms = 8000;
};

struct SearchStats {
    uint64_t    scanned_bytes = 0;
    uint64_t    read_failures = 0;
    bool        truncated = false;
    std::string stop_reason;
    std::string read_error;
};

struct SearchHit {
    uintptr_t            address = 0;
    std::vector<uint8_t> bytes;
    std::string          value_type;
};

struct RefineQuery {
    std::string           mode;
    std::string           value;
    std::string           session_value_type;
    std::vector<SearchHit> hits;
};

class SearchNext {
public:
    explicit SearchNext(const ZModSearchVTable* vt) noexcept : vt_(vt) {}
    bool available() const noexcept { return vt_ != nullptr; }

    Result scan(const SearchQuery& q,
                const std::function<bool(const SearchHit&)>& emit,
                SearchStats& stats) const {
        if (!vt_ || !vt_->scan) return err(ZMOD_ERR_UNSUPPORTED, "NO_NEXT_SEARCH_SCAN");
        ZModSearchRequest req{};
        req.struct_size = sizeof(req);
        req.abi_version = ZMOD_ABI_VERSION;
        req.fuzzy = q.fuzzy;
        req.is_group = q.is_group;
        req.ordered_group = q.ordered_group;
        req.group_span = q.group_span;
        req.expression = detail::from_sv(q.expression);
        req.value_type = detail::from_sv(q.value_type);
        req.regions_csv = detail::from_sv(q.regions_csv);
        req.range_start = q.range_start;
        req.range_end = q.range_end;
        req.alignment = q.alignment;
        req.max_results = q.max_results;
        req.max_bytes = q.max_bytes;
        req.timeout_ms = q.timeout_ms;

        struct Ctx { const std::function<bool(const SearchHit&)>* fn; };
        Ctx ctx{&emit};
        auto hit_trampoline = [](const ZModSearchHit* h, void* ud) -> bool {
            auto* c = static_cast<Ctx*>(ud);
            SearchHit hit;
            hit.address = h->address;
            if (h->bytes && h->byte_len) hit.bytes.assign(h->bytes, h->bytes + h->byte_len);
            hit.value_type = std::string(detail::to_sv(h->value_type));
            return (*c->fn)(hit);
        };
        ZModSearchStats raw_stats{};
        raw_stats.struct_size = sizeof(raw_stats);
        char e[256]{};
        const auto st = vt_->scan(vt_->user_data, &req, hit_trampoline, &ctx, &raw_stats,
                                  nullptr, e, sizeof(e));
        stats.scanned_bytes = raw_stats.scanned_bytes;
        stats.read_failures = raw_stats.read_failures;
        stats.truncated = raw_stats.truncated;
        stats.stop_reason = raw_stats.stop_reason;
        stats.read_error = raw_stats.read_error;
        return {st, e};
    }

private:
    const ZModSearchVTable* vt_ = nullptr;
};

class MemorySearchProvider {
public:
    using Next = SearchNext;
    using HitSink = std::function<bool(uintptr_t addr, const uint8_t* bytes, size_t len, std::string_view type)>;

    virtual ~MemorySearchProvider() = default;

    virtual Result scan(const SearchQuery&, const HitSink&, SearchStats&, const Next&) {
        return pass_through();
    }

    virtual Result refine(const RefineQuery&, const HitSink&, const Next&) {
        return pass_through();
    }
};

// ============================================================================
// HookProvider: Replace or wrap native inline hooking (Dobby)
// ============================================================================
class HookNext {
public:
    explicit HookNext(const ZModHookVTable* vt) noexcept : vt_(vt) {}
    bool available() const noexcept { return vt_ != nullptr; }

    Result hook(void* target, void* replacement, void** out_original) const {
        if (!vt_ || !vt_->hook) return err(ZMOD_ERR_UNSUPPORTED, "NO_NEXT_HOOK");
        char e[256]{};
        const auto st = vt_->hook(vt_->user_data, target, replacement, out_original, nullptr, e, sizeof(e));
        return {st, e};
    }

    Result unhook(void* target) const {
        if (!vt_ || !vt_->unhook) return err(ZMOD_ERR_UNSUPPORTED, "NO_NEXT_UNHOOK");
        char e[256]{};
        const auto st = vt_->unhook(vt_->user_data, target, nullptr, e, sizeof(e));
        return {st, e};
    }

private:
    const ZModHookVTable* vt_ = nullptr;
};

class HookProvider {
public:
    using Next = HookNext;
    virtual ~HookProvider() = default;
    virtual Result hook(void*, void*, void**, const Next&) { return pass_through(); }
    virtual Result unhook(void*, const Next&) { return pass_through(); }
};

// ============================================================================
// BreakpointProvider: Replace or wrap ARM64 hardware breakpoints (perf_event)
// ============================================================================
namespace detail {
inline Result copy_str_out(const std::string& src, char* out_buf, size_t out_cap, size_t* out_len) {
    if (out_len) *out_len = src.size();
    if (!out_buf || out_cap == 0) return err(ZMOD_ERR_BUFFER_SMALL, "OUT_BUFFER_NULL");
    if (src.size() >= out_cap) return err(ZMOD_ERR_BUFFER_SMALL, "OUT_BUFFER_TOO_SMALL");
    if (!src.empty()) std::memcpy(out_buf, src.data(), src.size());
    out_buf[src.size()] = '\0';
    return ok();
}
} // namespace detail

class BreakpointNext {
public:
    explicit BreakpointNext(const ZModBreakpointVTable* vt) noexcept : vt_(vt) {}
    bool available() const noexcept { return vt_ != nullptr; }

    Result set(uintptr_t addr, std::string_view type, size_t len, std::string_view owner, std::string& out) const {
        if (!vt_ || !vt_->set) return err(ZMOD_ERR_UNSUPPORTED, "NO_NEXT_BP_SET");
        std::string buf(65536, '\0'); size_t olen = 0; char eb[256]{};
        auto st = vt_->set(vt_->user_data, addr, detail::from_sv(type), len, detail::from_sv(owner),
                           buf.data(), buf.size(), &olen, nullptr, eb, sizeof(eb));
        if (st == ZMOD_OK) out.assign(buf.data(), std::min(olen, buf.size()));
        return {st, eb};
    }
    Result clear(uintptr_t addr, std::string_view owner, std::string& out) const {
        if (!vt_ || !vt_->clear) return err(ZMOD_ERR_UNSUPPORTED, "NO_NEXT_BP_CLEAR");
        std::string buf(16384, '\0'); size_t olen = 0; char eb[256]{};
        auto st = vt_->clear(vt_->user_data, addr, detail::from_sv(owner),
                             buf.data(), buf.size(), &olen, nullptr, eb, sizeof(eb));
        if (st == ZMOD_OK) out.assign(buf.data(), std::min(olen, buf.size()));
        return {st, eb};
    }
    Result clear_all(std::string& out) const {
        if (!vt_ || !vt_->clear_all) return err(ZMOD_ERR_UNSUPPORTED, "NO_NEXT_BP_CLEAR_ALL");
        std::string buf(16384, '\0'); size_t olen = 0; char eb[256]{};
        auto st = vt_->clear_all(vt_->user_data, buf.data(), buf.size(), &olen, nullptr, eb, sizeof(eb));
        if (st == ZMOD_OK) out.assign(buf.data(), std::min(olen, buf.size()));
        return {st, eb};
    }
    Result list(std::string& out) const {
        if (!vt_ || !vt_->list) return err(ZMOD_ERR_UNSUPPORTED, "NO_NEXT_BP_LIST");
        std::string buf(65536, '\0'); size_t olen = 0; char eb[256]{};
        auto st = vt_->list(vt_->user_data, buf.data(), buf.size(), &olen, nullptr, eb, sizeof(eb));
        if (st == ZMOD_OK) out.assign(buf.data(), std::min(olen, buf.size()));
        return {st, eb};
    }
    Result control(uintptr_t addr, std::string_view action, std::string& out) const {
        if (!vt_ || !vt_->control) return err(ZMOD_ERR_UNSUPPORTED, "NO_NEXT_BP_CONTROL");
        std::string buf(16384, '\0'); size_t olen = 0; char eb[256]{};
        auto st = vt_->control(vt_->user_data, addr, detail::from_sv(action),
                               buf.data(), buf.size(), &olen, nullptr, eb, sizeof(eb));
        if (st == ZMOD_OK) out.assign(buf.data(), std::min(olen, buf.size()));
        return {st, eb};
    }
    Result hits(uintptr_t addr_filter, size_t offset, size_t limit, bool newest_first,
                std::string_view owner, uint64_t after_id, std::string& out) const {
        if (!vt_ || !vt_->hits) return err(ZMOD_ERR_UNSUPPORTED, "NO_NEXT_BP_HITS");
        std::string buf(262144, '\0'); size_t olen = 0; char eb[256]{};
        auto st = vt_->hits(vt_->user_data, addr_filter, offset, limit, newest_first,
                            detail::from_sv(owner), after_id, buf.data(), buf.size(), &olen,
                            nullptr, eb, sizeof(eb));
        if (st == ZMOD_OK) out.assign(buf.data(), std::min(olen, buf.size()));
        return {st, eb};
    }
    Result backtrace(uint64_t hit_id, size_t max_frames, std::string& out) const {
        if (!vt_ || !vt_->backtrace) return err(ZMOD_ERR_UNSUPPORTED, "NO_NEXT_BP_BT");
        std::string buf(65536, '\0'); size_t olen = 0; char eb[256]{};
        auto st = vt_->backtrace(vt_->user_data, hit_id, max_frames,
                                 buf.data(), buf.size(), &olen, nullptr, eb, sizeof(eb));
        if (st == ZMOD_OK) out.assign(buf.data(), std::min(olen, buf.size()));
        return {st, eb};
    }
    std::string status_json() const {
        if (!vt_ || !vt_->status_json) return {};
        std::string buf(4096, '\0'); size_t olen = 0;
        if (vt_->status_json(vt_->user_data, buf.data(), buf.size(), &olen, nullptr) == ZMOD_OK) {
            return std::string(buf.data(), std::min(olen, buf.size()));
        }
        return {};
    }
private:
    const ZModBreakpointVTable* vt_ = nullptr;
};

class BreakpointProvider {
public:
    using Next = BreakpointNext;
    virtual ~BreakpointProvider() = default;
    virtual Result set(uintptr_t, std::string_view, size_t, std::string_view, std::string&, const Next&) { return pass_through(); }
    virtual Result clear(uintptr_t, std::string_view, std::string&, const Next&) { return pass_through(); }
    virtual Result clear_all(std::string&, const Next&) { return pass_through(); }
    virtual Result list(std::string&, const Next&) { return pass_through(); }
    virtual Result control(uintptr_t, std::string_view, std::string&, const Next&) { return pass_through(); }
    virtual Result hits(uintptr_t, size_t, size_t, bool, std::string_view, uint64_t, std::string&, const Next&) { return pass_through(); }
    virtual Result backtrace(uint64_t, size_t, std::string&, const Next&) { return pass_through(); }
    virtual std::string status_json(const Next&) { return {}; }
};

// ============================================================================
// FridaProvider: Replace or wrap Frida Gum & GumJS scripting
// ============================================================================
class FridaNext {
public:
    explicit FridaNext(const ZModFridaVTable* vt) noexcept : vt_(vt) {}
    bool available() const noexcept { return vt_ != nullptr; }

    Result handle_control(std::string_view req_json, std::string& out) const {
        if (!vt_ || !vt_->handle_control) return err(ZMOD_ERR_UNSUPPORTED, "NO_NEXT_FRIDA_CTRL");
        std::string buf(262144, '\0'); size_t olen = 0; char eb[256]{};
        auto st = vt_->handle_control(vt_->user_data, detail::from_sv(req_json),
                                      buf.data(), buf.size(), &olen, nullptr, eb, sizeof(eb));
        if (st == ZMOD_OK) out.assign(buf.data(), std::min(olen, buf.size()));
        return {st, eb};
    }
    Result handle_script(std::string_view cmd, std::string_view req_json, std::string& out) const {
        if (!vt_ || !vt_->handle_script) return err(ZMOD_ERR_UNSUPPORTED, "NO_NEXT_FRIDA_SCRIPT");
        std::string buf(262144, '\0'); size_t olen = 0; char eb[256]{};
        auto st = vt_->handle_script(vt_->user_data, detail::from_sv(cmd), detail::from_sv(req_json),
                                     buf.data(), buf.size(), &olen, nullptr, eb, sizeof(eb));
        if (st == ZMOD_OK) out.assign(buf.data(), std::min(olen, buf.size()));
        return {st, eb};
    }
    bool owns_address(uintptr_t addr) const {
        if (!vt_ || !vt_->owns_address) return false;
        bool owned = false;
        return vt_->owns_address(vt_->user_data, addr, &owned, nullptr) == ZMOD_OK && owned;
    }
    std::string status_json() const {
        if (!vt_ || !vt_->status_json) return {};
        std::string buf(4096, '\0'); size_t olen = 0;
        if (vt_->status_json(vt_->user_data, buf.data(), buf.size(), &olen, nullptr) == ZMOD_OK) {
            return std::string(buf.data(), std::min(olen, buf.size()));
        }
        return {};
    }
    std::string script_status_json() const {
        if (!vt_ || !vt_->script_status_json) return {};
        std::string buf(4096, '\0'); size_t olen = 0;
        if (vt_->script_status_json(vt_->user_data, buf.data(), buf.size(), &olen, nullptr) == ZMOD_OK) {
            return std::string(buf.data(), std::min(olen, buf.size()));
        }
        return {};
    }
    Result ensure_initialized() const {
        if (!vt_ || vt_->struct_size < offsetof(ZModFridaVTable, ensure_initialized) + sizeof(vt_->ensure_initialized) ||
            !vt_->ensure_initialized) {
            return ok();
        }
        char eb[256]{};
        auto st = vt_->ensure_initialized(vt_->user_data, nullptr, eb, sizeof(eb));
        return {st, eb};
    }
    void unload_all() const {
        if (!vt_ || vt_->struct_size < offsetof(ZModFridaVTable, unload_all) + sizeof(vt_->unload_all) ||
            !vt_->unload_all) {
            return;
        }
        vt_->unload_all(vt_->user_data, nullptr);
    }
private:
    const ZModFridaVTable* vt_ = nullptr;
};

class FridaProvider {
public:
    using Next = FridaNext;
    virtual ~FridaProvider() = default;
    virtual Result handle_control(std::string_view, std::string&, const Next&) { return pass_through(); }
    virtual Result handle_script(std::string_view, std::string_view, std::string&, const Next&) { return pass_through(); }
    virtual bool owns_address(uintptr_t, bool&, const Next&) { return false; }
    virtual std::string status_json(const Next&) { return {}; }
    virtual std::string script_status_json(const Next&) { return {}; }
    virtual Result ensure_initialized(const Next&) { return pass_through(); }
    virtual Result unload_all(const Next&) { return pass_through(); }
};

// ============================================================================
// Il2CppProvider: Override IL2CPP API resolution & IL2CPP_* commands
// ============================================================================
class Il2CppNext {
public:
    explicit Il2CppNext(const ZModIl2CppVTable* vt) noexcept : vt_(vt) {}
    bool available() const noexcept { return vt_ != nullptr; }

    Result resolve_api(std::string_view api_name, std::string_view lib_path, uintptr_t lib_base,
                       uintptr_t& out_addr) const {
        if (!vt_ || !vt_->resolve_api) return pass_through();
        auto st = vt_->resolve_api(vt_->user_data, detail::from_sv(api_name), detail::from_sv(lib_path),
                                   lib_base, &out_addr, nullptr);
        return {st, {}};
    }
    Result handle_command(std::string_view cmd, std::string_view raw_args, std::string& out) const {
        if (!vt_ || !vt_->handle_command) return err(ZMOD_ERR_UNSUPPORTED, "NO_NEXT_IL2CPP_CMD");
        std::string buf(262144, '\0'); size_t olen = 0; char eb[256]{};
        auto st = vt_->handle_command(vt_->user_data, detail::from_sv(cmd), detail::from_sv(raw_args),
                                      buf.data(), buf.size(), &olen, nullptr, eb, sizeof(eb));
        if (st == ZMOD_OK) out.assign(buf.data(), std::min(olen, buf.size()));
        return {st, eb};
    }
private:
    const ZModIl2CppVTable* vt_ = nullptr;
};

class Il2CppProvider {
public:
    using Next = Il2CppNext;
    virtual ~Il2CppProvider() = default;
    // Return ok() with non-zero out_addr to override an IL2CPP export; pass_through() for default.
    virtual Result resolve_api(std::string_view, std::string_view, uintptr_t, uintptr_t&, const Next&) {
        return pass_through();
    }
    virtual Result handle_command(std::string_view, std::string_view, std::string&, const Next&) {
        return pass_through();
    }
};

// ============================================================================
// UnrealProvider: Override/wrap UNREAL_CONTROL (discover/reflection/edit/invoke)
// ============================================================================
class UnrealNext {
public:
    explicit UnrealNext(const ZModUnrealVTable* vt) noexcept : vt_(vt) {}
    bool available() const noexcept { return vt_ != nullptr; }

    Result handle_control(std::string_view req_json, std::string& out) const {
        if (!vt_ || !vt_->handle_control) return err(ZMOD_ERR_UNSUPPORTED, "NO_NEXT_UNREAL_CTRL");
        std::string buf(262144, '\0'); size_t olen = 0; char eb[256]{};
        auto st = vt_->handle_control(vt_->user_data, detail::from_sv(req_json),
                                      buf.data(), buf.size(), &olen, nullptr, eb, sizeof(eb));
        if (st == ZMOD_OK) out.assign(buf.data(), std::min(olen, buf.size()));
        return {st, eb};
    }
private:
    const ZModUnrealVTable* vt_ = nullptr;
};

class UnrealProvider {
public:
    using Next = UnrealNext;
    virtual ~UnrealProvider() = default;
    virtual Result handle_control(std::string_view, std::string&, const Next&) { return pass_through(); }
};

// ============================================================================
// CommandInterceptor: Universal RuntimeBridge command hook (all subsystems!)
// ============================================================================
class CommandNext {
public:
    explicit CommandNext(const ZModCommandVTable* vt) noexcept : vt_(vt) {}
    bool available() const noexcept { return vt_ != nullptr; }

    Result handle(std::string_view cmd, std::string_view raw_args, std::string& out) const {
        if (!vt_ || !vt_->handle) return err(ZMOD_ERR_UNSUPPORTED, "NO_NEXT_COMMAND");
        std::string buf(262144, '\0'); size_t olen = 0; char eb[256]{};
        auto st = vt_->handle(vt_->user_data, detail::from_sv(cmd), detail::from_sv(raw_args),
                              buf.data(), buf.size(), &olen, nullptr, eb, sizeof(eb));
        if (st == ZMOD_OK) out.assign(buf.data(), std::min(olen, buf.size()));
        return {st, eb};
    }
private:
    const ZModCommandVTable* vt_ = nullptr;
};

class CommandInterceptor {
public:
    using Next = CommandNext;
    virtual ~CommandInterceptor() = default;
    virtual Result handle(std::string_view, std::string_view, std::string&, const Next&) {
        return pass_through();
    }
};

// ============================================================================
// InjectionProvider: Override/wrap startup boot plan, hiding, and loader
// ============================================================================
class InjectionNext {
public:
    explicit InjectionNext(const ZModInjectionVTable* vt) noexcept : vt_(vt) {}
    bool available() const noexcept { return vt_ != nullptr; }

    Result before_boot_plan(ZModBootPlan& plan) const {
        if (!vt_ || !vt_->before_boot_plan) return ok();
        char eb[256]{};
        auto st = vt_->before_boot_plan(vt_->user_data, &plan, nullptr, eb, sizeof(eb));
        return {st, eb};
    }
    Result apply_module_hiding(uintptr_t self_base, std::string_view self_path, bool& out_handled) const {
        if (!vt_ || !vt_->apply_module_hiding) return pass_through();
        char eb[256]{};
        auto st = vt_->apply_module_hiding(vt_->user_data, self_base, detail::from_sv(self_path),
                                           &out_handled, nullptr, eb, sizeof(eb));
        return {st, eb};
    }
    Result load_library(std::string_view path, int32_t flags, void*& out_handle) const {
        if (!vt_ || !vt_->load_library) return pass_through();
        char eb[256]{};
        auto st = vt_->load_library(vt_->user_data, detail::from_sv(path), flags, &out_handle, nullptr, eb, sizeof(eb));
        return {st, eb};
    }
    Result after_boot(const ZModBootPlan& plan) const {
        if (!vt_ || !vt_->after_boot) return ok();
        char eb[256]{};
        auto st = vt_->after_boot(vt_->user_data, &plan, nullptr, eb, sizeof(eb));
        return {st, eb};
    }
private:
    const ZModInjectionVTable* vt_ = nullptr;
};

class InjectionProvider {
public:
    using Next = InjectionNext;
    virtual ~InjectionProvider() = default;
    virtual Result before_boot_plan(ZModBootPlan&, const Next&) { return pass_through(); }
    virtual Result apply_module_hiding(uintptr_t, std::string_view, bool&, const Next&) { return pass_through(); }
    virtual Result load_library(std::string_view, int32_t, void*&, const Next&) { return pass_through(); }
    virtual Result after_boot(const ZModBootPlan&, const Next&) { return pass_through(); }
};

// ============================================================================
// RootChannel: Zero-copy shared memory + RPC to this mod's root.so
// ============================================================================
class RootChannel {
public:
    RootChannel(ZModRootChannel* ch, const ZModRootChannelVTable* vt) noexcept
        : ch_(ch), vt_(vt) {}
    ~RootChannel() { close(); }

    RootChannel(const RootChannel&) = delete;
    RootChannel& operator=(const RootChannel&) = delete;
    RootChannel(RootChannel&& o) noexcept : ch_(o.ch_), vt_(o.vt_) { o.ch_ = nullptr; o.vt_ = nullptr; }
    RootChannel& operator=(RootChannel&& o) noexcept {
        if (this != &o) { close(); ch_ = o.ch_; vt_ = o.vt_; o.ch_ = nullptr; o.vt_ = nullptr; }
        return *this;
    }

    bool valid() const noexcept { return ch_ != nullptr && vt_ != nullptr; }
    void* shm_ptr() const noexcept { return valid() && vt_->shm_ptr ? vt_->shm_ptr(ch_) : nullptr; }
    size_t shm_size() const noexcept { return valid() && vt_->shm_size ? vt_->shm_size(ch_) : 0; }

    Result call_raw(uint32_t opcode,
                    const void* req_data, size_t req_len, size_t shm_in_len,
                    void* resp_buf, size_t resp_cap, size_t* out_resp_len = nullptr,
                    size_t* out_shm_len = nullptr) const {
        if (!valid() || !vt_->call) return err(ZMOD_ERR_DISCONNECTED, "ROOT_CHANNEL_CLOSED");
        char e[256]{};
        size_t rlen = 0, slen = 0;
        const auto st = vt_->call(ch_, opcode, req_data, req_len, shm_in_len,
                                  resp_buf, resp_cap, &rlen, &slen, e, sizeof(e));
        if (out_resp_len) *out_resp_len = rlen;
        if (out_shm_len) *out_shm_len = slen;
        return {st, e};
    }

    template <typename Req, typename Resp>
    Result call(uint32_t opcode, const Req& req, Resp& resp,
                size_t shm_in_len = 0, size_t* out_shm_len = nullptr) const {
        static_assert(std::is_trivially_copyable_v<Req>, "Req must be trivially copyable");
        static_assert(std::is_trivially_copyable_v<Resp>, "Resp must be trivially copyable");
        size_t got = 0;
        auto r = call_raw(opcode, &req, sizeof(Req), shm_in_len, &resp, sizeof(Resp), &got, out_shm_len);
        if (r.ok() && got != sizeof(Resp)) return err(ZMOD_ERR_FAILED, "SHORT_ROOT_RESPONSE");
        return r;
    }

    void close() noexcept {
        if (ch_ && vt_ && vt_->close) vt_->close(ch_);
        ch_ = nullptr;
        vt_ = nullptr;
    }

private:
    ZModRootChannel*             ch_ = nullptr;
    const ZModRootChannelVTable* vt_ = nullptr;
};

// ============================================================================
class ScriptNext {
public:
    explicit ScriptNext(const ZModScriptCall* call) : call_(call) {}
    Result call(std::string& out) const {
        ZModStrView body{}, error{};
        const auto st = call_->next(call_->cookie, &body, &error);
        out = detail::to_sv(body);
        return {st, std::string(detail::to_sv(error))};
    }
private:
    const ZModScriptCall* call_;
};

class PythonProvider {
public:
    using Next = ScriptNext;
    virtual ~PythonProvider() = default;
    virtual Result handle_control(std::string_view op, std::string_view json,
                                  std::string& out, const Next& next) { return pass_through(); }
};

class LuaProvider {
public:
    using Next = ScriptNext;
    virtual ~LuaProvider() = default;
    virtual Result status_json(std::string&, const Next&) { return pass_through(); }
    virtual Result execute(std::string_view, std::string&, const Next&) { return pass_through(); }
    virtual Result execute_main_thread(std::string_view, int32_t, std::string&, const Next&) { return pass_through(); }
    virtual Result reset(std::string&, const Next&) { return pass_through(); }
    virtual Result logs(bool, std::string&, const Next&) { return pass_through(); }
};

class Event {
    ZModWeaveEvent& ev;
    Result set(bool reply, std::string_view json) {
        if (ev.struct_size < sizeof(ev) || !ev.set_json) return err(ZMOD_ERR_UNSUPPORTED);
        return {ev.set_json(ev.event_cookie,reply,detail::from_sv(json)),{}};
    }
public:
    explicit Event(ZModWeaveEvent& event) : ev(event) {}
    std::string_view sender() const { return detail::to_sv(ev.sender); }
    std::string_view payload() const { return detail::to_sv(ev.payload_json); }
    std::string_view response() const { return detail::to_sv(ev.response_json); }
    Result replace(std::string_view json) { return set(false,json); }
    Result reply(std::string_view json) { return set(true,json); }
    void cancel() { ev.cancelled = true; }
};

class ImGuiFrame {
    const ZModImGuiFrame& f;
public:
    explicit ImGuiFrame(const ZModImGuiFrame& frame) : f(frame) {}
    bool shortcut_pressed(std::string_view chord) const {
        return f.struct_size >= offsetof(ZModImGuiFrame, shortcut_pressed) + sizeof(f.shortcut_pressed) &&
               f.shortcut_pressed && f.shortcut_pressed(detail::from_sv(chord));
    }
    uint64_t frame_index() const { return f.frame_index; }
    float width() const { return f.width; }
    float height() const { return f.height; }
    float delta_time() const { return f.delta_time; }
    void text(std::string_view s) const { f.text(detail::from_sv(s)); }
    void same_line() const { f.same_line(); }
    void separator() const { f.separator(); }
    bool button(std::string_view label) const { return f.button(detail::from_sv(label)); }
    bool checkbox(std::string_view label, bool& value) const { return f.checkbox(detail::from_sv(label), &value); }
    bool slider_float(std::string_view label, float& value, float lo, float hi) const {
        return f.slider_float(detail::from_sv(label), &value, lo, hi);
    }
    void progress(float value) const { f.progress(value); }
    void line(float x, float y, float x2, float y2, uint32_t color, float thickness = 1) const {
        f.line(x, y, x2, y2, color, thickness);
    }
    void rect_filled(float x, float y, float x2, float y2, uint32_t color, float rounding = 0) const {
        f.rect_filled(x, y, x2, y2, color, rounding);
    }
    void circle_filled(float x, float y, float radius, uint32_t color) const {
        f.circle_filled(x, y, radius, color);
    }
    void draw_text(float x, float y, uint32_t color, std::string_view s) const {
        f.draw_text(x, y, color, detail::from_sv(s));
    }
};

#include "providers.inc"

// AppContext: High-level service registration facade passed to AppMod::on_init
// ============================================================================
enum class MenuSlot : uint32_t {
    Before = ZMOD_MENU_BEFORE, Body = ZMOD_MENU_BODY, After = ZMOD_MENU_AFTER
};
struct MenuStyle {
    std::string_view title_zh{}, title_en{};
    std::optional<int32_t> order{};
};

class AppContext : public ProviderContext {
public:
    AppContext(const ZModAppHostApi* host, const ZModAppModContext* ctx) noexcept
        : ProviderContext(host), ctx_(ctx) {}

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

    MemoryNext builtin_memory() const noexcept {
        return MemoryNext(host_ && host_->builtin_memory ? host_->builtin_memory(host_->host_cookie) : nullptr);
    }

    Result register_memory_provider(std::unique_ptr<MemoryProvider> provider,
                                    ZModProviderMode mode = ZMOD_PROVIDER_OVERRIDE,
                                    int32_t priority = 0,
                                    uint64_t* out_handle = nullptr) const {
        if (!host_ || !host_->register_memory_provider || !provider) {
            return err(ZMOD_ERR_INVALID_ARG, "INVALID_MEMORY_PROVIDER");
        }
        auto* raw = provider.release();
        ZModMemoryVTable vt{};
        vt.struct_size = sizeof(vt);
        vt.abi_version = ZMOD_ABI_VERSION;
        vt.user_data = raw;
        vt.read = [](void* ud, uintptr_t addr, void* out, size_t size,
                     const ZModMemoryVTable* next, char* eb, size_t ec) -> ZModStatus {
            return detail::guard_boundary(eb, ec, [&] {
                return static_cast<MemoryProvider*>(ud)->read(addr, out, size, MemoryNext(next));
            });
        };
        vt.read_parallel = [](void* ud, uintptr_t addr, void* out, size_t size,
                              const ZModMemoryVTable* next, char* eb, size_t ec) -> ZModStatus {
            return detail::guard_boundary(eb, ec, [&] {
                return static_cast<MemoryProvider*>(ud)->read_parallel(addr, out, size, MemoryNext(next));
            });
        };
        vt.write = [](void* ud, uintptr_t addr, const void* in, size_t size,
                      const ZModMemoryVTable* next, char* eb, size_t ec) -> ZModStatus {
            return detail::guard_boundary(eb, ec, [&] {
                return static_cast<MemoryProvider*>(ud)->write(addr, in, size, MemoryNext(next));
            });
        };
        vt.patch = [](void* ud, uintptr_t addr, const void* in, size_t size,
                      const ZModMemoryVTable* next, char* eb, size_t ec) -> ZModStatus {
            return detail::guard_boundary(eb, ec, [&] {
                return static_cast<MemoryProvider*>(ud)->patch(addr, in, size, MemoryNext(next));
            });
        };
        vt.protect = [](void* ud, uintptr_t addr, size_t size, uint32_t new_perms, uint32_t* old_perms,
                        const ZModMemoryVTable* next, char* eb, size_t ec) -> ZModStatus {
            return detail::guard_boundary(eb, ec, [&] {
                return static_cast<MemoryProvider*>(ud)->protect(addr, size, new_perms, old_perms, MemoryNext(next));
            });
        };
        vt.read_maps = [](void* ud, ZModMemoryRegionEmitFn emit, void* emit_ctx,
                          const ZModMemoryVTable* next, char* eb, size_t ec) -> ZModStatus {
            return detail::guard_boundary(eb, ec, [&] {
                auto emitter = [&](const MemoryRegion& r) -> bool {
                    ZModMemoryRegion raw_r{};
                    raw_r.struct_size = sizeof(raw_r);
                    raw_r.perms = r.perms;
                    raw_r.start = r.start;
                    raw_r.end = r.end;
                    raw_r.offset = r.offset;
                    raw_r.inode = r.inode;
                    raw_r.device = detail::from_sv(r.device);
                    raw_r.path = detail::from_sv(r.path);
                    return emit(&raw_r, emit_ctx);
                };
                return static_cast<MemoryProvider*>(ud)->read_maps(emitter, MemoryNext(next));
            });
        };
        vt.find_pattern = [](void* ud, const uint8_t* data, size_t size,
                             const uint8_t* bytes, const uint8_t* masks, size_t pat_len,
                             size_t start, size_t alignment, size_t* out_offset,
                             const ZModMemoryVTable* next) -> ZModStatus {
            size_t offset = size;
            bool handled = false;
#if defined(__cpp_exceptions)
            try {
                handled = static_cast<MemoryProvider*>(ud)->find_pattern(
                    data, size, bytes, masks, pat_len, start, alignment, offset, MemoryNext(next));
            } catch (...) {
                return ZMOD_ERR_FAILED;
            }
#else
            handled = static_cast<MemoryProvider*>(ud)->find_pattern(
                data, size, bytes, masks, pat_len, start, alignment, offset, MemoryNext(next));
#endif
            if (!handled) return ZMOD_PASS_THROUGH;
            if (out_offset) *out_offset = offset;
            return ZMOD_OK;
        };
        vt.status_json = [](void* ud, char* out_buf, size_t out_cap, size_t* out_len,
                            const ZModMemoryVTable* next) -> ZModStatus {
            std::string json;
#if defined(__cpp_exceptions)
            try {
                json = static_cast<MemoryProvider*>(ud)->status_json(MemoryNext(next));
            } catch (...) {
                return ZMOD_ERR_FAILED;
            }
#else
            json = static_cast<MemoryProvider*>(ud)->status_json(MemoryNext(next));
#endif
            if (json.empty()) return ZMOD_PASS_THROUGH;
            if (out_len) *out_len = json.size();
            if (!out_buf || out_cap == 0) return ZMOD_ERR_BUFFER_SMALL;
            const size_t n = std::min(json.size(), out_cap - 1);
            std::memcpy(out_buf, json.data(), n);
            out_buf[n] = '\0';
            return ZMOD_OK;
        };
        vt.destroy = [](void* ud) { delete static_cast<MemoryProvider*>(ud); };

        uint64_t handle = 0;
        char e[256]{};
        const auto st = host_->register_memory_provider(host_->host_cookie, &vt, mode, priority,
                                                        &handle, e, sizeof(e));
        if (st != ZMOD_OK) {
            delete raw;
            return {st, e};
        }
        if (out_handle) *out_handle = handle;
        return ok();
    }

    Result register_search_provider(std::unique_ptr<MemorySearchProvider> provider,
                                    ZModProviderMode mode = ZMOD_PROVIDER_OVERRIDE,
                                    int32_t priority = 0,
                                    uint64_t* out_handle = nullptr) const {
        if (!host_ || !host_->register_search_provider || !provider) {
            return err(ZMOD_ERR_INVALID_ARG, "INVALID_SEARCH_PROVIDER");
        }
        auto* raw = provider.release();
        ZModSearchVTable vt{};
        vt.struct_size = sizeof(vt);
        vt.abi_version = ZMOD_ABI_VERSION;
        vt.user_data = raw;
        vt.scan = [](void* ud, const ZModSearchRequest* raw_req,
                     ZModSearchHitEmitFn emit, void* emit_ctx,
                     ZModSearchStats* raw_stats,
                     const ZModSearchVTable* next, char* eb, size_t ec) -> ZModStatus {
            return detail::guard_boundary(eb, ec, [&] {
                SearchQuery q;
                q.fuzzy = raw_req->fuzzy;
                q.is_group = raw_req->is_group;
                q.ordered_group = raw_req->ordered_group;
                q.group_span = raw_req->group_span;
                q.expression = std::string(detail::to_sv(raw_req->expression));
                q.value_type = std::string(detail::to_sv(raw_req->value_type));
                q.regions_csv = std::string(detail::to_sv(raw_req->regions_csv));
                q.range_start = raw_req->range_start;
                q.range_end = raw_req->range_end;
                q.alignment = raw_req->alignment;
                q.max_results = raw_req->max_results;
                q.max_bytes = raw_req->max_bytes;
                q.timeout_ms = raw_req->timeout_ms;

                auto sink = [&](uintptr_t addr, const uint8_t* bytes, size_t len, std::string_view type) -> bool {
                    ZModSearchHit h{};
                    h.address = addr;
                    h.bytes = bytes;
                    h.byte_len = len;
                    h.value_type = detail::from_sv(type);
                    return emit(&h, emit_ctx);
                };
                SearchStats stats;
                Result r = static_cast<MemorySearchProvider*>(ud)->scan(q, sink, stats, SearchNext(next));
                if (raw_stats && r.ok()) {
                    raw_stats->scanned_bytes = stats.scanned_bytes;
                    raw_stats->read_failures = stats.read_failures;
                    raw_stats->truncated = stats.truncated;
                    detail::write_err(raw_stats->stop_reason, sizeof(raw_stats->stop_reason), stats.stop_reason);
                    detail::write_err(raw_stats->read_error, sizeof(raw_stats->read_error), stats.read_error);
                }
                return r;
            });
        };
        vt.refine = [](void* ud, const ZModRefineRequest* raw_req,
                       ZModSearchHitEmitFn emit, void* emit_ctx,
                       const ZModSearchVTable* next, char* eb, size_t ec) -> ZModStatus {
            return detail::guard_boundary(eb, ec, [&] {
                RefineQuery q;
                q.mode = std::string(detail::to_sv(raw_req->mode));
                q.value = std::string(detail::to_sv(raw_req->value));
                q.session_value_type = std::string(detail::to_sv(raw_req->session_value_type));
                q.hits.reserve(raw_req->hit_count);
                for (size_t i = 0; i < raw_req->hit_count; ++i) {
                    SearchHit h;
                    h.address = raw_req->hits[i].address;
                    if (raw_req->hits[i].bytes && raw_req->hits[i].byte_len) {
                        h.bytes.assign(raw_req->hits[i].bytes, raw_req->hits[i].bytes + raw_req->hits[i].byte_len);
                    }
                    h.value_type = std::string(detail::to_sv(raw_req->hits[i].value_type));
                    q.hits.push_back(std::move(h));
                }
                auto sink = [&](uintptr_t addr, const uint8_t* bytes, size_t len, std::string_view type) -> bool {
                    ZModSearchHit h{};
                    h.address = addr;
                    h.bytes = bytes;
                    h.byte_len = len;
                    h.value_type = detail::from_sv(type);
                    return emit(&h, emit_ctx);
                };
                return static_cast<MemorySearchProvider*>(ud)->refine(q, sink, SearchNext(next));
            });
        };
        vt.destroy = [](void* ud) { delete static_cast<MemorySearchProvider*>(ud); };

        uint64_t handle = 0;
        char e[256]{};
        const auto st = host_->register_search_provider(host_->host_cookie, &vt, mode, priority,
                                                        &handle, e, sizeof(e));
        if (st != ZMOD_OK) {
            delete raw;
            return {st, e};
        }
        if (out_handle) *out_handle = handle;
        return ok();
    }

    Result on_weave(std::string_view point_name, int32_t priority,
                    std::function<Result(ZModWeaveEvent&)> cb,
                    uint64_t* out_handle = nullptr) const {
        if (!host_ || !host_->register_weave_callback || !cb) {
            return err(ZMOD_ERR_INVALID_ARG, "INVALID_WEAVE_CALLBACK");
        }
        using Fn = std::function<Result(ZModWeaveEvent&)>;
        auto* heap_cb = new Fn(std::move(cb));
        auto trampoline = [](void* ud, ZModWeaveEvent* ev) -> ZModStatus {
            char ignored[8]{};
            return detail::guard_boundary(ignored, sizeof(ignored), [&] {
                return (*static_cast<Fn*>(ud))(*ev);
            });
        };
        auto destroy_cb = [](void* ud) { delete static_cast<Fn*>(ud); };
        uint64_t handle = 0;
        char e[256]{};
        const auto st = host_->register_weave_callback(
            host_->host_cookie, detail::from_sv(point_name), priority,
            trampoline, heap_cb, destroy_cb, &handle, e, sizeof(e));
        if (st != ZMOD_OK) {
            delete heap_cb;
            return {st, e};
        }
        if (out_handle) *out_handle = handle;
        return ok();
    }

    using Notification = std::function<Result(std::string_view)>;
    Result on_notification(std::string_view point, Notification callback, int32_t priority = 0) const {
        if (!callback) return err(ZMOD_ERR_INVALID_ARG, "EMPTY_NOTIFICATION_CALLBACK");
        return on_weave(point, priority, [cb = std::move(callback)](ZModWeaveEvent& event) {
            return cb(detail::to_sv(event.payload_json));
        });
    }
    Result on_config_changed(Notification callback) const {
        return on_notification("config.changed", std::move(callback));
    }
    Result subscribe(std::string_view topic, Notification callback) const {
        if (!valid_topic(topic)) return err(ZMOD_ERR_INVALID_ARG, "INVALID_MESSAGE_TOPIC");
        return on_notification("message." + std::string(topic), std::move(callback));
    }
    Result publish(std::string_view topic, std::string_view json) const {
        if (!host_ || host_->struct_size < offsetof(ZModAppHostApi, publish_message) + sizeof(host_->publish_message)
            || !host_->publish_message) return err(ZMOD_ERR_UNSUPPORTED, "MESSAGES_UNAVAILABLE");
        if (!valid_topic(topic)) return err(ZMOD_ERR_INVALID_ARG, "INVALID_MESSAGE_TOPIC");
        const auto st = host_->publish_message(host_->host_cookie, detail::from_sv(topic), detail::from_sv(json));
        return st == ZMOD_OK ? ok() : err(st, "MESSAGE_DELIVERY_FAILED");
    }
    Result data_directory(std::string& out) const {
        out.clear();
        if (!host_ || host_->struct_size < offsetof(ZModAppHostApi, data_directory) + sizeof(host_->data_directory)
            || !host_->data_directory) return err(ZMOD_ERR_UNSUPPORTED, "DATA_DIRECTORY_UNAVAILABLE");
        char path[4096]{};
        size_t length = 0;
        const auto st = host_->data_directory(host_->host_cookie, path, sizeof(path), &length);
        if (st != ZMOD_OK) return err(st, "DATA_DIRECTORY_UNAVAILABLE");
        if (length >= sizeof(path)) return err(ZMOD_ERR_BUFFER_SMALL, "INVALID_DIRECTORY_LENGTH");
        out.assign(path, length);
        return ok();
    }

    Result open_root_channel(size_t shm_bytes, std::unique_ptr<RootChannel>& out) const {
        out.reset();
        if (!host_ || !host_->open_root_channel) {
            return err(ZMOD_ERR_UNSUPPORTED, "ROOT_CHANNEL_UNAVAILABLE");
        }
        ZModRootChannel* ch = nullptr;
        const ZModRootChannelVTable* vt = nullptr;
        char e[256]{};
        const auto st = host_->open_root_channel(host_->host_cookie, shm_bytes, &ch, &vt, e, sizeof(e));
        if (st != ZMOD_OK || !ch || !vt) return {st == ZMOD_OK ? ZMOD_ERR_FAILED : st, e};
        out = std::make_unique<RootChannel>(ch, vt);
        return ok();
    }

    Result register_hook_provider(std::unique_ptr<HookProvider> provider,
                                  ZModProviderMode mode = ZMOD_PROVIDER_OVERRIDE,
                                  int32_t priority = 0,
                                  uint64_t* out_handle = nullptr) const {
        if (!host_ || !host_->register_hook_provider || !provider) {
            return err(ZMOD_ERR_INVALID_ARG, "INVALID_HOOK_PROVIDER");
        }
        auto* raw = provider.release();
        ZModHookVTable vt{};
        vt.struct_size = sizeof(vt);
        vt.abi_version = ZMOD_ABI_VERSION;
        vt.user_data = raw;
        vt.hook = [](void* ud, void* target, void* replacement, void** out_orig,
                     const ZModHookVTable* next, char* eb, size_t ec) -> ZModStatus {
            return detail::guard_boundary(eb, ec, [&] {
                return static_cast<HookProvider*>(ud)->hook(target, replacement, out_orig, HookNext(next));
            });
        };
        vt.unhook = [](void* ud, void* target, const ZModHookVTable* next, char* eb, size_t ec) -> ZModStatus {
            return detail::guard_boundary(eb, ec, [&] {
                return static_cast<HookProvider*>(ud)->unhook(target, HookNext(next));
            });
        };
        vt.destroy = [](void* ud) { delete static_cast<HookProvider*>(ud); };

        uint64_t handle = 0;
        char e[256]{};
        const auto st = host_->register_hook_provider(host_->host_cookie, &vt, mode, priority,
                                                      &handle, e, sizeof(e));
        if (st != ZMOD_OK) {
            delete raw;
            return {st, e};
        }
        if (out_handle) *out_handle = handle;
        return ok();
    }

    using McpToolHandler = std::function<Result(std::string_view args_json, std::string& out_json)>;

    Result register_mcp_tool(std::string_view name,
                             std::string_view description,
                             McpToolHandler handler,
                             std::string_view schema_json = R"({"type":"object","properties":{}})",
                             uint64_t* out_handle = nullptr) const {
        return register_json_handler(name,description,std::move(handler),schema_json,out_handle,{},0,false);
    }

    Result export_api(std::string_view api, uint32_t major, std::string_view method,
                      McpToolHandler handler, bool web_visible = false) const {
        if (!valid_topic(api) || !major || !valid_topic(method)) return err(ZMOD_ERR_INVALID_ARG);
        if (!host_ || host_->struct_size < offsetof(ZModAppHostApi, export_api) + sizeof(host_->export_api)
            || !host_->export_api) return err(ZMOD_ERR_UNSUPPORTED);
        return register_json_handler(method,{},std::move(handler),{},nullptr,api,major,web_visible);
    }
    Result call_api(std::string_view api, uint32_t major, std::string_view method,
                    std::string_view args, std::string& out) const {
        if (!valid_topic(api) || !major || !valid_topic(method)) return err(ZMOD_ERR_INVALID_ARG);
        return request(ZMOD_API_CALL,std::string(api)+"@"+std::to_string(major),method,args,&out);
    }
    Result list_apis(std::string& out) const { return request(ZMOD_API_LIST,{},{},{},&out); }
    Result define_registry(std::string_view name) const { return request(ZMOD_REGISTRY_DEFINE,name); }
    Result registry_put(std::string_view name, std::string_view key, std::string_view json) const {
        return request(ZMOD_REGISTRY_PUT,name,key,json);
    }
    Result registry_get(std::string_view name, std::string_view key, std::string& out) const {
        return request(ZMOD_REGISTRY_GET,name,key,{},&out);
    }
    Result registry_erase(std::string_view name, std::string_view key) const {
        return request(ZMOD_REGISTRY_ERASE,name,key);
    }
    Result registry_list(std::string_view name, std::string& out) const {
        return request(ZMOD_REGISTRY_LIST,name,{},{},&out);
    }
    Result list_resources(std::string& out) const { return request(ZMOD_RESOURCE_LIST,{},{},{},&out); }
    Result read_resource(std::string_view key, std::string& bytes, std::string_view owner = {}) const {
        return request(ZMOD_RESOURCE_READ,owner,key,{},&bytes);
    }
    Result on_event(std::string_view topic, int32_t priority, std::function<Result(Event&)> fn,
                    uint64_t* handle = nullptr) const {
        // InputProvider forwards unhandled actions and chords to the event bus.
        const bool shortcut = topic.starts_with("shortcut.") && topic.size() <= 9 + 64 &&
            topic.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._+-") == std::string_view::npos;
        const bool action = topic.starts_with("input.") && topic.size() <= 6 + 96 &&
            topic.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-") == std::string_view::npos;
        if (!fn || (!valid_topic(topic) && !shortcut && !action)) return err(ZMOD_ERR_INVALID_ARG);
        return on_weave("event." + std::string(topic),priority,[fn=std::move(fn)](ZModWeaveEvent& e) {
            if (e.struct_size < sizeof(e) || !e.set_json) return err(ZMOD_ERR_UNSUPPORTED);
            Event event(e);
            return fn(event);
        },handle);
    }
    Result unsubscribe(uint64_t handle) const {
        if (!host_ || !host_->unregister_weave_callback) return err(ZMOD_ERR_UNSUPPORTED);
        return {host_->unregister_weave_callback(host_->host_cookie,handle),{}};
    }
    Result dispatch_event(std::string_view name, std::string_view input, std::string& out) const {
        if (!valid_topic(name)) return err(ZMOD_ERR_INVALID_ARG);
        return request(ZMOD_DISPATCH_EVENT,name,{},input,&out);
    }

private:
    Result request(ZModExtensionOp op, std::string_view name, std::string_view key = {},
                   std::string_view input = {}, std::string* out = nullptr) const {
        if (!host_ || host_->struct_size < offsetof(ZModAppHostApi, extension) + sizeof(host_->extension)
            || !host_->extension) return err(ZMOD_ERR_UNSUPPORTED,"EXTENSION_UNAVAILABLE");
        std::string buf;
        if (out) buf.resize(op == ZMOD_RESOURCE_READ ? 2*1024*1024 : 65536);
        size_t n = 0;
        char error[256]{};
        auto st = host_->extension(host_->host_cookie,op,detail::from_sv(name),detail::from_sv(key),
                                   detail::from_sv(input),buf.data(),buf.size(),&n,error,sizeof(error));
        if (out) {
            if (n <= buf.size()) out->assign(buf.data(),n);
            else out->clear();
        }
        return {st,error};
    }
    Result register_json_handler(std::string_view name, std::string_view description,
            McpToolHandler handler, std::string_view schema_json, uint64_t* out_handle,
            std::string_view api, uint32_t major, bool web) const {
        if (!host_ || (!major && !host_->register_mcp_tool) || name.empty() || !handler) {
            return err(ZMOD_ERR_INVALID_ARG, "INVALID_MCP_TOOL");
        }
        auto* heap_fn = new McpToolHandler(std::move(handler));
        ZModMcpToolDescriptor desc{};
        desc.struct_size = sizeof(desc);
        desc.abi_version = ZMOD_ABI_VERSION;
        desc.name = detail::from_sv(name);
        desc.description = detail::from_sv(description);
        desc.schema_json = detail::from_sv(schema_json);
        desc.user_data = heap_fn;
        desc.handler = [](void* ud, ZModStrView args_json,
                          char* out_buf, size_t out_cap, size_t* out_len,
                          char* eb, size_t ec) -> ZModStatus {
            return detail::guard_boundary(eb, ec, [&]() -> Result {
                std::string reply;
                Result r = (*static_cast<McpToolHandler*>(ud))(detail::to_sv(args_json), reply);
                if (!r.ok()) return r;
                if (out_len) *out_len = reply.size();
                if (reply.size() >= out_cap) return err(ZMOD_ERR_BUFFER_SMALL, "MCP_TOOL_RESPONSE_TOO_LARGE");
                if (out_buf && out_cap > 0) {
                    if (!reply.empty()) std::memcpy(out_buf, reply.data(), reply.size());
                    out_buf[reply.size()] = '\0';
                }
                return ok();
            });
        };
        desc.destroy_user_data = [](void* ud) { delete static_cast<McpToolHandler*>(ud); };

        uint64_t handle = 0;
        char e[256]{};
        const auto st = major ? host_->export_api(host_->host_cookie,detail::from_sv(api),major,&desc,web,e,sizeof(e))
                              : host_->register_mcp_tool(host_->host_cookie, &desc, &handle, e, sizeof(e));
        if (st != ZMOD_OK) {
            delete heap_fn;
            return {st, e};
        }
        if (out_handle) *out_handle = handle;
        return ok();
    }

public:
    // Public, versioned JSON services reuse the existing custom MCP registry.
    Result register_service(std::string_view name, uint32_t major, std::string_view description,
                            McpToolHandler handler, std::string_view schema = R"({"type":"object"})") const {
        if (!valid_topic(name) || !major) return err(ZMOD_ERR_INVALID_ARG, "INVALID_SERVICE_VERSION_OR_NAME");
        return register_mcp_tool(service_key(name, major), description, std::move(handler), schema);
    }
    Result call_service(std::string_view name, uint32_t major, std::string_view args, std::string& out) const {
        if (!valid_topic(name) || !major) return err(ZMOD_ERR_INVALID_ARG, "INVALID_SERVICE_VERSION_OR_NAME");
        return call_mod_tool(service_key(name, major), args, out);
    }
    Result service_info(std::string_view name, uint32_t major, std::string& out) const {
        if (!valid_topic(name) || !major) return err(ZMOD_ERR_INVALID_ARG, "INVALID_SERVICE_VERSION_OR_NAME");
        return execute_command("ZMOD_SERVICE_INFO", service_key(name, major), out);
    }

    Result overlay_command(std::string_view command,
                           std::string_view descriptor_json,
                           std::string* out_body = nullptr) const {
        if (!host_ || !host_->overlay_command) {
            return err(ZMOD_ERR_UNSUPPORTED, "OVERLAY_COMMAND_UNAVAILABLE");
        }
        std::string buf(4096, '\0');
        size_t len = 0;
        char e[256]{};
        const auto st = host_->overlay_command(
            host_->host_cookie, detail::from_sv(command), detail::from_sv(descriptor_json),
            buf.data(), buf.size(), &len, e, sizeof(e));
        if (st != ZMOD_OK) return {st, e};
        if (out_body) out_body->assign(buf.data(), std::min(len, buf.size()));
        return ok();
    }

    Result overlay_set_panel(std::string_view panel_json) const {
        return overlay_command("OVERLAY_PANEL_SET", panel_json);
    }
    Result overlay_set_widget(std::string_view widget_json) const {
        return overlay_command("OVERLAY_WIDGET_SET", widget_json);
    }
    Result overlay_set_primitive(std::string_view primitive_json) const {
        return overlay_command("RENDER_PRIMITIVE_SET", primitive_json);
    }

    Result register_breakpoint_provider(std::unique_ptr<BreakpointProvider> provider,
                                        ZModProviderMode mode = ZMOD_PROVIDER_OVERRIDE,
                                        int32_t priority = 0,
                                        uint64_t* out_handle = nullptr) const {
        if (!host_ || !host_->register_breakpoint_provider || !provider) {
            return err(ZMOD_ERR_INVALID_ARG, "INVALID_BREAKPOINT_PROVIDER");
        }
        auto* raw = provider.release();
        ZModBreakpointVTable vt{};
        vt.struct_size = sizeof(vt);
        vt.abi_version = ZMOD_ABI_VERSION;
        vt.user_data = raw;
        vt.set = [](void* ud, uintptr_t addr, ZModStrView type, size_t len, ZModStrView owner,
                    char* ob, size_t oc, size_t* ol, const ZModBreakpointVTable* next, char* eb, size_t ec) -> ZModStatus {
            return detail::guard_boundary(eb, ec, [&]() -> Result {
                std::string out;
                auto r = static_cast<BreakpointProvider*>(ud)->set(addr, detail::to_sv(type), len,
                    detail::to_sv(owner), out, BreakpointNext(next));
                if (!r.ok()) return r;
                return detail::copy_str_out(out, ob, oc, ol);
            });
        };
        vt.clear = [](void* ud, uintptr_t addr, ZModStrView owner,
                      char* ob, size_t oc, size_t* ol, const ZModBreakpointVTable* next, char* eb, size_t ec) -> ZModStatus {
            return detail::guard_boundary(eb, ec, [&]() -> Result {
                std::string out;
                auto r = static_cast<BreakpointProvider*>(ud)->clear(addr, detail::to_sv(owner), out, BreakpointNext(next));
                if (!r.ok()) return r;
                return detail::copy_str_out(out, ob, oc, ol);
            });
        };
        vt.clear_all = [](void* ud, char* ob, size_t oc, size_t* ol,
                          const ZModBreakpointVTable* next, char* eb, size_t ec) -> ZModStatus {
            return detail::guard_boundary(eb, ec, [&]() -> Result {
                std::string out;
                auto r = static_cast<BreakpointProvider*>(ud)->clear_all(out, BreakpointNext(next));
                if (!r.ok()) return r;
                return detail::copy_str_out(out, ob, oc, ol);
            });
        };
        vt.list = [](void* ud, char* ob, size_t oc, size_t* ol,
                     const ZModBreakpointVTable* next, char* eb, size_t ec) -> ZModStatus {
            return detail::guard_boundary(eb, ec, [&]() -> Result {
                std::string out;
                auto r = static_cast<BreakpointProvider*>(ud)->list(out, BreakpointNext(next));
                if (!r.ok()) return r;
                return detail::copy_str_out(out, ob, oc, ol);
            });
        };
        vt.control = [](void* ud, uintptr_t addr, ZModStrView action,
                        char* ob, size_t oc, size_t* ol, const ZModBreakpointVTable* next, char* eb, size_t ec) -> ZModStatus {
            return detail::guard_boundary(eb, ec, [&]() -> Result {
                std::string out;
                auto r = static_cast<BreakpointProvider*>(ud)->control(addr, detail::to_sv(action), out, BreakpointNext(next));
                if (!r.ok()) return r;
                return detail::copy_str_out(out, ob, oc, ol);
            });
        };
        vt.hits = [](void* ud, uintptr_t af, size_t off, size_t lim, bool nf, ZModStrView owner, uint64_t after,
                     char* ob, size_t oc, size_t* ol, const ZModBreakpointVTable* next, char* eb, size_t ec) -> ZModStatus {
            return detail::guard_boundary(eb, ec, [&]() -> Result {
                std::string out;
                auto r = static_cast<BreakpointProvider*>(ud)->hits(af, off, lim, nf, detail::to_sv(owner),
                    after, out, BreakpointNext(next));
                if (!r.ok()) return r;
                return detail::copy_str_out(out, ob, oc, ol);
            });
        };
        vt.backtrace = [](void* ud, uint64_t hit_id, size_t max_frames,
                          char* ob, size_t oc, size_t* ol, const ZModBreakpointVTable* next, char* eb, size_t ec) -> ZModStatus {
            return detail::guard_boundary(eb, ec, [&]() -> Result {
                std::string out;
                auto r = static_cast<BreakpointProvider*>(ud)->backtrace(hit_id, max_frames, out, BreakpointNext(next));
                if (!r.ok()) return r;
                return detail::copy_str_out(out, ob, oc, ol);
            });
        };
        vt.status_json = [](void* ud, char* ob, size_t oc, size_t* ol, const ZModBreakpointVTable* next) -> ZModStatus {
            std::string json;
#if defined(__cpp_exceptions)
            try { json = static_cast<BreakpointProvider*>(ud)->status_json(BreakpointNext(next)); }
            catch (...) { return ZMOD_ERR_FAILED; }
#else
            json = static_cast<BreakpointProvider*>(ud)->status_json(BreakpointNext(next));
#endif
            if (json.empty()) return ZMOD_PASS_THROUGH;
            return detail::copy_str_out(json, ob, oc, ol).code;
        };
        vt.destroy = [](void* ud) { delete static_cast<BreakpointProvider*>(ud); };

        uint64_t handle = 0; char e[256]{};
        const auto st = host_->register_breakpoint_provider(host_->host_cookie, &vt, mode, priority, &handle, e, sizeof(e));
        if (st != ZMOD_OK) { delete raw; return {st, e}; }
        if (out_handle) *out_handle = handle;
        return ok();
    }

    Result register_frida_provider(std::unique_ptr<FridaProvider> provider,
                                   ZModProviderMode mode = ZMOD_PROVIDER_OVERRIDE,
                                   int32_t priority = 0,
                                   uint64_t* out_handle = nullptr) const {
        if (!host_ || !host_->register_frida_provider || !provider) {
            return err(ZMOD_ERR_INVALID_ARG, "INVALID_FRIDA_PROVIDER");
        }
        auto* raw = provider.release();
        ZModFridaVTable vt{};
        vt.struct_size = sizeof(vt);
        vt.abi_version = ZMOD_ABI_VERSION;
        vt.user_data = raw;
        vt.handle_control = [](void* ud, ZModStrView req_json, char* ob, size_t oc, size_t* ol,
                               const ZModFridaVTable* next, char* eb, size_t ec) -> ZModStatus {
            return detail::guard_boundary(eb, ec, [&]() -> Result {
                std::string out;
                auto r = static_cast<FridaProvider*>(ud)->handle_control(detail::to_sv(req_json), out, FridaNext(next));
                if (!r.ok()) return r;
                return detail::copy_str_out(out, ob, oc, ol);
            });
        };
        vt.handle_script = [](void* ud, ZModStrView cmd, ZModStrView req_json, char* ob, size_t oc, size_t* ol,
                              const ZModFridaVTable* next, char* eb, size_t ec) -> ZModStatus {
            return detail::guard_boundary(eb, ec, [&]() -> Result {
                std::string out;
                auto r = static_cast<FridaProvider*>(ud)->handle_script(detail::to_sv(cmd), detail::to_sv(req_json), out, FridaNext(next));
                if (!r.ok()) return r;
                return detail::copy_str_out(out, ob, oc, ol);
            });
        };
        vt.owns_address = [](void* ud, uintptr_t addr, bool* out_owned, const ZModFridaVTable* next) -> ZModStatus {
            bool owned = false;
            bool handled = false;
#if defined(__cpp_exceptions)
            try { handled = static_cast<FridaProvider*>(ud)->owns_address(addr, owned, FridaNext(next)); }
            catch (...) { return ZMOD_ERR_FAILED; }
#else
            handled = static_cast<FridaProvider*>(ud)->owns_address(addr, owned, FridaNext(next));
#endif
            if (!handled) return ZMOD_PASS_THROUGH;
            if (out_owned) *out_owned = owned;
            return ZMOD_OK;
        };
        vt.status_json = [](void* ud, char* ob, size_t oc, size_t* ol, const ZModFridaVTable* next) -> ZModStatus {
            std::string json;
#if defined(__cpp_exceptions)
            try { json = static_cast<FridaProvider*>(ud)->status_json(FridaNext(next)); }
            catch (...) { return ZMOD_ERR_FAILED; }
#else
            json = static_cast<FridaProvider*>(ud)->status_json(FridaNext(next));
#endif
            if (json.empty()) return ZMOD_PASS_THROUGH;
            return detail::copy_str_out(json, ob, oc, ol).code;
        };
        vt.script_status_json = [](void* ud, char* ob, size_t oc, size_t* ol, const ZModFridaVTable* next) -> ZModStatus {
            std::string json;
#if defined(__cpp_exceptions)
            try { json = static_cast<FridaProvider*>(ud)->script_status_json(FridaNext(next)); }
            catch (...) { return ZMOD_ERR_FAILED; }
#else
            json = static_cast<FridaProvider*>(ud)->script_status_json(FridaNext(next));
#endif
            if (json.empty()) return ZMOD_PASS_THROUGH;
            return detail::copy_str_out(json, ob, oc, ol).code;
        };
        vt.destroy = [](void* ud) { delete static_cast<FridaProvider*>(ud); };
        vt.ensure_initialized = [](void* ud, const ZModFridaVTable* next, char* eb, size_t ec) -> ZModStatus {
            return detail::guard_boundary(eb, ec, [&] {
                return static_cast<FridaProvider*>(ud)->ensure_initialized(FridaNext(next));
            });
        };
        vt.unload_all = [](void* ud, const ZModFridaVTable* next) -> ZModStatus {
            char ignored[8]{};
            return detail::guard_boundary(ignored, sizeof(ignored), [&] {
                return static_cast<FridaProvider*>(ud)->unload_all(FridaNext(next));
            });
        };

        uint64_t handle = 0; char e[256]{};
        const auto st = host_->register_frida_provider(host_->host_cookie, &vt, mode, priority, &handle, e, sizeof(e));
        if (st != ZMOD_OK) { delete raw; return {st, e}; }
        if (out_handle) *out_handle = handle;
        return ok();
    }

    Result register_il2cpp_provider(std::unique_ptr<Il2CppProvider> provider,
                                    ZModProviderMode mode = ZMOD_PROVIDER_OVERRIDE,
                                    int32_t priority = 0,
                                    uint64_t* out_handle = nullptr) const {
        if (!host_ || !host_->register_il2cpp_provider || !provider) {
            return err(ZMOD_ERR_INVALID_ARG, "INVALID_IL2CPP_PROVIDER");
        }
        auto* raw = provider.release();
        ZModIl2CppVTable vt{};
        vt.struct_size = sizeof(vt);
        vt.abi_version = ZMOD_ABI_VERSION;
        vt.user_data = raw;
        vt.resolve_api = [](void* ud, ZModStrView api_name, ZModStrView lib_path, uintptr_t lib_base,
                            uintptr_t* out_addr, const ZModIl2CppVTable* next) -> ZModStatus {
            char ignored[8]{};
            uintptr_t addr = 0;
            const auto st = detail::guard_boundary(ignored, sizeof(ignored), [&] {
                return static_cast<Il2CppProvider*>(ud)->resolve_api(
                    detail::to_sv(api_name), detail::to_sv(lib_path), lib_base, addr, Il2CppNext(next));
            });
            if (st == ZMOD_OK && out_addr) *out_addr = addr;
            return st;
        };
        vt.handle_command = [](void* ud, ZModStrView cmd, ZModStrView raw_args, char* ob, size_t oc, size_t* ol,
                               const ZModIl2CppVTable* next, char* eb, size_t ec) -> ZModStatus {
            return detail::guard_boundary(eb, ec, [&]() -> Result {
                std::string out;
                auto r = static_cast<Il2CppProvider*>(ud)->handle_command(
                    detail::to_sv(cmd), detail::to_sv(raw_args), out, Il2CppNext(next));
                if (!r.ok()) return r;
                return detail::copy_str_out(out, ob, oc, ol);
            });
        };
        vt.destroy = [](void* ud) { delete static_cast<Il2CppProvider*>(ud); };

        uint64_t handle = 0; char e[256]{};
        const auto st = host_->register_il2cpp_provider(host_->host_cookie, &vt, mode, priority, &handle, e, sizeof(e));
        if (st != ZMOD_OK) { delete raw; return {st, e}; }
        if (out_handle) *out_handle = handle;
        return ok();
    }

    Result register_unreal_provider(std::unique_ptr<UnrealProvider> provider,
                                    ZModProviderMode mode = ZMOD_PROVIDER_OVERRIDE,
                                    int32_t priority = 0,
                                    uint64_t* out_handle = nullptr) const {
        if (!host_ || !host_->register_unreal_provider || !provider) {
            return err(ZMOD_ERR_INVALID_ARG, "INVALID_UNREAL_PROVIDER");
        }
        auto* raw = provider.release();
        ZModUnrealVTable vt{};
        vt.struct_size = sizeof(vt);
        vt.abi_version = ZMOD_ABI_VERSION;
        vt.user_data = raw;
        vt.handle_control = [](void* ud, ZModStrView req_json, char* ob, size_t oc, size_t* ol,
                               const ZModUnrealVTable* next, char* eb, size_t ec) -> ZModStatus {
            return detail::guard_boundary(eb, ec, [&]() -> Result {
                std::string out;
                auto r = static_cast<UnrealProvider*>(ud)->handle_control(detail::to_sv(req_json), out, UnrealNext(next));
                if (!r.ok()) return r;
                return detail::copy_str_out(out, ob, oc, ol);
            });
        };
        vt.destroy = [](void* ud) { delete static_cast<UnrealProvider*>(ud); };

        uint64_t handle = 0; char e[256]{};
        const auto st = host_->register_unreal_provider(host_->host_cookie, &vt, mode, priority, &handle, e, sizeof(e));
        if (st != ZMOD_OK) { delete raw; return {st, e}; }
        if (out_handle) *out_handle = handle;
        return ok();
    }

    Result register_command_interceptor(std::unique_ptr<CommandInterceptor> interceptor,
                                        ZModProviderMode mode = ZMOD_PROVIDER_WRAP,
                                        int32_t priority = 0,
                                        uint64_t* out_handle = nullptr) const {
        if (!host_ || !host_->register_command_interceptor || !interceptor) {
            return err(ZMOD_ERR_INVALID_ARG, "INVALID_COMMAND_INTERCEPTOR");
        }
        auto* raw = interceptor.release();
        ZModCommandVTable vt{};
        vt.struct_size = sizeof(vt);
        vt.abi_version = ZMOD_ABI_VERSION;
        vt.user_data = raw;
        vt.handle = [](void* ud, ZModStrView cmd, ZModStrView raw_args, char* ob, size_t oc, size_t* ol,
                       const ZModCommandVTable* next, char* eb, size_t ec) -> ZModStatus {
            return detail::guard_boundary(eb, ec, [&]() -> Result {
                std::string out;
                auto r = static_cast<CommandInterceptor*>(ud)->handle(
                    detail::to_sv(cmd), detail::to_sv(raw_args), out, CommandNext(next));
                if (!r.ok()) return r;
                return detail::copy_str_out(out, ob, oc, ol);
            });
        };
        vt.destroy = [](void* ud) { delete static_cast<CommandInterceptor*>(ud); };

        uint64_t handle = 0; char e[256]{};
        const auto st = host_->register_command_interceptor(host_->host_cookie, &vt, mode, priority, &handle, e, sizeof(e));
        if (st != ZMOD_OK) { delete raw; return {st, e}; }
        if (out_handle) *out_handle = handle;
        return ok();
    }

    // Host Utilities: invoke any built-in runtime command, inline-hook, resolve symbol via xdl.
    Result execute_command(std::string_view cmd, std::string_view raw_args, std::string& out_body) const {
        if (!host_ || !host_->execute_command) {
            out_body.clear();
            return err(ZMOD_ERR_UNSUPPORTED, "HOST_EXEC_UNAVAILABLE");
        }
        std::string buf(262144, '\0'); size_t olen = 0; char eb[256]{};
        const auto st = host_->execute_command(host_->host_cookie, detail::from_sv(cmd),
            detail::from_sv(raw_args), buf.data(), buf.size(), &olen, eb, sizeof(eb));
        out_body.clear();
        if (st == ZMOD_OK) {
            if (olen >= buf.size()) return err(ZMOD_ERR_BUFFER_SMALL, "HOST_RESPONSE_TOO_LARGE");
            out_body.assign(buf.data(), olen);
        }
        return {st, eb};
    }

    // Local counterparts of runtime_capabilities, zmod_status, zmod_list_tools
    // and zmod_call_tool. Uses the existing host.exec permission and ABI.
    Result runtime_capabilities(std::string& out) const {
        return execute_command("CAPABILITIES", {}, out);
    }
    Result zmod_status(std::string& out) const {
        return execute_command("ZMOD_STATUS", {}, out);
    }
    Result list_mod_tools(std::string& out) const {
        return execute_command("ZMOD_TOOLS", {}, out);
    }
    Result call_mod_tool(std::string_view name, std::string_view args_json, std::string& out) const {
        if (name.size() < 2 || name.size() > 96) {
            out.clear();
            return err(ZMOD_ERR_INVALID_ARG, "INVALID_MCP_TOOL_NAME");
        }
        if (args_json.empty()) args_json = "{}";
        std::string args;
        const auto append_hex = [&](std::string_view value) {
            constexpr char digits[] = "0123456789abcdef";
            for (unsigned char ch : value) {
                args.push_back(digits[ch >> 4]);
                args.push_back(digits[ch & 15]);
            }
        };
        append_hex(name);
        args.push_back(' ');
        append_hex(args_json);
        return execute_command("ZMOD_CALL", args, out);
    }

    Result inline_hook(void* target, void* replacement, void** out_original) const {
        if (!host_ || !host_->inline_hook) return err(ZMOD_ERR_UNSUPPORTED, "HOST_INLINE_HOOK_UNAVAILABLE");
        char eb[256]{};
        const auto st = host_->inline_hook(host_->host_cookie, target, replacement, out_original, eb, sizeof(eb));
        return {st, eb};
    }

    Result inline_unhook(void* target) const {
        if (!host_ || !host_->inline_unhook) return err(ZMOD_ERR_UNSUPPORTED, "HOST_INLINE_UNHOOK_UNAVAILABLE");
        char eb[256]{};
        const auto st = host_->inline_unhook(host_->host_cookie, target, eb, sizeof(eb));
        return {st, eb};
    }

    Result resolve_symbol(std::string_view library_name, std::string_view symbol_name, uintptr_t& out_addr) const {
        if (!host_ || !host_->resolve_symbol) return err(ZMOD_ERR_UNSUPPORTED, "HOST_RESOLVE_SYMBOL_UNAVAILABLE");
        char eb[256]{};
        const auto st = host_->resolve_symbol(host_->host_cookie, detail::from_sv(library_name),
                                              detail::from_sv(symbol_name), &out_addr, eb, sizeof(eb));
        return {st, eb};
    }

    // Phase 4: Injection & Bootstrap Provider
    Result register_injection_provider(std::unique_ptr<InjectionProvider> provider,
                                       ZModProviderMode mode = ZMOD_PROVIDER_OVERRIDE,
                                       int32_t priority = 0,
                                       uint64_t* out_handle = nullptr) const {
        if (!host_ || host_->struct_size < offsetof(ZModAppHostApi, register_injection_provider) + sizeof(host_->register_injection_provider) ||
            !host_->register_injection_provider || !provider) {
            return err(ZMOD_ERR_UNSUPPORTED, "INJECTION_PROVIDER_UNAVAILABLE");
        }
        auto* raw = provider.release();
        ZModInjectionVTable vt{};
        vt.struct_size = sizeof(vt);
        vt.abi_version = ZMOD_ABI_VERSION;
        vt.user_data = raw;
        vt.before_boot_plan = [](void* ud, ZModBootPlan* plan, const ZModInjectionVTable* next, char* eb, size_t ec) -> ZModStatus {
            return detail::guard_boundary(eb, ec, [&] {
                return static_cast<InjectionProvider*>(ud)->before_boot_plan(*plan, InjectionNext(next));
            });
        };
        vt.apply_module_hiding = [](void* ud, uintptr_t base, ZModStrView path, bool* handled,
                                    const ZModInjectionVTable* next, char* eb, size_t ec) -> ZModStatus {
            return detail::guard_boundary(eb, ec, [&] {
                bool h = handled ? *handled : false;
                auto r = static_cast<InjectionProvider*>(ud)->apply_module_hiding(base, detail::to_sv(path), h, InjectionNext(next));
                if (handled) *handled = h;
                return r;
            });
        };
        vt.load_library = [](void* ud, ZModStrView path, int32_t flags, void** out_h,
                             const ZModInjectionVTable* next, char* eb, size_t ec) -> ZModStatus {
            return detail::guard_boundary(eb, ec, [&] {
                void* h = nullptr;
                auto r = static_cast<InjectionProvider*>(ud)->load_library(detail::to_sv(path), flags, h, InjectionNext(next));
                if (out_h && r.ok()) *out_h = h;
                return r;
            });
        };
        vt.after_boot = [](void* ud, const ZModBootPlan* plan, const ZModInjectionVTable* next, char* eb, size_t ec) -> ZModStatus {
            return detail::guard_boundary(eb, ec, [&] {
                return static_cast<InjectionProvider*>(ud)->after_boot(*plan, InjectionNext(next));
            });
        };
        vt.destroy = [](void* ud) { delete static_cast<InjectionProvider*>(ud); };

        uint64_t handle = 0; char e[256]{};
        const auto st = host_->register_injection_provider(host_->host_cookie, &vt, mode, priority, &handle, e, sizeof(e));
        if (st != ZMOD_OK) { delete raw; return {st, e}; }
        if (out_handle) *out_handle = handle;
        return ok();
    }

    // Phase 4: CoreMod unobfuscated anchor lookup (requires capability "coremod")
    Result get_anchor(std::string_view anchor_name, void*& out_addr) const {
        out_addr = nullptr;
        if (!host_ || host_->struct_size < offsetof(ZModAppHostApi, get_anchor) + sizeof(host_->get_anchor) ||
            !host_->get_anchor) {
            return err(ZMOD_ERR_UNSUPPORTED, "HOST_ANCHOR_API_UNAVAILABLE");
        }
        char eb[256]{};
        const auto st = host_->get_anchor(host_->host_cookie, detail::from_sv(anchor_name), &out_addr, eb, sizeof(eb));
        return {st, eb};
    }

    // Phase 4: Load a secondary .so packaged inside this mod (e.g. custom Frida .so) via sealed memfd
    Result load_mod_so(std::string_view rel_path, void*& out_dl_handle) const {
        out_dl_handle = nullptr;
        if (!host_ || host_->struct_size < offsetof(ZModAppHostApi, load_mod_so) + sizeof(host_->load_mod_so) ||
            !host_->load_mod_so) {
            return err(ZMOD_ERR_UNSUPPORTED, "HOST_LOAD_MOD_SO_UNAVAILABLE");
        }
        char eb[256]{};
        const auto st = host_->load_mod_so(host_->host_cookie, detail::from_sv(rel_path), &out_dl_handle, eb, sizeof(eb));
        return {st, eb};
    }

    // Phase 4: Apply host module hiding to the calling mod's own loaded .so
    Result hide_self_mod() const {
        if (!host_ || host_->struct_size < offsetof(ZModAppHostApi, hide_self_mod) + sizeof(host_->hide_self_mod) ||
            !host_->hide_self_mod) {
            return err(ZMOD_ERR_UNSUPPORTED, "HOST_HIDE_SELF_MOD_UNAVAILABLE");
        }
        char eb[256]{};
        const auto st = host_->hide_self_mod(host_->host_cookie, eb, sizeof(eb));
        return {st, eb};
    }

    Result register_python_provider(std::unique_ptr<PythonProvider> p,
                                    ZModProviderMode mode = ZMOD_PROVIDER_OVERRIDE,
                                    int32_t priority = 0, uint64_t* handle = nullptr) const {
        if (!host_ || host_->struct_size < offsetof(ZModAppHostApi, register_python_provider) + sizeof(host_->register_python_provider))
            return err(ZMOD_ERR_UNSUPPORTED, "PYTHON_PROVIDER_UNAVAILABLE");
        return register_script(std::move(p), host_->register_python_provider, mode, priority, handle);
    }

    Result register_lua_provider(std::unique_ptr<LuaProvider> p,
                                 ZModProviderMode mode = ZMOD_PROVIDER_OVERRIDE,
                                 int32_t priority = 0, uint64_t* handle = nullptr) const {
        if (!host_ || host_->struct_size < offsetof(ZModAppHostApi, register_lua_provider) + sizeof(host_->register_lua_provider))
            return err(ZMOD_ERR_UNSUPPORTED, "LUA_PROVIDER_UNAVAILABLE");
        return register_script(std::move(p), host_->register_lua_provider, mode, priority, handle);
    }

    using ImGuiHandler = std::function<void(ImGuiFrame&)>;
    Result on_imgui(std::string_view id, std::string_view title, ImGuiHandler fn) const {
        if (!host_ || host_->struct_size < offsetof(ZModAppHostApi, register_imgui_callback) + sizeof(host_->register_imgui_callback)
            || !host_->register_imgui_callback) return err(ZMOD_ERR_UNSUPPORTED, "IMGUI_UNAVAILABLE");
        if (!fn || id.empty()) return err(ZMOD_ERR_INVALID_ARG, "INVALID_IMGUI_CALLBACK");
        return register_draw(id, title, std::move(fn), nullptr);
    }

    bool has_menu_api() const noexcept {
        return host_ && host_->struct_size >= offsetof(ZModAppHostApi, register_menu_patch) +
               sizeof(host_->register_menu_patch) && host_->register_menu_patch;
    }
    Result patch_menu(std::string_view page, const MenuStyle& style) const {
        if (!has_menu_api()) return err(ZMOD_ERR_UNSUPPORTED, "MENU_API_UNAVAILABLE");
        ZModMenuPatch patch{sizeof(ZModMenuPatch), ZMOD_ABI_VERSION, detail::from_sv(page),
                            detail::from_sv(style.title_zh), detail::from_sv(style.title_en),
                            style.order.value_or(0), style.order.has_value(), ZMOD_MENU_STYLE};
        char error[256]{};
        auto st = host_->register_menu_patch(host_->host_cookie, &patch, nullptr, error, sizeof(error));
        return {st, error};
    }
    Result on_menu(std::string_view page, MenuSlot slot, ImGuiHandler fn) const {
        if (!has_menu_api()) return err(ZMOD_ERR_UNSUPPORTED, "MENU_API_UNAVAILABLE");
        if (!fn) return err(ZMOD_ERR_INVALID_ARG, "EMPTY_MENU_CALLBACK");
        ZModMenuPatch patch{sizeof(ZModMenuPatch), ZMOD_ABI_VERSION, detail::from_sv(page),
                            {}, {}, 0, false, static_cast<uint32_t>(slot)};
        return register_draw({}, {}, std::move(fn), &patch);
    }

private:
    Result register_draw(std::string_view id, std::string_view title, ImGuiHandler fn,
                         const ZModMenuPatch* patch) const {
        auto owned = std::make_unique<ImGuiHandler>(std::move(fn));
        ZModImGuiCallback cb{};
        cb.struct_size = sizeof(cb);
        cb.abi_version = ZMOD_ABI_VERSION;
        cb.id = detail::from_sv(id);
        cb.title = detail::from_sv(title);
        cb.user_data = owned.get();
        cb.draw = [](void* ud, const ZModImGuiFrame* frame, char* eb, size_t ec) {
            return detail::guard_boundary(eb, ec, [&] {
                ImGuiFrame ui(*frame);
                (*static_cast<ImGuiHandler*>(ud))(ui);
                return ok();
            });
        };
        cb.destroy = [](void* ud) { delete static_cast<ImGuiHandler*>(ud); };
        char error[256]{};
        const auto st = patch
            ? host_->register_menu_patch(host_->host_cookie, patch, &cb, error, sizeof(error))
            : host_->register_imgui_callback(host_->host_cookie, &cb, error, sizeof(error));
        if (st == ZMOD_OK) owned.release();
        return {st, error};
    }

    template<class Provider>
    Result register_script(std::unique_ptr<Provider> provider, ZModRegisterScriptFn reg,
                           ZModProviderMode mode, int32_t priority, uint64_t* handle) const {
        if (!reg) return err(ZMOD_ERR_UNSUPPORTED, "SCRIPT_PROVIDER_UNAVAILABLE");
        if (!provider) return err(ZMOD_ERR_INVALID_ARG, "EMPTY_SCRIPT_PROVIDER");
        ZModScriptVTable vt{};
        vt.struct_size = sizeof(vt);
        vt.abi_version = ZMOD_ABI_VERSION;
        vt.user_data = provider.get();
        vt.destroy = [](void* ud) { delete static_cast<Provider*>(ud); };
        vt.handle = [](void* ud, const ZModScriptRequest* req, const ZModScriptCall* call, char* eb, size_t ec) {
            return detail::guard_boundary(eb, ec, [&]() -> Result {
                auto& p = *static_cast<Provider*>(ud);
                const auto op = detail::to_sv(req->operation);
                const auto input = detail::to_sv(req->input);
                ScriptNext next(call);
                std::string out;
                Result result = pass_through();
                if constexpr (std::is_same_v<Provider, PythonProvider>) {
                    result = p.handle_control(op, input, out, next);
                } else {
                    if (op == "status") result = p.status_json(out, next);
                    else if (op == "execute") result = p.execute(input, out, next);
                    else if (op == "execute_main_thread") result = p.execute_main_thread(input, req->timeout_ms, out, next);
                    else if (op == "reset") result = p.reset(out, next);
                    else if (op == "logs") result = p.logs(req->clear, out, next);
                }
                if (!result.ok()) return result;
                const auto st = call->reply(call->cookie, detail::from_sv(out));
                return st == ZMOD_OK ? ok() : err(st, "INVALID_SCRIPT_RESPONSE");
            });
        };
        char error[256]{};
        uint64_t h = 0;
        const auto st = reg(host_->host_cookie, &vt, mode, priority, &h, error, sizeof(error));
        if (st == ZMOD_OK) {
            provider.release();
            if (handle) *handle = h;
        }
        return {st, error};
    }
    static bool valid_topic(std::string_view topic) {
        return !topic.empty() && topic.size() <= 64 &&
            topic.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-") == std::string_view::npos;
    }
    static std::string service_key(std::string_view name, uint32_t major) {
        return "svc." + std::string(name) + ".v" + std::to_string(major);
    }
    const ZModAppModContext* ctx_ = nullptr;
};

// Base class implemented by App-side C++ mods.
class AppMod {
public:
    virtual ~AppMod() = default;
    virtual Result on_init(AppContext& ctx) = 0;
    virtual void on_ready(AppContext&) {}
    virtual void on_shutdown() {}
};

namespace detail {

template <typename ModType>
ZModStatus app_entry_impl(const ZModAppHostApi* host,
                          const ZModAppModContext* ctx,
                          ZModAppModInstance* out_instance,
                          char* err_buf, size_t err_cap) noexcept {
    if (!host || host->struct_size < offsetof(ZModAppHostApi, host_cookie) + sizeof(host->host_cookie) ||
        host->abi_version != ZMOD_ABI_VERSION || !ctx || ctx->struct_size < sizeof(*ctx) ||
        ctx->abi_version != ZMOD_ABI_VERSION || !out_instance) {
        write_err(err_buf, err_cap, "ZMOD_ABI_MISMATCH");
        return ZMOD_ERR_ABI_MISMATCH;
    }
    struct Holder {
        // Snapshot once, in the final allocation. Captured AppContext values
        // may outlive on_init, including when the host owns temporary strings.
        std::string id, version, host_version, process, config;
        ZModAppModContext ctx_copy{};
        ModType mod;

        void initialize(const ZModAppModContext& source) {
            id = to_sv(source.mod_id);
            version = to_sv(source.mod_version);
            host_version = to_sv(source.host_version);
            process = to_sv(source.process_name);
            config = to_sv(source.config_json);
            ctx_copy = source;
            ctx_copy.struct_size = sizeof(ctx_copy);
            ctx_copy.mod_id = from_sv(id);
            ctx_copy.mod_version = from_sv(version);
            ctx_copy.host_version = from_sv(host_version);
            ctx_copy.process_name = from_sv(process);
            ctx_copy.config_json = from_sv(config);
        }
    };
    Holder* holder = nullptr;
#if defined(__cpp_exceptions)
    try {
        holder = new Holder();
    } catch (...) {
        write_err(err_buf, err_cap, "MOD_ALLOC_FAILED");
        return ZMOD_ERR_FAILED;
    }
#else
    holder = new Holder();
#endif
    out_instance->struct_size = sizeof(ZModAppModInstance);
    out_instance->abi_version = ZMOD_ABI_VERSION;
    out_instance->user_data = holder;
    out_instance->on_init = [](void* ud, const ZModAppHostApi* h, const ZModAppModContext* c,
                               char* eb, size_t ec) -> ZModStatus {
        return guard_boundary(eb, ec, [&] {
            auto* hld = static_cast<Holder*>(ud);
            if (!hld || !c || c->struct_size < sizeof(*c) || c->abi_version != ZMOD_ABI_VERSION ||
                !h || h->abi_version != ZMOD_ABI_VERSION) return err(ZMOD_ERR_ABI_MISMATCH);
            hld->initialize(*c);
            AppContext app_ctx(h, &hld->ctx_copy);
            return hld->mod.on_init(app_ctx);
        });
    };
    out_instance->on_ready = [](void* ud, const ZModAppHostApi* h) {
        auto* hld = static_cast<Holder*>(ud);
#if defined(__cpp_exceptions)
        try {
            AppContext app_ctx(h, &hld->ctx_copy);
            hld->mod.on_ready(app_ctx);
        } catch (...) {}
#else
        AppContext app_ctx(h, &hld->ctx_copy);
        hld->mod.on_ready(app_ctx);
#endif
    };
    out_instance->on_shutdown = [](void* ud) {
        auto* hld = static_cast<Holder*>(ud);
#if defined(__cpp_exceptions)
        try { hld->mod.on_shutdown(); } catch (...) {}
#else
        hld->mod.on_shutdown();
#endif
        delete hld;
    };
    return ZMOD_OK;
}

} // namespace detail

} // namespace zmod

#define ZMOD_REGISTER_APP_MOD(ModClass)                                                     \
    extern "C" ZMOD_EXPORT ZModStatus zmod_app_entry(                                       \
        const ZModAppHostApi* host, const ZModAppModContext* ctx,                           \
        ZModAppModInstance* out_instance, char* err_buf, size_t err_cap) {                  \
        return ::zmod::detail::app_entry_impl<ModClass>(host, ctx, out_instance,            \
                                                        err_buf, err_cap);                  \
    }
