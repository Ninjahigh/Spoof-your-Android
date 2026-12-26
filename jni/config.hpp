#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace personaz {

static constexpr const char *kPrimaryConfigPath = "/data/adb/personaz/config.json";
static constexpr const char *kFallbackConfigPath = "/data/adb/modules/personaz/config.json";
static constexpr const char *kPrimaryDisableFlag = "/data/adb/personaz/disable";
static constexpr const char *kModuleDisableFlag = "/data/adb/modules/personaz/disable";
static constexpr const char *kLogFilePath = "/data/adb/personaz/logs/personaz.log";
static constexpr size_t kDefaultMaxLogBytes = 524288;

struct DeviceProfile {
    std::string id;
    std::string label;
    std::string brand;
    std::string manufacturer;
    std::string model;
    std::string device;
    std::string product;
    std::string hardware;
    std::string board;
    std::string fingerprint;
    std::string security_patch;
    std::string soc_model;
    std::string soc_manufacturer;
};

struct AppRule {
    bool enabled = false;
    std::string profile_id;
    bool spoof_build = true;
    bool spoof_props = true;
    std::map<std::string, std::string> custom_overrides;
};

struct ModuleConfig {
    bool logging_enabled = true;
    size_t log_max_bytes = kDefaultMaxLogBytes;
    bool safe_mode = false;
    bool protect_sensitive_packages = true;
    std::map<std::string, DeviceProfile> profiles;
    std::map<std::string, AppRule> apps;
};

struct ResolvedSpoof {
    bool active = false;
    bool spoof_build = false;
    bool spoof_props = false;
    bool logging_enabled = true;
    std::string package_name;
    std::string profile_id;
    std::map<std::string, std::string> build_fields;
    std::map<std::string, std::string> version_fields;
    std::map<std::string, std::string> props;
    std::vector<std::string> guardrail_notes;
};

// Strips ":process_suffix" from Android nice_name.
std::string extract_package_name(const std::string &nice_name);

// Defense-in-depth exclusion for OS core, Play Services, and Play Store.
bool is_hard_excluded_package(const std::string &pkg);

// Guardrail check for system property keys and values.
bool is_safe_property(const std::string &key, const std::string &value, int host_sdk, std::string &reason);

// Loads config JSON text into ModuleConfig.
bool parse_config_json(const std::string &raw_json, ModuleConfig &out, std::string &err);

// Resolves a single app's active profile + custom_overrides with guardrails enforced.
ResolvedSpoof resolve_app_spoof(const ModuleConfig &cfg, const std::string &package_name, int host_sdk);

} // namespace personaz
