#include "spoof_hooks.hpp"

#include <android/api-level.h>
#include <android/log.h>
#include <sys/sysmacros.h>
#include <sys/system_properties.h>
#include <sys/types.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#define PZ_LOGI(...) __android_log_print(ANDROID_LOG_INFO, "PersonaZ", __VA_ARGS__)
#define PZ_LOGW(...) __android_log_print(ANDROID_LOG_WARN, "PersonaZ", __VA_ARGS__)

namespace personaz {

namespace {

using prop_get_fn = int (*)(const char *, char *);
using prop_find_fn = const prop_info *(*)(const char *);
using prop_read_fn = int (*)(const prop_info *, char *, char *);
using prop_read_cb_fn = void (*)(const prop_info *, void (*)(void *, const char *, const char *, uint32_t), void *);

struct FakePropSlot {
    alignas(64) uint8_t storage[128]{};
    std::string name;
    std::string value;
};

std::mutex g_hook_mu;
std::unordered_map<std::string, std::string> g_spoof_props;
std::unordered_map<const prop_info *, const FakePropSlot *> g_info_map;
std::vector<std::unique_ptr<FakePropSlot>> g_fake_slots;
int g_host_sdk = 0;

prop_get_fn g_orig_prop_get = nullptr;
prop_find_fn g_orig_prop_find = nullptr;
prop_read_fn g_orig_prop_read = nullptr;
prop_read_cb_fn g_orig_prop_read_cb = nullptr;

int copy_prop_value(char *dst, const std::string &src) {
    if (!dst) return 0;
    size_t len = src.size();
    if (len >= PROP_VALUE_MAX) len = PROP_VALUE_MAX - 1;
    std::memcpy(dst, src.data(), len);
    dst[len] = '\0';
    return static_cast<int>(len);
}

int hooked_system_property_get(const char *name, char *value) {
    if (name && value) {
        std::lock_guard<std::mutex> lock(g_hook_mu);
        auto it = g_spoof_props.find(name);
        if (it != g_spoof_props.end()) {
            return copy_prop_value(value, it->second);
        }
    }
    return g_orig_prop_get ? g_orig_prop_get(name, value) : 0;
}

const prop_info *hooked_system_property_find(const char *name) {
    const prop_info *real_pi = g_orig_prop_find ? g_orig_prop_find(name) : nullptr;
    if (!name) return real_pi;

    std::lock_guard<std::mutex> lock(g_hook_mu);
    auto it = g_spoof_props.find(name);
    if (it == g_spoof_props.end()) {
        return real_pi;
    }

    if (real_pi) {
        auto existing = g_info_map.find(real_pi);
        if (existing != g_info_map.end()) {
            return real_pi;
        }
        auto slot = std::make_unique<FakePropSlot>();
        slot->name = it->first;
        slot->value = it->second;
        g_info_map[real_pi] = slot.get();
        g_fake_slots.push_back(std::move(slot));
        return real_pi;
    }

    // Synthetic property absent on host device: allocate aligned sentinel slot.
    for (const auto &slot : g_fake_slots) {
        if (slot->name == name) {
            return reinterpret_cast<const prop_info *>(slot->storage);
        }
    }
    auto slot = std::make_unique<FakePropSlot>();
    slot->name = it->first;
    slot->value = it->second;
    const prop_info *synthetic_pi = reinterpret_cast<const prop_info *>(slot->storage);
    g_info_map[synthetic_pi] = slot.get();
    g_fake_slots.push_back(std::move(slot));
    return synthetic_pi;
}

int hooked_system_property_read(const prop_info *pi, char *name, char *value) {
    if (pi) {
        std::lock_guard<std::mutex> lock(g_hook_mu);
        auto it = g_info_map.find(pi);
        if (it != g_info_map.end()) {
            const FakePropSlot *slot = it->second;
            if (name) {
                size_t nlen = slot->name.size();
                if (nlen >= PROP_NAME_MAX) nlen = PROP_NAME_MAX - 1;
                std::memcpy(name, slot->name.data(), nlen);
                name[nlen] = '\0';
            }
            return copy_prop_value(value, slot->value);
        }
    }
    return g_orig_prop_read ? g_orig_prop_read(pi, name, value) : 0;
}

void hooked_system_property_read_callback(
    const prop_info *pi,
    void (*callback)(void *, const char *, const char *, uint32_t),
    void *cookie
) {
    if (pi && callback) {
        const FakePropSlot *matched = nullptr;
        {
            std::lock_guard<std::mutex> lock(g_hook_mu);
            auto it = g_info_map.find(pi);
            if (it != g_info_map.end()) {
                matched = it->second;
            }
        }
        if (matched) {
            callback(cookie, matched->name.c_str(), matched->value.c_str(), 1u);
            return;
        }
    }
    if (g_orig_prop_read_cb) {
        g_orig_prop_read_cb(pi, callback, cookie);
    }
}

bool should_hook_mapping(const char *path) {
    if (!path || path[0] != '/') return false;
    // Skip our own module, Zygisk runtime, linker, and libc itself.
    if (std::strstr(path, "personaz") != nullptr) return false;
    if (std::strstr(path, "zygisk") != nullptr) return false;
    if (std::strstr(path, "/linker") != nullptr) return false;
    if (std::strstr(path, "/libc.so") != nullptr) return false;
    if (std::strstr(path, "/libdl.so") != nullptr) return false;
    if (std::strstr(path, "/liblog.so") != nullptr) return false;
    if (std::strstr(path, "/libm.so") != nullptr) return false;
    // Focus on Android runtime and app-bundled native libraries.
    if (std::strstr(path, "libandroid_runtime.so") != nullptr) return true;
    if (std::strstr(path, "/data/app/") != nullptr) return true;
    if (std::strstr(path, "/data/user/") != nullptr) return true;
    if (std::strstr(path, "libunity.so") != nullptr) return true;
    if (std::strstr(path, "libUE4.so") != nullptr) return true;
    return false;
}

bool set_static_string_field(JNIEnv *env, jclass cls, const char *name, const std::string &value) {
    jfieldID fid = env->GetStaticFieldID(cls, name, "Ljava/lang/String;");
    if (env->ExceptionCheck() || !fid) {
        env->ExceptionClear();
        return false;
    }
    jstring jval = env->NewStringUTF(value.c_str());
    if (env->ExceptionCheck() || !jval) {
        env->ExceptionClear();
        return false;
    }
    env->SetStaticObjectField(cls, fid, jval);
    env->DeleteLocalRef(jval);
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return false;
    }
    return true;
}

bool set_static_int_field(JNIEnv *env, jclass cls, const char *name, int value) {
    jfieldID fid = env->GetStaticFieldID(cls, name, "I");
    if (env->ExceptionCheck() || !fid) {
        env->ExceptionClear();
        return false;
    }
    env->SetStaticIntField(cls, fid, static_cast<jint>(value));
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return false;
    }
    return true;
}

} // namespace

int get_host_sdk_level() {
    if (g_host_sdk > 0) return g_host_sdk;
    int api = android_get_device_api_level();
    if (api <= 0) {
        char buf[PROP_VALUE_MAX]{};
        if (__system_property_get("ro.build.version.sdk", buf) > 0) {
            api = std::atoi(buf);
        }
    }
    g_host_sdk = (api > 0) ? api : 29;
    return g_host_sdk;
}

void install_property_hooks(zygisk::Api *api, const ResolvedSpoof &spoof) {
    if (!api || !spoof.spoof_props || spoof.props.empty()) return;

            {
            std::lock_guard<std::mutex> lock(g_hook_mu);
            g_spoof_props.clear();
            for (const auto& [k, v] : spoof.props) {
                g_spoof_props.emplace(k, v);
            }
        }


    FILE *fp = std::fopen("/proc/self/maps", "r");
    if (!fp) {
        PZ_LOGW("Failed to open /proc/self/maps: %s", std::strerror(errno));
        return;
    }

    std::set<std::pair<dev_t, ino_t>> registered;
    char line[1024];
    while (std::fgets(line, sizeof(line), fp)) {
        unsigned int dev_major = 0;
        unsigned int dev_minor = 0;
        unsigned long inode = 0;
        char perms[8]{};
        char path[512]{};

        int matched = std::sscanf(line, "%*x-%*x %7s %*x %x:%x %lu %511s", perms, &dev_major, &dev_minor, &inode, path);
        if (matched < 5 || inode == 0) continue;
        if (!std::strchr(perms, 'x')) continue;
        if (!should_hook_mapping(path)) continue;

        dev_t dev = makedev(dev_major, dev_minor);
        ino_t ino = static_cast<ino_t>(inode);
        if (!registered.emplace(dev, ino).second) continue;

        api->pltHookRegister(dev, ino, "__system_property_get",
                             reinterpret_cast<void *>(hooked_system_property_get),
                             reinterpret_cast<void **>(&g_orig_prop_get));
        api->pltHookRegister(dev, ino, "__system_property_find",
                             reinterpret_cast<void *>(hooked_system_property_find),
                             reinterpret_cast<void **>(&g_orig_prop_find));
        api->pltHookRegister(dev, ino, "__system_property_read",
                             reinterpret_cast<void *>(hooked_system_property_read),
                             reinterpret_cast<void **>(&g_orig_prop_read));
        api->pltHookRegister(dev, ino, "__system_property_read_callback",
                             reinterpret_cast<void *>(hooked_system_property_read_callback),
                             reinterpret_cast<void **>(&g_orig_prop_read_cb));
    }
    std::fclose(fp);

    if (!registered.empty()) {
        if (!api->pltHookCommit()) {
            PZ_LOGW("pltHookCommit returned false for %s", spoof.package_name.c_str());
        } else {
            PZ_LOGI("Committed PLT property hooks across %zu objects for %s",
                    registered.size(), spoof.package_name.c_str());
        }
    }
}

size_t apply_java_build_overrides(JNIEnv *env, const ResolvedSpoof &spoof) {
    if (!env || !spoof.spoof_build) return 0;
    if (env->PushLocalFrame(32) != JNI_OK) {
        env->ExceptionClear();
        return 0;
    }

    size_t updated = 0;
    int host_sdk = get_host_sdk_level();

    jclass build_cls = env->FindClass("android/os/Build");
    if (env->ExceptionCheck() || !build_cls) {
        env->ExceptionClear();
    } else {
        for (const auto &[field, value] : spoof.build_fields) {
            if (set_static_string_field(env, build_cls, field.c_str(), value)) {
                ++updated;
            }
        }
    }

    jclass version_cls = env->FindClass("android/os/Build$VERSION");
    if (env->ExceptionCheck() || !version_cls) {
        env->ExceptionClear();
    } else {
        for (const auto &[field, value] : spoof.version_fields) {
            if (field == "SDK") {
                int req_sdk = std::atoi(value.c_str());
                if (req_sdk >= 21 && req_sdk <= host_sdk) {
                    if (set_static_string_field(env, version_cls, "SDK", value)) ++updated;
                    if (set_static_int_field(env, version_cls, "SDK_INT", req_sdk)) ++updated;
                }
                continue;
            }
            if (set_static_string_field(env, version_cls, field.c_str(), value)) {
                ++updated;
            }
        }
    }

    env->PopLocalFrame(nullptr);
    return updated;
}

} // namespace personaz
