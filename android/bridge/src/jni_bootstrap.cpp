#include "bbr/remote_input_bridge.h"

#include <jni.h>
#include <android/log.h>

#include <chrono>

namespace {
constexpr char kLogTag[] = "BBROnlineBridge";
constexpr std::int32_t kRemoteControllerIndex = 1;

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
