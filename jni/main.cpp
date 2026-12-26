#include "config.hpp"
#include "spoof_hooks.hpp"
#include "zygisk.hpp"

#include <android/log.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <sstream>
#include <string>

#define PZ_LOGI(...) __android_log_print(ANDROID_LOG_INFO, "PersonaZ", __VA_ARGS__)
#define PZ_LOGW(...) __android_log_print(ANDROID_LOG_WARN, "PersonaZ", __VA_ARGS__)

namespace {

enum CompanionCmd : uint32_t {
    CMD_FETCH_CONFIG = 1,
    CMD_APPEND_LOG = 2,
};

constexpr size_t kMaxIpcPayload = 2 * 1024 * 1024; // 2 MiB

bool read_all(int fd, void *buf, size_t len) {
    auto *p = static_cast<uint8_t *>(buf);
    while (len > 0) {
        ssize_t n = ::read(fd, p, len);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) return false;
        p += n;
        len -= static_cast<size_t>(n);
    }
    return true;
}

bool write_all(int fd, const void *buf, size_t len) {
    const auto *p = static_cast<const uint8_t *>(buf);
    while (len > 0) {
        ssize_t n = ::write(fd, p, len);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        p += n;
        len -= static_cast<size_t>(n);
    }
    return true;
}

bool file_exists(const char *path) {
    struct stat st{};
    return ::stat(path, &st) == 0;
}

bool read_file_text(const char *path, std::string &out) {
    std::ifstream in(path, std::ios::in | std::ios::binary);
    if (!in.is_open()) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return out.size() <= kMaxIpcPayload;
}

void ensure_log_dir() {
    ::mkdir("/data/adb/personaz", 0755);
    ::mkdir("/data/adb/personaz/logs", 0755);
}

void append_log_line(const std::string &line, size_t max_bytes) {
    ensure_log_dir();
    struct stat st{};
    if (::stat(personaz::kLogFilePath, &st) == 0 && static_cast<size_t>(st.st_size) > max_bytes) {
        std::string rotated = std::string(personaz::kLogFilePath) + ".old";
        ::rename(personaz::kLogFilePath, rotated.c_str());
    }

    int fd = ::open(personaz::kLogFilePath, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd < 0) return;

    struct timespec ts{};
    ::clock_gettime(CLOCK_REALTIME, &ts);
    struct tm tm_buf{};
    ::localtime_r(&ts.tv_sec, &tm_buf);

    char prefix[64]{};
    std::snprintf(prefix, sizeof(prefix), "[%04d-%02d-%02d %02d:%02d:%02d.%03ld] ",
                  tm_buf.tm_year + 1900, tm_buf.tm_mon + 1, tm_buf.tm_mday,
                  tm_buf.tm_hour, tm_buf.tm_min, tm_buf.tm_sec, ts.tv_nsec / 1000000L);

    write_all(fd, prefix, std::strlen(prefix));
    write_all(fd, line.data(), line.size());
    write_all(fd, "\n", 1);
    ::close(fd);
}

void companion_handler(int client_fd) {
    uint32_t cmd = 0;
    if (!read_all(client_fd, &cmd, sizeof(cmd))) {
        return;
    }

    if (cmd == CMD_FETCH_CONFIG) {
        uint8_t disabled = (file_exists(personaz::kPrimaryDisableFlag) ||
                            file_exists(personaz::kModuleDisableFlag)) ? 1 : 0;
        write_all(client_fd, &disabled, sizeof(disabled));

        std::string json_text;
        if (!disabled) {
            if (!read_file_text(personaz::kPrimaryConfigPath, json_text)) {
                read_file_text(personaz::kFallbackConfigPath, json_text);
            }
        }
        uint32_t len = static_cast<uint32_t>(json_text.size());
        write_all(client_fd, &len, sizeof(len));
        if (len > 0) {
            write_all(client_fd, json_text.data(), len);
        }
    } else if (cmd == CMD_APPEND_LOG) {
        uint32_t len = 0;
        if (!read_all(client_fd, &len, sizeof(len)) || len == 0 || len > 4096) {
            return;
        }
        std::string msg(len, '\0');
        if (!read_all(client_fd, msg.data(), len)) {
            return;
        }
        size_t max_bytes = personaz::kDefaultMaxLogBytes;
        std::string json_text;
        if (read_file_text(personaz::kPrimaryConfigPath, json_text) ||
            read_file_text(personaz::kFallbackConfigPath, json_text)) {
            personaz::ModuleConfig cfg;
            std::string err;
            if (personaz::parse_config_json(json_text, cfg, err)) {
                max_bytes = cfg.log_max_bytes;
            }
        }
        append_log_line(msg, max_bytes);
    }
}

void send_companion_log(zygisk::Api *api, const std::string &msg) {
    if (!api || msg.empty()) return;
    int fd = api->connectCompanion();
    if (fd < 0) return;

    uint32_t cmd = CMD_APPEND_LOG;
    uint32_t len = static_cast<uint32_t>(msg.size() > 4096 ? 4096 : msg.size());
    write_all(fd, &cmd, sizeof(cmd));
    write_all(fd, &len, sizeof(len));
    write_all(fd, msg.data(), len);
    ::close(fd);
}

bool fetch_config_via_companion(zygisk::Api *api, bool &disabled, std::string &out_json) {
    disabled = false;
    out_json.clear();
    if (!api) return false;

    int fd = api->connectCompanion();
    if (fd < 0) return false;

    uint32_t cmd = CMD_FETCH_CONFIG;
    bool ok = write_all(fd, &cmd, sizeof(cmd));
    uint8_t dis_byte = 0;
    uint32_t len = 0;
    if (ok) ok = read_all(fd, &dis_byte, sizeof(dis_byte));
    if (ok) ok = read_all(fd, &len, sizeof(len));
    if (ok && len > kMaxIpcPayload) ok = false;
    if (ok && len > 0) {
        out_json.resize(len);
        ok = read_all(fd, out_json.data(), len);
    }
    ::close(fd);
    disabled = (dis_byte != 0);
    return ok;
}

class PersonaZModule : public zygisk::ModuleBase {
public:
    void onLoad(zygisk::Api *api, JNIEnv *env) override {
        api_ = api;
        env_ = env;
    }

    void preAppSpecialize(zygisk::AppSpecializeArgs *args) override {
        if (!args || !args->nice_name || !api_ || !env_) {
            if (api_) api_->setOption(zygisk::Option::DLCLOSE_MODULE_LIBRARY);
            return;
        }

        const char *raw_name = env_->GetStringUTFChars(args->nice_name, nullptr);
        if (!raw_name) {
            api_->setOption(zygisk::Option::DLCLOSE_MODULE_LIBRARY);
            return;
        }
        std::string nice_name(raw_name);
        env_->ReleaseStringUTFChars(args->nice_name, raw_name);

        std::string pkg = personaz::extract_package_name(nice_name);
        if (personaz::is_hard_excluded_package(pkg)) {
            api_->setOption(zygisk::Option::DLCLOSE_MODULE_LIBRARY);
            return;
        }

        bool disabled = false;
        std::string raw_json;
        if (!fetch_config_via_companion(api_, disabled, raw_json) || disabled || raw_json.empty()) {
            api_->setOption(zygisk::Option::DLCLOSE_MODULE_LIBRARY);
            return;
        }

        personaz::ModuleConfig cfg;
        std::string err;
        if (!personaz::parse_config_json(raw_json, cfg, err)) {
            PZ_LOGW("Config parse failed: %s", err.c_str());
            api_->setOption(zygisk::Option::DLCLOSE_MODULE_LIBRARY);
            return;
        }

        int host_sdk = personaz::get_host_sdk_level();
        resolved_ = personaz::resolve_app_spoof(cfg, pkg, host_sdk);
        if (!resolved_.active) {
            api_->setOption(zygisk::Option::DLCLOSE_MODULE_LIBRARY);
            return;
        }

        if (resolved_.spoof_props) {
            personaz::install_property_hooks(api_, resolved_);
        }
    }

    void postAppSpecialize(const zygisk::AppSpecializeArgs * /*args*/) override {
        if (!resolved_.active) return;

        size_t build_count = 0;
        if (resolved_.spoof_build) {
            build_count = personaz::apply_java_build_overrides(env_, resolved_);
        }

        if (resolved_.logging_enabled) {
            for (const std::string &note : resolved_.guardrail_notes) {
                send_companion_log(api_, "[GUARD] " + resolved_.package_name + ": " + note);
            }
            send_companion_log(
                api_,
                "[INFO] Applied profile " + resolved_.profile_id + " to " + resolved_.package_name +
                    " (" + std::to_string(build_count) + " Build fields, " +
                    std::to_string(resolved_.props.size()) + " props)"
            );
        }

        PZ_LOGI("Spoof active for %s (profile=%s, build_fields=%zu, props=%zu)",
                resolved_.package_name.c_str(), resolved_.profile_id.c_str(),
                build_count, resolved_.props.size());
    }

    void preServerSpecialize(zygisk::ServerSpecializeArgs * /*args*/) override {
        // Never touch system_server.
        if (api_) api_->setOption(zygisk::Option::DLCLOSE_MODULE_LIBRARY);
    }

private:
    zygisk::Api *api_ = nullptr;
    JNIEnv *env_ = nullptr;
    personaz::ResolvedSpoof resolved_;
};

} // namespace

REGISTER_ZYGISK_MODULE(PersonaZModule)
REGISTER_ZYGISK_COMPANION(companion_handler)
