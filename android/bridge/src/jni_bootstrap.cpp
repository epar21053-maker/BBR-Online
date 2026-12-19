#include "bbr/remote_input_bridge.h"

#include <jni.h>
#include <android/log.h>

namespace {
constexpr char kLogTag[] = "BBROnlineBridge";
constexpr std::int32_t kRemoteControllerIndex = 1;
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
