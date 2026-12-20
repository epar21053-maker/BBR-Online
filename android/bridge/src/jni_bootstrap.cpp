#include "bbr/remote_input_bridge.h"

#include <jni.h>
#include <android/log.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <dlfcn.h>
#include <thread>

namespace {
constexpr char kLogTag[] = "BBROnlineBridge";
constexpr std::int32_t kRemoteControllerIndex = 1;
constexpr int kHookRetryCount = 100;
constexpr auto kHookRetryDelay = std::chrono::milliseconds(50);
void* g_fmod_library_handle = nullptr;
std::atomic<bool> g_hook_retry_started{false};
JavaVM* g_java_vm = nullptr;

void show_status_toast(const char* message) noexcept {
  if (g_java_vm == nullptr || message == nullptr) return;
  JNIEnv* env = nullptr;
  bool attached = false;
  const jint state = g_java_vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
  if (state == JNI_EDETACHED) {
    if (g_java_vm->AttachCurrentThread(&env, nullptr) != JNI_OK || env == nullptr) return;
    attached = true;
  } else if (state != JNI_OK || env == nullptr) {
    return;
  }

  jclass activity_thread = env->FindClass("android/app/ActivityThread");
  jmethodID current_application = activity_thread == nullptr ? nullptr :
      env->GetStaticMethodID(activity_thread, "currentApplication",
                             "()Landroid/app/Application;");
  jobject application = current_application == nullptr ? nullptr :
      env->CallStaticObjectMethod(activity_thread, current_application);
  jclass toast_class = env->FindClass("android/widget/Toast");
  jmethodID make_text = toast_class == nullptr ? nullptr :
      env->GetStaticMethodID(toast_class, "makeText",
          "(Landroid/content/Context;Ljava/lang/CharSequence;I)Landroid/widget/Toast;");
  if (application != nullptr && make_text != nullptr) {
    jstring text = env->NewStringUTF(message);
    jobject toast = text == nullptr ? nullptr :
        env->CallStaticObjectMethod(toast_class, make_text, application, text, 1);
    if (toast != nullptr) {
      jmethodID show = env->GetMethodID(toast_class, "show", "()V");
      if (show != nullptr) env->CallVoidMethod(toast, show);
      env->DeleteLocalRef(toast);
    }
    if (text != nullptr) env->DeleteLocalRef(text);
  }
  if (env->ExceptionCheck()) env->ExceptionClear();
  if (toast_class != nullptr) env->DeleteLocalRef(toast_class);
  if (application != nullptr) env->DeleteLocalRef(application);
  if (activity_thread != nullptr) env->DeleteLocalRef(activity_thread);
  if (attached) g_java_vm->DetachCurrentThread();
}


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

void retry_input_hook() noexcept {
  for (int attempt = 1; attempt <= kHookRetryCount; ++attempt) {
    if (bbr_is_input_hook_installed()) {
      __android_log_print(ANDROID_LOG_INFO, kLogTag,
                          "Input hook already installed; remote slot=%d",
                          kRemoteControllerIndex);
      return;
    }

    if (bbr_install_loaded_dobby_input_hook(kRemoteControllerIndex)) {
      __android_log_print(ANDROID_LOG_INFO, kLogTag,
                          "Input hook installed after %d attempt(s); remote slot=%d",
                          attempt, kRemoteControllerIndex);
      show_status_toast("BBR Online: native input hook active");
      return;
    }

    if (attempt == 1 || attempt % 10 == 0) {
      __android_log_print(ANDROID_LOG_INFO, kLogTag,
                          "Waiting for inspected libmain.so / input hook (%d/%d)",
                          attempt, kHookRetryCount);
    }
    std::this_thread::sleep_for(kHookRetryDelay);
  }

  __android_log_print(ANDROID_LOG_ERROR, kLogTag,
                      "Input hook was not installed after bounded retry window");
  show_status_toast("BBR Online: input hook failed (diagnostic build)");
}

void start_input_hook_retry() noexcept {
  bool expected = false;
  if (!g_hook_retry_started.compare_exchange_strong(
          expected, true, std::memory_order_acq_rel)) {
    return;
  }

  try {
    std::thread(retry_input_hook).detach();
  } catch (...) {
    g_hook_retry_started.store(false, std::memory_order_release);
    __android_log_print(ANDROID_LOG_ERROR, kLogTag,
                        "Could not start input-hook retry worker");
  }
}

std::uint64_t jni_monotonic_now_ns() noexcept {
  const auto now = std::chrono::steady_clock::now().time_since_epoch();
  return static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());
}
}  // namespace

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {
  if (vm == nullptr) return JNI_ERR;
  g_java_vm = vm;

  JNIEnv* env = nullptr;
  if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK ||
      env == nullptr) {
    return JNI_ERR;
  }

  // The DEX startup patch reuses the original System.loadLibrary("fmod")
  // call to load this bridge. Preserve FMOD's JNI registrations explicitly.
  if (!initialize_fmod_jni(vm)) return JNI_ERR;

  // SDLActivity normally loads libmain.so before the subclass loads this
  // bridge, but use a bounded retry in case module visibility is delayed.
  // The detour itself is installed once the exact ELF Build ID is observed.
  start_input_hook_retry();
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
