#pragma once
// Optional Android/POSIX helper. Each App mod owns one atomically replaced state file.
#include "sdk.hpp"
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace zmod {
inline constexpr size_t max_state_bytes = 1024 * 1024;

inline Result save_state(const AppContext& ctx, std::string_view bytes) {
    if (bytes.size() > max_state_bytes) return err(ZMOD_ERR_INVALID_ARG, "STATE_TOO_LARGE");
    std::string dir;
    if (auto r = ctx.data_directory(dir); !r) return r;
    const auto path = dir + "/state";
    auto temp = dir + "/.state-XXXXXX";
    const int fd = mkstemp(temp.data());
    if (fd < 0) return err(ZMOD_ERR_FAILED, "STATE_CREATE_FAILED");
    while (!bytes.empty()) {
        const ssize_t n = write(fd, bytes.data(), bytes.size());
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        bytes.remove_prefix(static_cast<size_t>(n));
    }
    const bool written = bytes.empty() && fsync(fd) == 0;
    if (close(fd) != 0 || !written || rename(temp.c_str(), path.c_str()) != 0) {
        unlink(temp.c_str());
        return err(ZMOD_ERR_FAILED, "STATE_SAVE_FAILED");
    }
    return ok();
}

inline Result load_state(const AppContext& ctx, std::string& out) {
    out.clear();
    std::string dir;
    if (auto r = ctx.data_directory(dir); !r) return r;
    const int fd = open((dir + "/state").c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return err(errno == ENOENT ? ZMOD_ERR_NOT_FOUND : ZMOD_ERR_FAILED, "STATE_OPEN_FAILED");
    struct stat st{};
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0 ||
        static_cast<uint64_t>(st.st_size) > max_state_bytes) {
        close(fd);
        return err(ZMOD_ERR_FAILED, "INVALID_STATE_FILE");
    }
    out.resize(static_cast<size_t>(st.st_size));
    size_t offset = 0;
    while (offset < out.size()) {
        const ssize_t n = read(fd, out.data() + offset, out.size() - offset);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        offset += static_cast<size_t>(n);
    }
    close(fd);
    if (offset != out.size()) {
        out.clear();
        return err(ZMOD_ERR_FAILED, "STATE_READ_FAILED");
    }
    return ok();
}
} // namespace zmod
