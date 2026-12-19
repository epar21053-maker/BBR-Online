#include "bbr/remote_input_bridge.h"

#include <jni.h>
#include <android/log.h>

#include <chrono>
#include <dlfcn.h>

namespace {
constexpr char kLogTag[] = "BBROnlineBridge";
constexpr std::int32_t kRemoteControllerIndex = 1;
void* g_fmod_library_handle = nullptr;

bool initialize_fmod_jni(JavaVM* vm) noexcept {
  // libmain.so declares libfmod.so as DT_NEEDED, so it should already be
  // mapped after SDLActivity.onCreate() has loaded the main game library.
  g_fmod_library_handle = dlopen("libfmod.so", RTLD_NOW | RTLD_NOLOAD);
  if (g_fmod_library_handle == nullptr) {
    __android_log_print(ANDROID_LOG_ERROR, kLogTag,
                        "libfmod.so is not already loaded: %s", dlerror());
    return false;
  }

  using FmodJniOnLoad = jint (*)(JavaVM*, void*);
  auto fmod_on_load = reinterpret_cast<FmodJniOnLoad>(
      dlsym(g_fmod_library_handle, "JNI_OnLoad"));
  if (fmod_on_load == nullptr) {
    __android_log_print(ANDROID_LOG_ERROR, kLogTag,
                        "libfmod.so has no exported JNI_OnLoad: %s", dlerror());
    return false;
  }

  const jint version = fmod_on_load(vm, nullptr);
  if (version != JNI_VERSION_1_6 && version != JNI_VERSION_1_4 &&
      version != JNI_VERSION_1_2) {
    __android_log_print(ANDROID_LOG_ERROR, kLogTag,
                        "FMOD JNI_OnLoad rejected VM, returned 0x%x", version);
    return false;
  }

  __android_log_print(ANDROID_LOG_INFO, kLogTag,
                      "Forwarded JNI_OnLoad to already-loaded libfmod.so");
  return true;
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

  const bool installed =
      bbr_install_loaded_dobby_input_hook(kRemoteControllerIndex);

  if (installed) {
    __android_log_print(ANDROID_LOG_INFO, kLogTag,
                        "Input hook installed for inspected BBR1 build; remote slot=%d",
                        kRemoteControllerIndex);
  } else {
    __android_log_print(ANDROID_LOG_ERROR, kLogTag,
                        "Input hook not installed: libmain.so not loaded, Build ID mismatch, or DobbyHook failed");
  }

  // Keep the bridge load successful even when the game module is not ready.
  // A later explicit bootstrap call will be needed in that case.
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
