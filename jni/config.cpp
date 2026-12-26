#include "config.hpp"
#include "json_parser.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <unordered_set>

namespace personaz {

namespace {

const std::unordered_set<std::string> &hard_excluded_set() {
    static const std::unordered_set<std::string> kSet = {
        "android",
        "system_server",
        "com.android.systemui",
        "com.android.settings",
        "com.android.phone",
        "com.android.nfc",
        "com.google.android.gms",
        "com.google.android.gsf",
        "com.android.vending",
    };
    return kSet;
}

const std::array<const char *, 24> kBlockedPrefixes = {{
    "ro.boot.",
    "ro.bootloader",
    "ro.bootmode",
    "ro.crypto.",
    "ro.secure",
    "ro.debuggable",
    "ro.adb.",
    "ro.product.bootimage.",
    "ro.product.vendor_dlkm.",
    "ro.build.ab_update",
    "ro.treble.",
    "ro.vndk.",
    "ro.virtual_ab.",
    "ro.apex.",
    "ro.zygote",
    "ro.product.cpu.abi",
    "ro.product.cpu.abilist",
    "ro.product.first_api_level",
    "partition.",
    "selinux.",
    "sys.boot_",
    "init.svc.",
    "persist.",
    "ctl.",
}};

const std::unordered_set<std::string> &allowed_prop_set() {
    static const std::unordered_set<std::string> kSet = {
        "ro.product.brand",
        "ro.product.manufacturer",
        "ro.product.model",
        "ro.product.device",
        "ro.product.name",
        "ro.product.marketname",
        "ro.product.board",
        "ro.product.system.brand",
        "ro.product.system.manufacturer",
        "ro.product.system.model",
        "ro.product.system.device",
        "ro.product.system.name",
        "ro.product.vendor.brand",
        "ro.product.vendor.manufacturer",
        "ro.product.vendor.model",
        "ro.product.vendor.device",
        "ro.product.vendor.name",
        "ro.product.odm.brand",
        "ro.product.odm.manufacturer",
        "ro.product.odm.model",
        "ro.product.odm.device",
        "ro.product.odm.name",
        "ro.product.product.brand",
        "ro.product.product.manufacturer",
        "ro.product.product.model",
        "ro.product.product.device",
        "ro.product.product.name",
        "ro.product.system_ext.brand",
        "ro.product.system_ext.manufacturer",
        "ro.product.system_ext.model",
        "ro.product.system_ext.device",
        "ro.product.system_ext.name",
        "ro.hardware",
        "ro.hardware.chipname",
        "ro.board.platform",
        "ro.soc.model",
        "ro.soc.manufacturer",
        "ro.build.product",
        "ro.build.fingerprint",
        "ro.system.build.fingerprint",
        "ro.vendor.build.fingerprint",
        "ro.product.build.fingerprint",
        "ro.odm.build.fingerprint",
        "ro.system_ext.build.fingerprint",
        "ro.build.id",
        "ro.build.display.id",
        "ro.build.tags",
        "ro.build.type",
        "ro.build.version.security_patch",
        "ro.build.version.incremental",
        "ro.build.version.release",
        "ro.build.version.release_or_codename",
        "ro.build.version.codename",
        "ro.build.version.sdk",
        "ro.build.description",
    };
    return kSet;
}

bool starts_with(const std::string &s, const char *prefix) {
    size_t n = std::strlen(prefix);
    return s.size() >= n && s.compare(0, n, prefix) == 0;
}

void set_if_non_empty(std::map<std::string, std::string> &target, const std::string &k, const std::string &v) {
    if (!v.empty()) {
        target[k] = v;
    }
}

void extract_build_id_from_fingerprint(const std::string &fp, std::string &build_id) {
    // Format: brand/product/device:release/BUILD_ID/incremental:type/tags
    size_t colon = fp.find(':');
    if (colon == std::string::npos) return;
    size_t slash1 = fp.find('/', colon + 1);
    if (slash1 == std::string::npos) return;
    size_t slash2 = fp.find('/', slash1 + 1);
    if (slash2 == std::string::npos) return;
    if (slash2 > slash1 + 1) {
        build_id = fp.substr(slash1 + 1, slash2 - slash1 - 1);
    }
}

bool parse_strict_int(const std::string &s, int &out) {
    if (s.empty()) return false;
    char *endp = nullptr;
    long v = std::strtol(s.c_str(), &endp, 10);
    if (!endp || *endp != '\0' || v < 0 || v > 1000) return false;
    out = static_cast<int>(v);
    return true;
}

} // namespace

std::string extract_package_name(const std::string &nice_name) {
    size_t colon = nice_name.find(':');
    if (colon == std::string::npos) return nice_name;
    return nice_name.substr(0, colon);
}

bool is_hard_excluded_package(const std::string &pkg) {
    if (pkg.empty()) return true;
    const auto &excluded = hard_excluded_set();
    return excluded.find(pkg) != excluded.end();
}

bool is_safe_property(const std::string &key, const std::string &value, int host_sdk, std::string &reason) {
    if (key.empty() || value.size() >= 92) {
        reason = "empty key or exceeds PROP_VALUE_MAX (91 chars)";
        return false;
    }
    for (const char *prefix : kBlockedPrefixes) {
        if (starts_with(key, prefix)) {
            reason = std::string("blocked prefix ") + prefix;
            return false;
        }
    }
    if (key == "ro.build.version.sdk") {
        int requested_sdk = 0;
        if (!parse_strict_int(value, requested_sdk) || requested_sdk < 21) {
            reason = "invalid SDK integer";
            return false;
        }
        if (requested_sdk > host_sdk) {
            reason = "exceeds host SDK " + std::to_string(host_sdk);
            return false;
        }
        return true;
    }
    const auto &allowed = allowed_prop_set();
    if (allowed.find(key) == allowed.end()) {
        reason = "not in safe property allowlist";
        return false;
    }
    return true;
}

bool parse_config_json(const std::string &raw_json, ModuleConfig &out, std::string &err) {
    json::Value root;
    if (!json::parse(raw_json, root, err)) {
        return false;
    }
    if (!root.is_object()) {
        err = "Root config value must be a JSON object";
        return false;
    }

    ModuleConfig cfg;
    if (const json::Value *settings = root.get("settings"); settings && settings->is_object()) {
        cfg.logging_enabled = settings->get_bool("logging_enabled", true);
        int64_t max_bytes = settings->get_int("log_max_bytes", static_cast<int64_t>(kDefaultMaxLogBytes));
        cfg.log_max_bytes = (max_bytes >= 65536 && max_bytes <= 10485760)
                                ? static_cast<size_t>(max_bytes)
                                : kDefaultMaxLogBytes;
        cfg.safe_mode = settings->get_bool("safe_mode", false);
        cfg.protect_sensitive_packages = settings->get_bool("protect_sensitive_packages", true);
    }

    if (const json::Value *profiles = root.get("profiles"); profiles && profiles->is_array()) {
        for (const json::Value &item : profiles->arr_val) {
            if (!item.is_object()) continue;
            DeviceProfile p;
            p.id = item.get_string("id");
            if (p.id.empty()) continue;
            p.label = item.get_string("label", p.id);
            p.brand = item.get_string("brand");
            p.manufacturer = item.get_string("manufacturer");
            p.model = item.get_string("model");
            p.device = item.get_string("device");
            p.product = item.get_string("product");
            p.hardware = item.get_string("hardware");
            p.board = item.get_string("board");
            p.fingerprint = item.get_string("fingerprint");
            p.security_patch = item.get_string("security_patch");
            p.soc_model = item.get_string("soc_model");
            p.soc_manufacturer = item.get_string("soc_manufacturer");
            cfg.profiles[p.id] = std::move(p);
        }
    }

    if (const json::Value *apps = root.get("apps"); apps && apps->is_object()) {
        for (const auto &[pkg, entry] : apps->obj_val) {
            if (!entry.is_object() || pkg.empty()) continue;
            AppRule rule;
            rule.enabled = entry.get_bool("enabled", false);
            rule.profile_id = entry.get_string("profile_id");
            rule.spoof_build = entry.get_bool("spoof_build", true);
            rule.spoof_props = entry.get_bool("spoof_props", true);
            if (const json::Value *overrides = entry.get("custom_overrides"); overrides && overrides->is_object()) {
                for (const auto &[k, v] : overrides->obj_val) {
                    if (v.is_string()) {
                        rule.custom_overrides[k] = v.str_val;
                    } else if (v.is_number()) {
                        rule.custom_overrides[k] = std::to_string(static_cast<int64_t>(v.num_val));
                    }
                }
            }
            cfg.apps[pkg] = std::move(rule);
        }
    }

    out = std::move(cfg);
    return true;
}

ResolvedSpoof resolve_app_spoof(const ModuleConfig &cfg, const std::string &package_name, int host_sdk) {
    ResolvedSpoof res;
    res.package_name = package_name;
    res.logging_enabled = cfg.logging_enabled;

    if (cfg.safe_mode) {
        res.guardrail_notes.push_back("Global safe_mode is enabled; spoofing skipped.");
        return res;
    }
    if (is_hard_excluded_package(package_name)) {
        res.guardrail_notes.push_back("Hard-excluded critical package.");
        return res;
    }

    auto app_it = cfg.apps.find(package_name);
    if (app_it == cfg.apps.end() || !app_it->second.enabled) {
        return res;
    }

    const AppRule &rule = app_it->second;
    if (!rule.spoof_build && !rule.spoof_props) {
        return res;
    }

    auto prof_it = cfg.profiles.find(rule.profile_id);
    if (prof_it == cfg.profiles.end()) {
        res.guardrail_notes.push_back("Referenced profile '" + rule.profile_id + "' not found.");
        return res;
    }

    const DeviceProfile &p = prof_it->second;
    res.profile_id = p.id;
    res.spoof_build = rule.spoof_build;
    res.spoof_props = rule.spoof_props;


    // Populate Java android.os.Build / Build.VERSION overrides.
    if (rule.spoof_build) {
        set_if_non_empty(res.build_fields, "BRAND", p.brand);
        set_if_non_empty(res.build_fields, "MANUFACTURER", p.manufacturer);
        set_if_non_empty(res.build_fields, "MODEL", p.model);
        set_if_non_empty(res.build_fields, "DEVICE", p.device);
        set_if_non_empty(res.build_fields, "PRODUCT", p.product);
        set_if_non_empty(res.build_fields, "HARDWARE", p.hardware);
        set_if_non_empty(res.build_fields, "BOARD", p.board);
        set_if_non_empty(res.build_fields, "FINGERPRINT", p.fingerprint);
        set_if_non_empty(res.build_fields, "SOC_MODEL", p.soc_model);
        set_if_non_empty(res.build_fields, "SOC_MANUFACTURER", p.soc_manufacturer);

        if (!p.fingerprint.empty()) {
            std::string bid;
            extract_build_id_from_fingerprint(p.fingerprint, bid);
            set_if_non_empty(res.build_fields, "ID", bid);
            res.build_fields["TAGS"] = "release-keys";
            res.build_fields["TYPE"] = "user";
        }
        set_if_non_empty(res.version_fields, "SECURITY_PATCH", p.security_patch);
    }

    // Populate safe native system property overrides.
    auto add_prop_guarded = [&](const std::string &k, const std::string &v) {
        if (v.empty()) return;
        std::string reason;
        if (is_safe_property(k, v, host_sdk, reason)) {
            res.props[k] = v;
        } else {
            res.guardrail_notes.push_back("Ignored " + k + "=" + v + " (" + reason + ")");
        }
    };

    if (rule.spoof_props) {
        const char *brand_keys[] = {
            "ro.product.brand", "ro.product.system.brand", "ro.product.vendor.brand",
            "ro.product.odm.brand", "ro.product.product.brand", "ro.product.system_ext.brand"
        };
        const char *mfg_keys[] = {
            "ro.product.manufacturer", "ro.product.system.manufacturer", "ro.product.vendor.manufacturer",
            "ro.product.odm.manufacturer", "ro.product.product.manufacturer", "ro.product.system_ext.manufacturer"
        };
        const char *model_keys[] = {
            "ro.product.model", "ro.product.system.model", "ro.product.vendor.model",
            "ro.product.odm.model", "ro.product.product.model", "ro.product.system_ext.model"
        };
        const char *device_keys[] = {
            "ro.product.device", "ro.product.system.device", "ro.product.vendor.device",
            "ro.product.odm.device", "ro.product.product.device", "ro.product.system_ext.device"
        };
        const char *name_keys[] = {
            "ro.product.name", "ro.product.system.name", "ro.product.vendor.name",
            "ro.product.odm.name", "ro.product.product.name", "ro.product.system_ext.name"
        };
        const char *fp_keys[] = {
            "ro.build.fingerprint", "ro.system.build.fingerprint", "ro.vendor.build.fingerprint",
            "ro.product.build.fingerprint", "ro.odm.build.fingerprint", "ro.system_ext.build.fingerprint"
        };

        for (const char *k : brand_keys) add_prop_guarded(k, p.brand);
        for (const char *k : mfg_keys) add_prop_guarded(k, p.manufacturer);
        for (const char *k : model_keys) add_prop_guarded(k, p.model);
        for (const char *k : device_keys) add_prop_guarded(k, p.device);
        for (const char *k : name_keys) add_prop_guarded(k, p.product);
        for (const char *k : fp_keys) add_prop_guarded(k, p.fingerprint);

        add_prop_guarded("ro.build.product", p.device);
        add_prop_guarded("ro.hardware", p.hardware);
        add_prop_guarded("ro.product.board", p.board);
        add_prop_guarded("ro.board.platform", p.board);
        add_prop_guarded("ro.build.version.security_patch", p.security_patch);
        add_prop_guarded("ro.soc.model", p.soc_model);
        add_prop_guarded("ro.soc.manufacturer", p.soc_manufacturer);

        if (!p.fingerprint.empty()) {
            std::string bid;
            extract_build_id_from_fingerprint(p.fingerprint, bid);
            add_prop_guarded("ro.build.id", bid);
            add_prop_guarded("ro.build.tags", "release-keys");
            add_prop_guarded("ro.build.type", "user");
        }
    }

    // Apply per-app custom_overrides strictly through guardrails.
    for (const auto &[k, v] : rule.custom_overrides) {
        std::string reason;
        if (!is_safe_property(k, v, host_sdk, reason)) {
            res.guardrail_notes.push_back("Ignored custom override " + k + "=" + v + " (" + reason + ")");
            continue;
        }
        if (rule.spoof_props) {
            res.props[k] = v;
        }
        if (rule.spoof_build) {
            if (k == "ro.product.brand") res.build_fields["BRAND"] = v;
            else if (k == "ro.product.manufacturer") res.build_fields["MANUFACTURER"] = v;
            else if (k == "ro.product.model") res.build_fields["MODEL"] = v;
            else if (k == "ro.product.device") res.build_fields["DEVICE"] = v;
            else if (k == "ro.product.name") res.build_fields["PRODUCT"] = v;
            else if (k == "ro.hardware") res.build_fields["HARDWARE"] = v;
            else if (k == "ro.product.board") res.build_fields["BOARD"] = v;
            else if (k == "ro.build.fingerprint") res.build_fields["FINGERPRINT"] = v;
            else if (k == "ro.soc.model") res.build_fields["SOC_MODEL"] = v;
            else if (k == "ro.soc.manufacturer") res.build_fields["SOC_MANUFACTURER"] = v;
            else if (k == "ro.build.version.security_patch") res.version_fields["SECURITY_PATCH"] = v;
            else if (k == "ro.build.version.release") res.version_fields["RELEASE"] = v;
            else if (k == "ro.build.version.incremental") res.version_fields["INCREMENTAL"] = v;
            else if (k == "ro.build.version.codename") res.version_fields["CODENAME"] = v;
            else if (k == "ro.build.version.release_or_codename") res.version_fields["RELEASE_OR_CODENAME"] = v;
            else if (k == "ro.build.version.sdk") res.version_fields["SDK"] = v;
        }
    }

    res.active = !res.build_fields.empty() || !res.version_fields.empty() || !res.props.empty();
    return res;
}

} // namespace personaz
