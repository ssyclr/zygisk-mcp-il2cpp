// Included by sdk.hpp inside namespace zmod. All callbacks are synchronous.
// A scheduled task invokes the same TaskProvider::run on the host worker.
class ProviderNext {
    const ZModServiceCall* call_;
    std::string_view caller_;
public:
    ProviderNext(const ZModServiceCall* call, ZModStrView caller)
        : call_(call), caller_(detail::to_sv(caller)) {}
    std::string_view caller() const { return caller_; }
    Result call(std::string& out) const { return ScriptNext(call_).call(out); }
    Result call() const { std::string unused; return call(unused); }
};

template<ZModServiceKind Kind>
class ServiceProvider {
public:
    static constexpr ZModServiceKind kind = Kind;
    using Next = ProviderNext;
    virtual ~ServiceProvider() = default;
    virtual Result invoke(const ZModServiceRequest&, std::string&, const Next&) = 0;
};

class MetadataProvider : public ServiceProvider<ZMOD_SVC_METADATA> {
public:
    virtual Result parse(std::string_view, std::string_view, std::string&, const Next&) {
        return pass_through();
    }
    Result invoke(const ZModServiceRequest& r, std::string& out, const Next& next) final {
        switch (r.operation) {
            case ZMOD_META_PARSE: return parse(detail::to_sv(r.key), detail::to_sv(r.input), out, next);
            default: return pass_through();
        }
    }
};

class RuntimeLayoutProvider : public ServiceProvider<ZMOD_SVC_LAYOUT> {
public:
    virtual Result describe(std::string_view, std::string_view, std::string&, const Next&) {
        return pass_through();
    }
    Result invoke(const ZModServiceRequest& r, std::string& out, const Next& next) final {
        switch (r.operation) {
            case ZMOD_LAYOUT_DESCRIBE: return describe(detail::to_sv(r.key), detail::to_sv(r.input), out, next);
            default: return pass_through();
        }
    }
};

class TypeProvider : public ServiceProvider<ZMOD_SVC_TYPE> {
public:
    virtual Result describe(std::string_view, std::string&, const Next&) {
        return pass_through();
    }
    Result invoke(const ZModServiceRequest& r, std::string& out, const Next& next) final {
        switch (r.operation) {
            case ZMOD_TYPE_DESCRIBE: return describe(detail::to_sv(r.key), out, next);
            default: return pass_through();
        }
    }
};

class SerializationProvider : public ServiceProvider<ZMOD_SVC_SERIALIZATION> {
public:
    virtual Result encode(std::string_view, std::string_view, std::string&, const Next&) {
        return pass_through();
    }
    virtual Result decode(std::string_view, std::string_view, std::string&, const Next&) {
        return pass_through();
    }
    Result invoke(const ZModServiceRequest& r, std::string& out, const Next& next) final {
        switch (r.operation) {
            case ZMOD_SERIALIZE: return encode(detail::to_sv(r.key), detail::to_sv(r.input), out, next);
            case ZMOD_DESERIALIZE: return decode(detail::to_sv(r.key), detail::to_sv(r.input), out, next);
            default: return pass_through();
        }
    }
};

class FileSystemProvider : public ServiceProvider<ZMOD_SVC_FILESYSTEM> {
public:
    virtual Result read(std::string_view, std::string&, const Next&) {
        return pass_through();
    }
    virtual Result write(std::string_view, std::string_view, const Next&) {
        return pass_through();
    }
    virtual Result remove(std::string_view, const Next&) {
        return pass_through();
    }
    virtual Result list(std::string_view, std::string&, const Next&) {
        return pass_through();
    }
    Result invoke(const ZModServiceRequest& r, std::string& out, const Next& next) final {
        switch (r.operation) {
            case ZMOD_FILE_READ: return read(detail::to_sv(r.key), out, next);
            case ZMOD_FILE_WRITE: return write(detail::to_sv(r.key), detail::to_sv(r.input), next);
            case ZMOD_FILE_REMOVE: return remove(detail::to_sv(r.key), next);
            case ZMOD_FILE_LIST: return list(detail::to_sv(r.key), out, next);
            default: return pass_through();
        }
    }
};

class StorageProvider : public ServiceProvider<ZMOD_SVC_STORAGE> {
public:
    virtual Result get(std::string_view, std::string&, const Next&) {
        return pass_through();
    }
    virtual Result put(std::string_view, std::string_view, const Next&) {
        return pass_through();
    }
    virtual Result erase(std::string_view, const Next&) {
        return pass_through();
    }
    virtual Result keys(std::string&, const Next&) {
        return pass_through();
    }
    Result invoke(const ZModServiceRequest& r, std::string& out, const Next& next) final {
        switch (r.operation) {
            case ZMOD_STORE_GET: return get(detail::to_sv(r.key), out, next);
            case ZMOD_STORE_PUT: return put(detail::to_sv(r.key), detail::to_sv(r.input), next);
            case ZMOD_STORE_ERASE: return erase(detail::to_sv(r.key), next);
            case ZMOD_STORE_KEYS: return keys(out, next);
            default: return pass_through();
        }
    }
};

class RendererProvider : public ServiceProvider<ZMOD_SVC_RENDERER> {
public:
    virtual Result draw(std::string_view, std::string_view, ImGuiFrame&, const Next&) {
        return pass_through();
    }
    Result invoke(const ZModServiceRequest& r, std::string&, const Next& next) final {
        if (!r.frame || r.frame->abi_version != ZMOD_ABI_VERSION ||
            r.frame->struct_size < offsetof(ZModImGuiFrame, shortcut_pressed)) return err(ZMOD_ERR_UNSUPPORTED);
        ImGuiFrame ui(*r.frame);
        switch (r.operation) {
            case ZMOD_RENDER_COMPONENT: return draw(detail::to_sv(r.key), detail::to_sv(r.input), ui, next);
            default: return pass_through();
        }
    }
};

class LanguageProvider : public ServiceProvider<ZMOD_SVC_LANGUAGE> {
public:
    virtual Result translate(std::string_view, std::string_view, std::string&, const Next&) {
        return pass_through();
    }
    Result invoke(const ZModServiceRequest& r, std::string& out, const Next& next) final {
        switch (r.operation) {
            case ZMOD_TRANSLATE: return translate(detail::to_sv(r.key), detail::to_sv(r.input), out, next);
            default: return pass_through();
        }
    }
};

class TaskProvider : public ServiceProvider<ZMOD_SVC_TASK> {
public:
    virtual Result run(std::string_view, std::string_view, std::string&, const Next&) {
        return pass_through();
    }
    Result invoke(const ZModServiceRequest& r, std::string& out, const Next& next) final {
        switch (r.operation) {
            case ZMOD_TASK_RUN: return run(detail::to_sv(r.key), detail::to_sv(r.input), out, next);
            default: return pass_through();
        }
    }
};

class InputProvider : public ServiceProvider<ZMOD_SVC_INPUT> {
public:
    virtual Result action(std::string_view, std::string_view, std::string&, const Next&) {
        return pass_through();
    }
    virtual Result shortcut(std::string_view, std::string_view, std::string&, const Next&) {
        return pass_through();
    }
    Result invoke(const ZModServiceRequest& r, std::string& out, const Next& next) final {
        switch (r.operation) {
            case ZMOD_INPUT_ACTION: return action(detail::to_sv(r.key), detail::to_sv(r.input), out, next);
            case ZMOD_INPUT_SHORTCUT: return shortcut(detail::to_sv(r.key), detail::to_sv(r.input), out, next);
            default: return pass_through();
        }
    }
};

class ProviderContext {
protected:
    const ZModAppHostApi* host_;
    explicit ProviderContext(const ZModAppHostApi* host) : host_(host) {}
private:
    bool available(size_t end) const noexcept {
        return host_ && host_->struct_size >= end && host_->abi_version == ZMOD_ABI_VERSION;
    }
    template<typename T>
    Result add(std::unique_ptr<T> provider, ZModProviderMode mode, int32_t priority, uint64_t* handle) const {
        if (handle) *handle = 0;
        if (!available(offsetof(ZModAppHostApi, register_provider)+sizeof(host_->register_provider)) ||
            !host_->register_provider) return err(ZMOD_ERR_UNSUPPORTED,"PROVIDERS_UNAVAILABLE");
        if (!provider) return err(ZMOD_ERR_INVALID_ARG,"EMPTY_PROVIDER");
        ZModServiceVTable vt{};
        vt.struct_size = sizeof(vt);
        vt.abi_version = ZMOD_ABI_VERSION;
        vt.user_data = provider.get();
        vt.destroy = [](void* ud){ delete static_cast<T*>(ud); };
        vt.handle = [](void* ud, const ZModServiceRequest* r, const ZModServiceCall* call, char* eb, size_t ec) {
            return detail::guard_boundary(eb,ec,[&]() -> Result {
                if (!r || r->struct_size < sizeof(*r) || r->kind != T::kind || r->abi_version != ZMOD_ABI_VERSION ||
                    !call || !call->next || !call->reply) return err(ZMOD_ERR_ABI_MISMATCH);
                std::string out;
                auto result = static_cast<T*>(ud)->invoke(*r,out,ProviderNext(call,r->caller));
                if (!result) return result;
                auto st = call->reply(call->cookie, detail::from_sv(out));
                return st == ZMOD_OK ? ok() : err(st,"INVALID_PROVIDER_REPLY");
            });
        };
        char message[256]{};
        uint64_t id = 0;
        auto st = host_->register_provider(host_->host_cookie,T::kind,&vt,mode,priority,&id,message,sizeof(message));
        if (st == ZMOD_OK) {
            provider.release();
            if (handle) *handle = id;
        }
        return {st,message};
    }
    Result invoke(ZModServiceOp op, std::string_view key, std::string_view input, std::string* out) const {
        if (!available(offsetof(ZModAppHostApi, invoke_provider)+sizeof(host_->invoke_provider)) ||
            !host_->invoke_provider) {
            if (out) out->clear();
            return err(ZMOD_ERR_UNSUPPORTED,"PROVIDERS_UNAVAILABLE");
        }
        char message[256]{};
        // The host replies after consuming the input. Reuse the caller's
        // capacity on hot paths such as per-frame translation.
        auto sink = [](void* opaque, ZModStrView bytes) noexcept -> ZModStatus {
            if (!bytes.data && bytes.len) return ZMOD_ERR_INVALID_ARG;
            if (!opaque) return bytes.len ? ZMOD_ERR_INVALID_ARG : ZMOD_OK;
            return detail::guard_boundary(nullptr,0,[&] {
                *static_cast<std::string*>(opaque) = detail::to_sv(bytes);
                return ok();
            });
        };
        auto st = host_->invoke_provider(host_->host_cookie,op,detail::from_sv(key),detail::from_sv(input),
                                         sink,out,message,sizeof(message));
        if (out && st != ZMOD_OK) out->clear();
        return {st,message};
    }
public:
    // Reports the ABI entries only. Capabilities and actual providers are
    // checked by the host for each request.
    bool has_provider_api() const noexcept {
        return available(offsetof(ZModAppHostApi, invoke_provider) + sizeof(host_->invoke_provider)) &&
               host_->register_provider && host_->remove_provider && host_->invoke_provider;
    }
    bool has_task_queue() const noexcept {
        return available(offsetof(ZModAppHostApi, cancel_task) + sizeof(host_->cancel_task)) &&
               host_->schedule_task && host_->cancel_task;
    }
    Result unregister_provider(uint64_t handle) const {
        if (!available(offsetof(ZModAppHostApi, remove_provider)+sizeof(host_->remove_provider)) ||
            !host_->remove_provider) return err(ZMOD_ERR_UNSUPPORTED);
        return {host_->remove_provider(host_->host_cookie,handle),{}};
    }

    Result register_metadata_provider(std::unique_ptr<MetadataProvider> provider,
            ZModProviderMode mode = ZMOD_PROVIDER_OVERRIDE, int32_t priority = 0, uint64_t* handle = nullptr) const {
        return add(std::move(provider),mode,priority,handle);
    }
    Result parse_metadata(std::string_view format, std::string_view bytes, std::string& out) const {
        return invoke(ZMOD_META_PARSE, format, bytes, &out);
    }

    Result register_runtime_layout_provider(std::unique_ptr<RuntimeLayoutProvider> provider,
            ZModProviderMode mode = ZMOD_PROVIDER_OVERRIDE, int32_t priority = 0, uint64_t* handle = nullptr) const {
        return add(std::move(provider),mode,priority,handle);
    }
    Result runtime_layout(std::string_view runtime, std::string_view version, std::string& out) const {
        return invoke(ZMOD_LAYOUT_DESCRIBE, runtime, version, &out);
    }

    Result register_type_provider(std::unique_ptr<TypeProvider> provider,
            ZModProviderMode mode = ZMOD_PROVIDER_OVERRIDE, int32_t priority = 0, uint64_t* handle = nullptr) const {
        return add(std::move(provider),mode,priority,handle);
    }
    Result describe_type(std::string_view name, std::string& out) const {
        return invoke(ZMOD_TYPE_DESCRIBE, name, {}, &out);
    }

    Result register_serialization_provider(std::unique_ptr<SerializationProvider> provider,
            ZModProviderMode mode = ZMOD_PROVIDER_OVERRIDE, int32_t priority = 0, uint64_t* handle = nullptr) const {
        return add(std::move(provider),mode,priority,handle);
    }
    Result serialize(std::string_view format, std::string_view json, std::string& out) const {
        return invoke(ZMOD_SERIALIZE, format, json, &out);
    }
    Result deserialize(std::string_view format, std::string_view bytes, std::string& out) const {
        return invoke(ZMOD_DESERIALIZE, format, bytes, &out);
    }

    Result register_filesystem_provider(std::unique_ptr<FileSystemProvider> provider,
            ZModProviderMode mode = ZMOD_PROVIDER_OVERRIDE, int32_t priority = 0, uint64_t* handle = nullptr) const {
        return add(std::move(provider),mode,priority,handle);
    }
    Result read_file(std::string_view path, std::string& out) const {
        return invoke(ZMOD_FILE_READ, path, {}, &out);
    }
    Result write_file(std::string_view path, std::string_view bytes) const {
        return invoke(ZMOD_FILE_WRITE, path, bytes, nullptr);
    }
    Result remove_file(std::string_view path) const {
        return invoke(ZMOD_FILE_REMOVE, path, {}, nullptr);
    }
    Result list_files(std::string_view directory, std::string& out) const {
        return invoke(ZMOD_FILE_LIST, directory, {}, &out);
    }

    Result register_storage_provider(std::unique_ptr<StorageProvider> provider,
            ZModProviderMode mode = ZMOD_PROVIDER_OVERRIDE, int32_t priority = 0, uint64_t* handle = nullptr) const {
        return add(std::move(provider),mode,priority,handle);
    }
    Result storage_get(std::string_view key, std::string& out) const {
        return invoke(ZMOD_STORE_GET, key, {}, &out);
    }
    Result storage_put(std::string_view key, std::string_view bytes) const {
        return invoke(ZMOD_STORE_PUT, key, bytes, nullptr);
    }
    Result storage_erase(std::string_view key) const {
        return invoke(ZMOD_STORE_ERASE, key, {}, nullptr);
    }
    Result storage_keys(std::string& out) const {
        return invoke(ZMOD_STORE_KEYS, {}, {}, &out);
    }

    Result register_renderer_provider(std::unique_ptr<RendererProvider> provider,
            ZModProviderMode mode = ZMOD_PROVIDER_OVERRIDE, int32_t priority = 0, uint64_t* handle = nullptr) const {
        return add(std::move(provider),mode,priority,handle);
    }
    Result render_component(std::string_view name, std::string_view props) const {
        return invoke(ZMOD_RENDER_COMPONENT, name, props, nullptr);
    }

    Result register_language_provider(std::unique_ptr<LanguageProvider> provider,
            ZModProviderMode mode = ZMOD_PROVIDER_OVERRIDE, int32_t priority = 0, uint64_t* handle = nullptr) const {
        return add(std::move(provider),mode,priority,handle);
    }
    Result translate(std::string_view locale, std::string_view key, std::string& out) const {
        return invoke(ZMOD_TRANSLATE, locale, key, &out);
    }

    Result register_task_provider(std::unique_ptr<TaskProvider> provider,
            ZModProviderMode mode = ZMOD_PROVIDER_OVERRIDE, int32_t priority = 0, uint64_t* handle = nullptr) const {
        return add(std::move(provider),mode,priority,handle);
    }
    Result run_task(std::string_view name, std::string_view json, std::string& out) const {
        return invoke(ZMOD_TASK_RUN, name, json, &out);
    }

    Result register_input_provider(std::unique_ptr<InputProvider> provider,
            ZModProviderMode mode = ZMOD_PROVIDER_OVERRIDE, int32_t priority = 0, uint64_t* handle = nullptr) const {
        return add(std::move(provider),mode,priority,handle);
    }
    Result input_action(std::string_view name, std::string_view json, std::string& out) const {
        return invoke(ZMOD_INPUT_ACTION, name, json, &out);
    }
    Result input_shortcut(std::string_view chord, std::string_view json, std::string& out) const {
        return invoke(ZMOD_INPUT_SHORTCUT, chord, json, &out);
    }

    Result schedule_task(std::string_view name, std::string_view json, uint32_t delay_ms, uint64_t& id) const {
        id = 0;
        if (!available(offsetof(ZModAppHostApi, schedule_task)+sizeof(host_->schedule_task)) ||
            !host_->schedule_task) return err(ZMOD_ERR_UNSUPPORTED,"TASK_QUEUE_UNAVAILABLE");
        char message[256]{};
        auto st = host_->schedule_task(host_->host_cookie,detail::from_sv(name),detail::from_sv(json),
                                       delay_ms,&id,message,sizeof(message));
        return {st,message};
    }
    Result cancel_task(uint64_t id) const {
        if (!available(offsetof(ZModAppHostApi, cancel_task)+sizeof(host_->cancel_task)) ||
            !host_->cancel_task) return err(ZMOD_ERR_UNSUPPORTED);
        return {host_->cancel_task(host_->host_cookie,id),{}};
    }
};
