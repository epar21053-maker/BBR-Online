#include "bbr/remote_input_bridge.h"

#include <jni.h>
#include <android/log.h>

#include <atomic>
#include <chrono>
#include <cstring>
#include <dlfcn.h>
#include <thread>

namespace {
constexpr char kLogTag[] = "BBROnlineBridge";
constexpr std::int32_t kRemoteControllerIndex = 1;
constexpr int kModuleWaitAttempts = 50;
constexpr int kHookRetryAttempts = 8;
void* g_fmod_library_handle = nullptr;
std::atomic<bool> g_hook_bootstrap_started{false};

bool initialize_fmod_jni(JavaVM* vm) noexcept {
  // libmain.so declares libfmod.so as DT_NEEDED, so it should already be
  // mapped after SDLActivity.onCreate() has loaded the main game library.
  g_fmod_library_handle = dlopen("libfmod.so", RTLD_NOW | RTLD_NOLOAD);
  if (g_fmod_library_handle == nullptr) {
    __android_log_print(ANDROID_LOG_ERROR, kLogTag,
                        "FMOD_FORWARD_FAILED: libfmod.so is not already loaded: %s",
                        dlerror());
    return false;
  }

  using FmodJniOnLoad = jint (*)(JavaVM*, void*);
  auto fmod_on_load = reinterpret_cast<FmodJniOnLoad>(
      dlsym(g_fmod_library_handle, "JNI_OnLoad"));
  if (fmod_on_load == nullptr) {
    __android_log_print(ANDROID_LOG_ERROR, kLogTag,
                        "FMOD_FORWARD_FAILED: no exported JNI_OnLoad: %s", dlerror());
    return false;
  }

  const jint version = fmod_on_load(vm, nullptr);
  if (version != JNI_VERSION_1_6 && version != JNI_VERSION_1_4 &&
      version != JNI_VERSION_1_2) {
    __android_log_print(ANDROID_LOG_ERROR, kLogTag,
                        "FMOD_FORWARD_FAILED: JNI_OnLoad returned 0x%x", version);
    return false;
  }

  __android_log_print(ANDROID_LOG_INFO, kLogTag,
                      "FMOD_FORWARD_OK: forwarded JNI_OnLoad to libfmod.so");
  return true;
}

void bootstrap_hook_with_retry() noexcept {
  __android_log_print(ANDROID_LOG_INFO, kLogTag,
                      "HOOK_BOOTSTRAP_STARTED: waiting for libmain.so");

  bbr::LoadedGameModuleInfo module{};
  bool found = false;
  for (int attempt = 1; attempt <= kModuleWaitAttempts; ++attempt) {
    if (bbr::find_loaded_bbr1_module(module)) {
      found = true;
      break;
    }
    if (attempt == 1 || attempt % 10 == 0) {
      __android_log_print(ANDROID_LOG_INFO, kLogTag,
                          "GAME_MODULE_WAIT: libmain.so not visible (attempt %d/%d)",
                          attempt, kModuleWaitAttempts);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }

  if (!found) {
    __android_log_print(ANDROID_LOG_ERROR, kLogTag,
                        "GAME_MODULE_TIMEOUT: libmain.so not found after %d attempts",
                        kModuleWaitAttempts);
    return;
  }

  __android_log_print(ANDROID_LOG_INFO, kLogTag,
                      "GAME_MODULE_FOUND: Build ID=%s load_bias=%p",
                      module.build_id,
                      reinterpret_cast<void*>(module.load_bias));

  if (std::strcmp(module.build_id, bbr::kTargetBuildId) != 0) {
    __android_log_print(ANDROID_LOG_ERROR, kLogTag,
                        "GAME_BUILD_MISMATCH: expected=%s actual=%s; hook refused",
                        bbr::kTargetBuildId, module.build_id);
    return;
  }

  for (int attempt = 1; attempt <= kHookRetryAttempts; ++attempt) {
    if (bbr_install_loaded_dobby_input_hook(kRemoteControllerIndex)) {
      __android_log_print(ANDROID_LOG_INFO, kLogTag,
                          "INPUT_HOOK_INSTALLED: slot=%d attempt=%d",
                          kRemoteControllerIndex, attempt);
      return;
    }
    __android_log_print(ANDROID_LOG_WARN, kLogTag,
                        "INPUT_HOOK_RETRY: Dobby hook install failed (attempt %d/%d)",
                        attempt, kHookRetryAttempts);
    std::this_thread::sleep_for(std::chrono::milliseconds(250));
  }

  __android_log_print(ANDROID_LOG_ERROR, kLogTag,
                      "INPUT_HOOK_FAILED: all %d installation attempts failed",
                      kHookRetryAttempts);
}

std::uint64_t jni_monotonic_now_ns() noexcept {
  const auto now = std::chrono::steady_clock::now().time_since_epoch();
  return static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());
}
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {
  if (vm == nullptr) return JNI_ERR;

  JNIEnv* env = nullptr;
  if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK ||
      env == nullptr) {
    return JNI_ERR;
  }

  // The DEX startup patch reuses the original System.loadLibrary("fmod")
  // call to load this bridge. Preserve FMOD's JNI registrations explicitly.
  if (!initialize_fmod_jni(vm)) return JNI_ERR;

  bool expected = false;
  if (g_hook_bootstrap_started.compare_exchange_strong(expected, true)) {
    // Do not block JNI_OnLoad or the game's startup thread while waiting for
    // the game ELF to appear. The worker exits after success or a bounded wait.
    std::thread(bootstrap_hook_with_retry).detach();
    __android_log_print(ANDROID_LOG_INFO, kLogTag,
                        "HOOK_BOOTSTRAP_SCHEDULED: remote slot=%d",
                        kRemoteControllerIndex);
  } else {
    __android_log_print(ANDROID_LOG_WARN, kLogTag,
                        "HOOK_BOOTSTRAP_ALREADY_STARTED");
  }

  return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_vectorunit_purple_googleplay_MainActivity_nativePublishRemoteInput(
    JNIEnv*, jclass,
    jfloat steering,
    jfloat direct_steering,
    jfloat throttle,
    jfloat brake,
    jfloat power_up,
    jboolean power_slide,
    jboolean use_ability) {
  bbr::RemoteInputSnapshot snapshot;
  snapshot.steering = steering;
  snapshot.direct_steering = direct_steering;
  snapshot.throttle = throttle;
  snapshot.brake = brake;
  snapshot.power_up = power_up;
  snapshot.power_slide = power_slide == JNI_TRUE;
  snapshot.use_ability = use_ability == JNI_TRUE;
  return bbr_publish_remote_input(&snapshot,
                                  jni_monotonic_now_ns()) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_vectorunit_purple_googleplay_MainActivity_nativeIsInputHookInstalled(
    JNIEnv*, jclass) {
  return bbr_is_input_hook_installed() ? JNI_TRUE : JNI_FALSE;
}
