#pragma once

#include "config.hpp"
#include "zygisk.hpp"

#include <jni.h>

namespace personaz {

// Reads real device API level before any hooks are installed.
int get_host_sdk_level();

// Installs per-process PLT hooks for safe system property reads.
void install_property_hooks(zygisk::Api *api, const ResolvedSpoof &spoof);

// Mutates Java android.os.Build and android.os.Build$VERSION static fields in memory.
size_t apply_java_build_overrides(JNIEnv *env, const ResolvedSpoof &spoof);

} // namespace personaz
