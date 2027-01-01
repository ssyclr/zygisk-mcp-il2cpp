#pragma once

// ZMod Binary Interface (C11 / C++20 compatible).
//
// All cross-DSO communication between Zygisk-il2cpp-mcp (host) and native C++
// mods travels strictly through these POD structs and function-pointer tables.
// Never pass STL types, C++ exceptions, or RTTI across this boundary.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ZMOD_ABI_VERSION 1u

#if defined(__GNUC__) || defined(__clang__)
#define ZMOD_EXPORT __attribute__((visibility("default")))
#else
#define ZMOD_EXPORT
#endif

typedef int32_t ZModStatus;
enum ZModStatusCode {
    ZMOD_OK                 = 0,
    ZMOD_PASS_THROUGH       = 1,   // Delegate to next provider / built-in fallback
    ZMOD_ERR_FAILED         = -1,
    ZMOD_ERR_INVALID_ARG    = -2,
    ZMOD_ERR_UNSUPPORTED    = -3,
    ZMOD_ERR_CANCELLED      = -4,
    ZMOD_ERR_NOT_FOUND      = -5,
    ZMOD_ERR_PERMISSION     = -6,
    ZMOD_ERR_CONFLICT       = -7,
    ZMOD_ERR_BUFFER_SMALL   = -8,
    ZMOD_ERR_ABI_MISMATCH   = -9,
    ZMOD_ERR_DISCONNECTED   = -10,
};

typedef uint32_t ZModProviderMode;
enum ZModProviderModeValue {
    ZMOD_PROVIDER_WRAP     = 0, // Middleware around the override chain
    ZMOD_PROVIDER_OVERRIDE = 1, // Later mods handle first, PASS_THROUGH delegates
};

typedef uint32_t ZModLogLevel;
enum ZModLogLevelValue {
    ZMOD_LOG_DEBUG = 0,
    ZMOD_LOG_INFO  = 1,
    ZMOD_LOG_WARN  = 2,
    ZMOD_LOG_ERROR = 3,
};

typedef uint32_t ZModMemPermFlags;
enum ZModMemPermBits {
    ZMOD_PROT_NONE    = 0u,
    ZMOD_PROT_READ    = 1u << 0,
    ZMOD_PROT_WRITE   = 1u << 1,
    ZMOD_PROT_EXEC    = 1u << 2,
    ZMOD_PROT_PRIVATE = 1u << 3,
    ZMOD_PROT_SHARED  = 1u << 4,
};

typedef struct ZModStrView {
    const char* data;
    size_t      len;
} ZModStrView;

typedef struct ZModMemoryRegion {
    uint32_t    struct_size;
    uint32_t    perms;        // ZModMemPermBits
    uintptr_t   start;
    uintptr_t   end;
    uint64_t    offset;
    uint64_t    inode;
    ZModStrView device;
    ZModStrView path;
} ZModMemoryRegion;

typedef bool (*ZModMemoryRegionEmitFn)(const ZModMemoryRegion* region, void* emit_ctx);

// ============================================================================
// Service Slot 1: Memory I/O Provider (replaces/wraps KittyMemory)
// ============================================================================
typedef struct ZModMemoryVTable ZModMemoryVTable;
struct ZModMemoryVTable {
    uint32_t struct_size;
    uint32_t abi_version;
    void*    user_data;

    // Optional: any NULL function pointer automatically delegates to `next`.
    ZModStatus (*read)(
        void* user_data, uintptr_t address, void* output, size_t size,
        const ZModMemoryVTable* next, char* err_buf, size_t err_cap);

    ZModStatus (*read_parallel)(
        void* user_data, uintptr_t address, void* output, size_t size,
        const ZModMemoryVTable* next, char* err_buf, size_t err_cap);

    ZModStatus (*write)(
        void* user_data, uintptr_t address, const void* input, size_t size,
        const ZModMemoryVTable* next, char* err_buf, size_t err_cap);

    ZModStatus (*patch)(
        void* user_data, uintptr_t address, const void* input, size_t size,
        const ZModMemoryVTable* next, char* err_buf, size_t err_cap);

    ZModStatus (*protect)(
        void* user_data, uintptr_t address, size_t size, uint32_t new_perms,
        uint32_t* old_perms_out,
        const ZModMemoryVTable* next, char* err_buf, size_t err_cap);

    ZModStatus (*read_maps)(
        void* user_data, ZModMemoryRegionEmitFn emit, void* emit_ctx,
        const ZModMemoryVTable* next, char* err_buf, size_t err_cap);

    ZModStatus (*find_pattern)(
        void* user_data, const uint8_t* data, size_t size,
        const uint8_t* bytes, const uint8_t* masks, size_t pattern_len,
        size_t start, size_t alignment, size_t* out_offset,
        const ZModMemoryVTable* next);

    ZModStatus (*status_json)(
        void* user_data, char* out_buf, size_t out_cap, size_t* out_len,
        const ZModMemoryVTable* next);

    void (*destroy)(void* user_data);
};

// ============================================================================
// Service Slot 2: Memory Search & Refine Engine
// ============================================================================
typedef struct ZModSearchHit {
    uintptr_t      address;
    const uint8_t* bytes;
    size_t         byte_len;
    ZModStrView    value_type;
} ZModSearchHit;

typedef bool (*ZModSearchHitEmitFn)(const ZModSearchHit* hit, void* emit_ctx);

typedef struct ZModSearchRequest {
    uint32_t    struct_size;
    uint32_t    abi_version;
    bool        fuzzy;
    bool        is_group;
    bool        ordered_group;
    uint32_t    group_span;
    ZModStrView expression;
    ZModStrView value_type;
    ZModStrView regions_csv;
    uintptr_t   range_start;
    uintptr_t   range_end;
    size_t      alignment;
    size_t      max_results;
    size_t      max_bytes;
    uint64_t    timeout_ms;
} ZModSearchRequest;

typedef struct ZModSearchStats {
    uint32_t struct_size;
    uint64_t scanned_bytes;
    uint64_t read_failures;
    bool     truncated;
    char     stop_reason[64];
    char     read_error[128];
} ZModSearchStats;

typedef struct ZModRefineRequest {
    uint32_t             struct_size;
    uint32_t             abi_version;
    ZModStrView          mode;       // equals, not_equals, greater, less, changed, unchanged, increased, decreased, increased_by, decreased_by
    ZModStrView          value;
    ZModStrView          session_value_type;
    const ZModSearchHit* hits;
    size_t               hit_count;
} ZModRefineRequest;

typedef struct ZModSearchVTable ZModSearchVTable;
struct ZModSearchVTable {
    uint32_t struct_size;
    uint32_t abi_version;
    void*    user_data;

    ZModStatus (*scan)(
        void* user_data,
        const ZModSearchRequest* request,
        ZModSearchHitEmitFn emit_hit, void* emit_ctx,
        ZModSearchStats* out_stats,
        const ZModSearchVTable* next,
        char* err_buf, size_t err_cap);

    ZModStatus (*refine)(
        void* user_data,
        const ZModRefineRequest* request,
        ZModSearchHitEmitFn emit_hit, void* emit_ctx,
        const ZModSearchVTable* next,
        char* err_buf, size_t err_cap);

    void (*destroy)(void* user_data);
};

// ============================================================================
// Service Slot 3: Native Inline Hook Provider (replaces/wraps Dobby)
// ============================================================================
typedef struct ZModHookVTable ZModHookVTable;
struct ZModHookVTable {
    uint32_t struct_size;
    uint32_t abi_version;
    void*    user_data;

    ZModStatus (*hook)(
        void* user_data, void* target, void* replacement, void** out_original,
        const ZModHookVTable* next, char* err_buf, size_t err_cap);

    ZModStatus (*unhook)(
        void* user_data, void* target,
        const ZModHookVTable* next, char* err_buf, size_t err_cap);

    void (*destroy)(void* user_data);
};

// ============================================================================
// Service Slot 4: Custom MCP Tool Provider
// ============================================================================
typedef ZModStatus (*ZModMcpToolHandlerFn)(
    void* user_data,
    ZModStrView args_json,
    char* out_json_buf, size_t out_json_cap, size_t* out_json_len,
    char* err_buf, size_t err_cap);

typedef struct ZModMcpToolDescriptor {
    uint32_t             struct_size;
    uint32_t             abi_version;
    ZModStrView          name;         // e.g. "driver_stats"
    ZModStrView          description;
    ZModStrView          schema_json;  // Optional JSON Schema for arguments
    ZModMcpToolHandlerFn handler;
    void*                user_data;
    void                 (*destroy_user_data)(void*);
} ZModMcpToolDescriptor;

// ============================================================================
// Service Slot 5: Hardware Breakpoint Provider (replaces/wraps perf_event)
// ============================================================================
typedef struct ZModBreakpointVTable ZModBreakpointVTable;
struct ZModBreakpointVTable {
    uint32_t struct_size;
    uint32_t abi_version;
    void*    user_data;

    ZModStatus (*set)(
        void* user_data, uintptr_t address, ZModStrView type, size_t length, ZModStrView owner,
        char* out_buf, size_t out_cap, size_t* out_len,
        const ZModBreakpointVTable* next, char* err_buf, size_t err_cap);

    ZModStatus (*clear)(
        void* user_data, uintptr_t address, ZModStrView owner,
        char* out_buf, size_t out_cap, size_t* out_len,
        const ZModBreakpointVTable* next, char* err_buf, size_t err_cap);

    ZModStatus (*clear_all)(
        void* user_data,
        char* out_buf, size_t out_cap, size_t* out_len,
        const ZModBreakpointVTable* next, char* err_buf, size_t err_cap);

    ZModStatus (*list)(
        void* user_data,
        char* out_buf, size_t out_cap, size_t* out_len,
        const ZModBreakpointVTable* next, char* err_buf, size_t err_cap);

    ZModStatus (*control)(
        void* user_data, uintptr_t address, ZModStrView action,
        char* out_buf, size_t out_cap, size_t* out_len,
        const ZModBreakpointVTable* next, char* err_buf, size_t err_cap);

    ZModStatus (*hits)(
        void* user_data, uintptr_t address_filter, size_t offset, size_t limit,
        bool newest_first, ZModStrView owner, uint64_t after_id,
        char* out_buf, size_t out_cap, size_t* out_len,
        const ZModBreakpointVTable* next, char* err_buf, size_t err_cap);

    ZModStatus (*backtrace)(
        void* user_data, uint64_t hit_id, size_t max_frames,
        char* out_buf, size_t out_cap, size_t* out_len,
        const ZModBreakpointVTable* next, char* err_buf, size_t err_cap);

    ZModStatus (*status_json)(
        void* user_data,
        char* out_buf, size_t out_cap, size_t* out_len,
        const ZModBreakpointVTable* next);

    void (*destroy)(void* user_data);
};

// ============================================================================
// Service Slot 6: Frida Gum / GumJS Provider
// ============================================================================
typedef struct ZModFridaVTable ZModFridaVTable;
struct ZModFridaVTable {
    uint32_t struct_size;
    uint32_t abi_version;
    void*    user_data;

    // Intercepts FRIDA_CONTROL (decoded JSON request).
    ZModStatus (*handle_control)(
        void* user_data, ZModStrView request_json,
        char* out_buf, size_t out_cap, size_t* out_len,
        const ZModFridaVTable* next, char* err_buf, size_t err_cap);

    // Intercepts FRIDA_JS_* commands (command name + decoded JSON payload).
    ZModStatus (*handle_script)(
        void* user_data, ZModStrView command, ZModStrView request_json,
        char* out_buf, size_t out_cap, size_t* out_len,
        const ZModFridaVTable* next, char* err_buf, size_t err_cap);

    ZModStatus (*owns_address)(
        void* user_data, uintptr_t address, bool* out_owned,
        const ZModFridaVTable* next);

    ZModStatus (*status_json)(
        void* user_data, char* out_buf, size_t out_cap, size_t* out_len,
        const ZModFridaVTable* next);

    ZModStatus (*script_status_json)(
        void* user_data, char* out_buf, size_t out_cap, size_t* out_len,
        const ZModFridaVTable* next);

    void (*destroy)(void* user_data);

    // Phase 4 extensions (optional; host checks struct_size for ABI backward compatibility):
    ZModStatus (*ensure_initialized)(
        void* user_data,
        const ZModFridaVTable* next, char* err_buf, size_t err_cap);

    ZModStatus (*unload_all)(
        void* user_data,
        const ZModFridaVTable* next);
};

// ============================================================================
// Service Slot 7: IL2CPP Engine Provider (API resolver + command override)
// ============================================================================
typedef struct ZModIl2CppVTable ZModIl2CppVTable;
struct ZModIl2CppVTable {
    uint32_t struct_size;
    uint32_t abi_version;
    void*    user_data;

    // Custom API symbol resolver for stripped/obfuscated/encrypted Unity runtimes.
    // Return ZMOD_OK with *out_address != 0 to override; ZMOD_PASS_THROUGH for default.
    ZModStatus (*resolve_api)(
        void* user_data, ZModStrView api_name, ZModStrView library_path, uintptr_t library_base,
        uintptr_t* out_address, const ZModIl2CppVTable* next);

    // Intercepts/overrides any IL2CPP_* runtime command.
    ZModStatus (*handle_command)(
        void* user_data, ZModStrView command, ZModStrView raw_args,
        char* out_buf, size_t out_cap, size_t* out_len,
        const ZModIl2CppVTable* next, char* err_buf, size_t err_cap);

    void (*destroy)(void* user_data);
};

// ============================================================================
// Service Slot 8: Unreal Engine Provider (discovery/reflection/control)
// ============================================================================
typedef struct ZModUnrealVTable ZModUnrealVTable;
struct ZModUnrealVTable {
    uint32_t struct_size;
    uint32_t abi_version;
    void*    user_data;

    // Intercepts/overrides UNREAL_CONTROL (decoded JSON request: discover/configure/search/inspect/edit/invoke/render).
    ZModStatus (*handle_control)(
        void* user_data, ZModStrView request_json,
        char* out_buf, size_t out_cap, size_t* out_len,
        const ZModUnrealVTable* next, char* err_buf, size_t err_cap);

    void (*destroy)(void* user_data);
};

// ============================================================================
// Service Slot 9: Universal Runtime Command Interceptor (All Subsystems)
// ============================================================================
typedef struct ZModCommandVTable ZModCommandVTable;
struct ZModCommandVTable {
    uint32_t struct_size;
    uint32_t abi_version;
    void*    user_data;

    // Intercepts ANY RuntimeBridge command (MEMORY_*, IL2CPP_*, UNREAL_*, FRIDA_*,
    // BREAKPOINT_*, DOBBY_*, LUA_*, ASM_*, DECOMP_*, RENDER_*, OVERLAY_*, CAPABILITIES, ...).
    ZModStatus (*handle)(
        void* user_data, ZModStrView command, ZModStrView raw_args,
        char* out_buf, size_t out_cap, size_t* out_len,
        const ZModCommandVTable* next, char* err_buf, size_t err_cap);

    void (*destroy)(void* user_data);
};

// ============================================================================
// Service Slot 10: Injection & Bootstrap Provider (Phase 4)
// ============================================================================
typedef struct ZModBootPlan {
    uint32_t struct_size;
    uint32_t abi_version;
    uint32_t delay_ms;           // Startup delay before initializing subsystems
    int32_t  command_port;       // Command socket port
    bool     run_module_hiding;  // Execute ModuleHiding::ApplyOnce()
    bool     run_native_bridge;  // Attempt NativeBridgeLoad() on x86/x86_64
    bool     start_cmd_server;   // Start cmd_server_start()
    bool     start_overlay;      // Start ImGui Overlay::Start()
    bool     start_python;       // Start PythonBridge::Start()
    bool     start_decompiler;   // Initialize Ghidra worker
    bool     show_startup_toast; // Display startup toast
    bool     abort_injection;    // Set true to abort remaining startup cleanly
} ZModBootPlan;

typedef struct ZModInjectionVTable ZModInjectionVTable;
struct ZModInjectionVTable {
    uint32_t struct_size;
    uint32_t abi_version;
    void*    user_data;

    // Modify or override the host startup plan before delay / subsystems boot.
    ZModStatus (*before_boot_plan)(
        void* user_data, ZModBootPlan* plan,
        const ZModInjectionVTable* next, char* err_buf, size_t err_cap);

    // Wrap or replace ModuleHiding::ApplyOnce(). Set *out_handled = true and
    // return ZMOD_OK to skip the host's built-in hiding pass.
    ZModStatus (*apply_module_hiding)(
        void* user_data, uintptr_t self_base, ZModStrView self_path,
        bool* out_handled,
        const ZModInjectionVTable* next, char* err_buf, size_t err_cap);

    // Wrap or replace library loading (e.g., custom dlopen / memfd / linker loader).
    ZModStatus (*load_library)(
        void* user_data, ZModStrView path, int32_t flags, void** out_handle,
        const ZModInjectionVTable* next, char* err_buf, size_t err_cap);

    // Invoked after core subsystems finish booting according to `plan`.
    ZModStatus (*after_boot)(
        void* user_data, const ZModBootPlan* plan,
        const ZModInjectionVTable* next, char* err_buf, size_t err_cap);

    void (*destroy)(void* user_data);
};
// ============================================================================
typedef struct ZModWeaveEvent {
    uint32_t    struct_size;
    uint32_t    abi_version;
    ZModStrView point_name;
    bool        cancelled;
    ZModStrView payload_json;  // Input JSON (optional)
    char*       override_buf;  // Optional writable response buffer
    size_t      override_cap;
    size_t*     override_len;
    uintptr_t   arg0;
    uintptr_t   arg1;
    uintptr_t   arg2;
    // Valid only for synchronous Mod events. The host copies both values.
    void*       event_cookie;
    ZModStatus (*set_json)(void*, bool response, ZModStrView json);
    ZModStrView sender;
    ZModStrView response_json;
} ZModWeaveEvent;

typedef ZModStatus (*ZModWeaveCallbackFn)(void* user_data, ZModWeaveEvent* event);

// ============================================================================
// Dual-Side Root Channel (App <-> Root Mod RPC + Zero-Copy memfd Shared Memory)
// ============================================================================
typedef struct ZModRootChannel ZModRootChannel;

typedef struct ZModRootChannelVTable {
    uint32_t struct_size;
    uint32_t abi_version;

    void*  (*shm_ptr)(ZModRootChannel* ch);
    size_t (*shm_size)(ZModRootChannel* ch);

    // Sends opcode + optional small inline request + optional shm_in_len bytes
    // already placed at shm_ptr()[0..shm_in_len). Root side writes response
    // bytes into resp_buf and/or shm_ptr()[0..*out_shm_len).
    ZModStatus (*call)(
        ZModRootChannel* ch,
        uint32_t opcode,
        const void* req_data, size_t req_len,
        size_t shm_in_len,
        void* resp_buf, size_t resp_cap, size_t* out_resp_len,
        size_t* out_shm_len,
        char* err_buf, size_t err_cap);

    void (*close)(ZModRootChannel* ch);
} ZModRootChannelVTable;

// ============================================================================
// App-Side Host API & Mod Entry Contract
// ============================================================================
typedef struct ZModAppModContext {
    uint32_t    struct_size;
    uint32_t    abi_version;
    ZModStrView mod_id;
    ZModStrView mod_version;
    ZModStrView host_version;
    ZModStrView process_name;
    ZModStrView config_json;
    int32_t     target_pid;
    int32_t     target_uid;
} ZModAppModContext;

// Script providers are synchronous. Request, next and returned views are borrowed
// for the duration of one callback. next() memoizes its result for this request.
typedef struct ZModScriptRequest {
    uint32_t struct_size, abi_version;
    ZModStrView operation, input;
    int32_t timeout_ms;
    bool clear;
} ZModScriptRequest;

typedef struct ZModScriptCall {
    void* cookie;
    ZModStatus (*next)(void* cookie, ZModStrView* body, ZModStrView* error);
    ZModStatus (*reply)(void* cookie, ZModStrView body);
} ZModScriptCall;

typedef struct ZModScriptVTable {
    uint32_t struct_size, abi_version;
    void* user_data;
    ZModStatus (*handle)(void*, const ZModScriptRequest*, const ZModScriptCall*, char*, size_t);
    void (*destroy)(void*);
} ZModScriptVTable;

typedef ZModStatus (*ZModRegisterScriptFn)(void*, const ZModScriptVTable*, ZModProviderMode,
                                          int32_t, uint64_t*, char*, size_t);

// The host owns the Dear ImGui context and balances Begin/End. Coordinates
// are screen pixels, colors are IM_COL32 (0xAABBGGRR). No STL crosses the ABI.
typedef struct ZModImGuiFrame {
    uint32_t struct_size, abi_version;
    uint64_t frame_index;
    float width, height, delta_time;
    void (*text)(ZModStrView);
    void (*same_line)(void);
    void (*separator)(void);
    bool (*button)(ZModStrView);
    bool (*checkbox)(ZModStrView, bool*);
    bool (*slider_float)(ZModStrView, float*, float, float);
    void (*progress)(float);
    void (*line)(float, float, float, float, uint32_t, float);
    void (*rect_filled)(float, float, float, float, uint32_t, float);
    void (*circle_filled)(float, float, float, uint32_t);
    void (*draw_text)(float, float, uint32_t, ZModStrView);
    // Optional, scoped to the current focused panel. Never queries global input.
    bool (*shortcut_pressed)(ZModStrView chord);
} ZModImGuiFrame;

typedef struct ZModImGuiCallback {
    uint32_t struct_size, abi_version;
    ZModStrView id, title; // Empty title selects draw-list-only mode.
    void* user_data;
    ZModStatus (*draw)(void*, const ZModImGuiFrame*, char*, size_t);
    void (*destroy)(void*);
} ZModImGuiCallback;

// Optional native workbench extension. All strings are copied during registration.
// A metadata patch has no callback. A drawing slot owns its callback on success.
enum { ZMOD_MENU_STYLE = 0, ZMOD_MENU_BEFORE = 1, ZMOD_MENU_BODY = 2, ZMOD_MENU_AFTER = 3 };
typedef struct ZModMenuPatch {
    uint32_t struct_size, abi_version;
    ZModStrView page, title_zh, title_en;
    int32_t order;
    bool has_order;
    uint32_t slot;
} ZModMenuPatch;

typedef enum ZModExtensionOp {
    ZMOD_REGISTRY_DEFINE = 1, ZMOD_REGISTRY_PUT, ZMOD_REGISTRY_GET, ZMOD_REGISTRY_LIST,
    ZMOD_REGISTRY_ERASE, ZMOD_DISPATCH_EVENT, ZMOD_API_CALL, ZMOD_API_LIST,
    ZMOD_RESOURCE_READ, ZMOD_RESOURCE_LIST
} ZModExtensionOp;

// Optional App services. All views, reply sinks and continuations are borrowed
// for this call only. Input/output views may contain embedded NUL bytes.
typedef uint32_t ZModServiceKind;
enum ZModServiceKinds {
    ZMOD_SVC_METADATA = 1, ZMOD_SVC_LAYOUT, ZMOD_SVC_TYPE, ZMOD_SVC_SERIALIZATION,
    ZMOD_SVC_FILESYSTEM, ZMOD_SVC_STORAGE, ZMOD_SVC_RENDERER, ZMOD_SVC_LANGUAGE,
    ZMOD_SVC_TASK, ZMOD_SVC_INPUT
};
typedef uint32_t ZModServiceOp;
enum ZModServiceOps {
    ZMOD_META_PARSE = 1, ZMOD_LAYOUT_DESCRIBE, ZMOD_TYPE_DESCRIBE,
    ZMOD_SERIALIZE, ZMOD_DESERIALIZE, ZMOD_FILE_READ, ZMOD_FILE_WRITE,
    ZMOD_FILE_REMOVE, ZMOD_FILE_LIST, ZMOD_STORE_GET, ZMOD_STORE_PUT,
    ZMOD_STORE_ERASE, ZMOD_STORE_KEYS, ZMOD_RENDER_COMPONENT, ZMOD_TRANSLATE,
    ZMOD_TASK_RUN, ZMOD_INPUT_ACTION, ZMOD_INPUT_SHORTCUT
};
typedef struct ZModServiceRequest {
    uint32_t struct_size, abi_version;
    ZModServiceKind kind;
    ZModServiceOp operation;
    ZModStrView caller, key, input;
    const ZModImGuiFrame* frame; // Non-null only in a renderer callback
} ZModServiceRequest;

typedef ZModScriptCall ZModServiceCall;
typedef struct ZModServiceVTable {
    uint32_t struct_size, abi_version;
    void* user_data;
    ZModStatus (*handle)(void*, const ZModServiceRequest*, const ZModServiceCall*, char*, size_t);
    void (*destroy)(void*);
} ZModServiceVTable;
typedef ZModStatus (*ZModServiceReply)(void*, ZModStrView);

typedef struct ZModAppHostApi {
    uint32_t struct_size;
    uint32_t abi_version;
    void*    host_cookie; // Opaque per-mod registration context owned by ModHost

    void (*log)(void* host_cookie, ZModLogLevel level, const char* message);

    ZModStatus (*register_memory_provider)(
        void* host_cookie,
        const ZModMemoryVTable* vtable,
        ZModProviderMode mode,
        int32_t priority,
        uint64_t* out_handle,
        char* err_buf, size_t err_cap);

    ZModStatus (*unregister_memory_provider)(void* host_cookie, uint64_t handle);

    ZModStatus (*register_search_provider)(
        void* host_cookie,
        const ZModSearchVTable* vtable,
        ZModProviderMode mode,
        int32_t priority,
        uint64_t* out_handle,
        char* err_buf, size_t err_cap);

    ZModStatus (*unregister_search_provider)(void* host_cookie, uint64_t handle);

    ZModStatus (*register_weave_callback)(
        void* host_cookie,
        ZModStrView point_name,
        int32_t priority,
        ZModWeaveCallbackFn callback,
        void* user_data,
        void (*destroy_user_data)(void*),
        uint64_t* out_handle,
        char* err_buf, size_t err_cap);

    ZModStatus (*unregister_weave_callback)(void* host_cookie, uint64_t handle);

    // Opens a zero-copy shared-memory + RPC channel to this mod's root.so.
    ZModStatus (*open_root_channel)(
        void* host_cookie,
        size_t requested_shm_bytes,
        ZModRootChannel** out_channel,
        const ZModRootChannelVTable** out_vtable,
        char* err_buf, size_t err_cap);

    // Direct access to the host's built-in fallback memory vtable (KittyMemory).
    const ZModMemoryVTable* (*builtin_memory)(void* host_cookie);

    // Service Slot 3: Hook Provider (capability: "hook.override" / "hook.wrap").
    ZModStatus (*register_hook_provider)(
        void* host_cookie,
        const ZModHookVTable* vtable,
        ZModProviderMode mode,
        int32_t priority,
        uint64_t* out_handle,
        char* err_buf, size_t err_cap);

    ZModStatus (*unregister_hook_provider)(void* host_cookie, uint64_t handle);

    // Service Slot 4: Custom MCP Tool (capability: "mcp.tools").
    ZModStatus (*register_mcp_tool)(
        void* host_cookie,
        const ZModMcpToolDescriptor* desc,
        uint64_t* out_handle,
        char* err_buf, size_t err_cap);

    ZModStatus (*unregister_mcp_tool)(void* host_cookie, uint64_t handle);

    // Service Slot 5: Declarative Overlay UI/Primitives (capability: "overlay.ui").
    // Dispatches OVERLAY_PANEL_SET / OVERLAY_WIDGET_SET / RENDER_PRIMITIVE_SET /
    // OVERLAY_PANEL_REMOVE / etc. with raw JSON descriptor (auto-encoded by host).
    ZModStatus (*overlay_command)(
        void* host_cookie,
        ZModStrView command,
        ZModStrView descriptor_json,
        char* out_buf, size_t out_cap, size_t* out_len,
        char* err_buf, size_t err_cap);

    // Service Slot 6: Hardware Breakpoint Provider (capability: "breakpoint.override" / "breakpoint.wrap").
    ZModStatus (*register_breakpoint_provider)(
        void* host_cookie,
        const ZModBreakpointVTable* vtable,
        ZModProviderMode mode,
        int32_t priority,
        uint64_t* out_handle,
        char* err_buf, size_t err_cap);
    ZModStatus (*unregister_breakpoint_provider)(void* host_cookie, uint64_t handle);

    // Service Slot 7: Frida Gum / GumJS Provider (capability: "frida.override" / "frida.wrap").
    ZModStatus (*register_frida_provider)(
        void* host_cookie,
        const ZModFridaVTable* vtable,
        ZModProviderMode mode,
        int32_t priority,
        uint64_t* out_handle,
        char* err_buf, size_t err_cap);
    ZModStatus (*unregister_frida_provider)(void* host_cookie, uint64_t handle);

    // Service Slot 8: IL2CPP Provider (capability: "il2cpp.override" / "il2cpp.wrap").
    ZModStatus (*register_il2cpp_provider)(
        void* host_cookie,
        const ZModIl2CppVTable* vtable,
        ZModProviderMode mode,
        int32_t priority,
        uint64_t* out_handle,
        char* err_buf, size_t err_cap);
    ZModStatus (*unregister_il2cpp_provider)(void* host_cookie, uint64_t handle);

    // Service Slot 9: Unreal Engine Provider (capability: "unreal.override" / "unreal.wrap").
    ZModStatus (*register_unreal_provider)(
        void* host_cookie,
        const ZModUnrealVTable* vtable,
        ZModProviderMode mode,
        int32_t priority,
        uint64_t* out_handle,
        char* err_buf, size_t err_cap);
    ZModStatus (*unregister_unreal_provider)(void* host_cookie, uint64_t handle);

    // Service Slot 10: Universal Command Interceptor (capability: "command.intercept" / "command.override").
    ZModStatus (*register_command_interceptor)(
        void* host_cookie,
        const ZModCommandVTable* vtable,
        ZModProviderMode mode,
        int32_t priority,
        uint64_t* out_handle,
        char* err_buf, size_t err_cap);
    ZModStatus (*unregister_command_interceptor)(void* host_cookie, uint64_t handle);

    // Host Utilities: execute any built-in runtime command, inline-hook game functions,
    // and resolve exported/internal symbols in loaded libraries via xdl.
    ZModStatus (*execute_command)(
        void* host_cookie,
        ZModStrView command,
        ZModStrView raw_args,
        char* out_buf, size_t out_cap, size_t* out_len,
        char* err_buf, size_t err_cap);

    ZModStatus (*inline_hook)(
        void* host_cookie,
        void* target,
        void* replacement,
        void** out_original,
        char* err_buf, size_t err_cap);

    ZModStatus (*inline_unhook)(
        void* host_cookie,
        void* target,
        char* err_buf, size_t err_cap);

    ZModStatus (*resolve_symbol)(
        void* host_cookie,
        ZModStrView library_name,
        ZModStrView symbol_name,
        uintptr_t* out_address,
        char* err_buf, size_t err_cap);

    // Phase 4 extensions (appended to preserve ABI v1 layout for older mods):

    // Service Slot 11: Injection & Bootstrap Provider (capability: "injection.override" / "injection.wrap").
    ZModStatus (*register_injection_provider)(
        void* host_cookie,
        const ZModInjectionVTable* vtable,
        ZModProviderMode mode,
        int32_t priority,
        uint64_t* out_handle,
        char* err_buf, size_t err_cap);
    ZModStatus (*unregister_injection_provider)(void* host_cookie, uint64_t handle);

    // CoreMod escape hatch: resolves an unobfuscated host anchor function by name
    // (requires capability: "coremod").
    ZModStatus (*get_anchor)(
        void* host_cookie,
        ZModStrView anchor_name,
        void** out_address,
        char* err_buf, size_t err_cap);

    // Loads a secondary .so packaged inside this mod's directory (e.g. a custom
    // modified Frida backend .so) via Root Broker + sealed memfd + android_dlopen_ext.
    ZModStatus (*load_mod_so)(
        void* host_cookie,
        ZModStrView rel_path,
        void** out_dl_handle,
        char* err_buf, size_t err_cap);

    // Applies host ModuleHiding (solist unlink + ELF header erase) to the calling
    // mod's own loaded shared object (requires "injection.override", "injection.wrap", or "coremod").
    ZModStatus (*hide_self_mod)(
        void* host_cookie,
        char* err_buf, size_t err_cap);
    // Optional extensions. Check struct_size before accessing either member.
    ZModStatus (*publish_message)(void* host_cookie, ZModStrView topic, ZModStrView json);
    ZModStatus (*data_directory)(void* host_cookie, char* out, size_t capacity, size_t* length);
    ZModRegisterScriptFn register_python_provider;
    ZModRegisterScriptFn register_lua_provider;
    ZModStatus (*register_imgui_callback)(void*, const ZModImGuiCallback*, char*, size_t);
    ZModStatus (*extension)(void*, ZModExtensionOp, ZModStrView collection, ZModStrView key,
                            ZModStrView input, char* out, size_t capacity, size_t* length, char*, size_t);
    ZModStatus (*export_api)(void*, ZModStrView name, uint32_t major,
                             const ZModMcpToolDescriptor* method, bool web_visible, char*, size_t);
    ZModStatus (*register_provider)(void*, ZModServiceKind, const ZModServiceVTable*,
                                    ZModProviderMode, int32_t, uint64_t*, char*, size_t);
    ZModStatus (*remove_provider)(void*, uint64_t);
    ZModStatus (*invoke_provider)(void*, ZModServiceOp, ZModStrView key, ZModStrView input,
                                  ZModServiceReply, void* sink, char*, size_t);
    ZModStatus (*schedule_task)(void*, ZModStrView name, ZModStrView json, uint32_t delay_ms,
                               uint64_t* task_id, char*, size_t);
    ZModStatus (*cancel_task)(void*, uint64_t task_id);
    ZModStatus (*register_menu_patch)(void*, const ZModMenuPatch*, const ZModImGuiCallback*, char*, size_t);
} ZModAppHostApi;

typedef struct ZModAppModInstance {
    uint32_t struct_size;
    uint32_t abi_version;
    void*    user_data;

    // Called during early startup (before cmd_server / Overlay / IL2CPP).
    ZModStatus (*on_init)(void* user_data, const ZModAppHostApi* host,
                          const ZModAppModContext* ctx,
                          char* err_buf, size_t err_cap);

    // Called when all mods have finished on_init and core subsystems are live.
    void (*on_ready)(void* user_data, const ZModAppHostApi* host);

    // Called on unload / shutdown. Must release all resources.
    void (*on_shutdown)(void* user_data);
} ZModAppModInstance;

typedef ZModStatus (*ZModAppEntryFn)(
    const ZModAppHostApi* host,
    const ZModAppModContext* ctx,
    ZModAppModInstance* out_instance,
    char* err_buf, size_t err_cap);

// ============================================================================
// Root-Side Host API & Mod Entry Contract (runs inside Root Companion/Broker)
// ============================================================================
typedef struct ZModRootModContext {
    uint32_t    struct_size;
    uint32_t    abi_version;
    ZModStrView mod_id;
    ZModStrView mod_version;
    ZModStrView host_version;
    ZModStrView process_name;
    ZModStrView config_json;
    int32_t     target_pid;
    int32_t     target_uid;
} ZModRootModContext;

typedef struct ZModRootHostApi {
    uint32_t struct_size;
    uint32_t abi_version;
    void*    host_cookie;

    void (*log)(void* host_cookie, ZModLogLevel level, const char* message);
} ZModRootHostApi;

typedef struct ZModRootCallArgs {
    uint32_t    struct_size;
    uint32_t    opcode;
    const void* req_data;
    size_t      req_len;
    void*       shm_ptr;
    size_t      shm_size;
    size_t      shm_in_len;
    void*       resp_buf;
    size_t      resp_cap;
    size_t*     out_resp_len;
    size_t*     out_shm_len;
} ZModRootCallArgs;

typedef struct ZModCompanionDecision {
    uint32_t struct_size;
    uint32_t abi_version;
    bool     enable_inject;        // Override target selection (inject or skip)
    bool     overlay_enabled;      // Override ImGui overlay toggle
    bool     defer_module_hiding;  // Defer host ModuleHiding until App ZMods initialize
    uint32_t delay_seconds;        // Override startup injection delay
    uint32_t command_port;         // Override command socket port
} ZModCompanionDecision;

typedef struct ZModRootModInstance {
    uint32_t struct_size;
    uint32_t abi_version;
    void*    user_data;

    ZModStatus (*on_attach_target)(
        void* user_data,
        const ZModRootHostApi* host,
        const ZModRootModContext* ctx,
        char* err_buf, size_t err_cap);

    ZModStatus (*on_channel_call)(
        void* user_data,
        const ZModRootCallArgs* args,
        char* err_buf, size_t err_cap);

    void (*on_detach_target)(void* user_data);

    // Phase 4 extension (optional; requires capability "bootstrap.root"):
    // Called inside Zygisk Root Companion during preAppSpecialize BEFORE target
    // injection begins, allowing mods to override target selection, delay, port,
    // overlay toggle, and deferred hiding.
    ZModStatus (*on_companion_decide)(
        void* user_data,
        const ZModRootHostApi* host,
        ZModStrView process_name,
        int32_t pid,
        int32_t uid,
        ZModCompanionDecision* decision,
        char* err_buf, size_t err_cap);
} ZModRootModInstance;

typedef ZModStatus (*ZModRootEntryFn)(
    const ZModRootHostApi* host,
    const ZModRootModContext* ctx,
    ZModRootModInstance* out_instance,
    char* err_buf, size_t err_cap);

// Standard exported symbol names resolved by ModHost / ModRootHost.
#define ZMOD_APP_ENTRY_SYMBOL  "zmod_app_entry"
#define ZMOD_ROOT_ENTRY_SYMBOL "zmod_root_entry"

#ifdef __cplusplus
}
#endif
