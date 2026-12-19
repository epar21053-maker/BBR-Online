#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>

namespace bbr {

struct RemoteInputSnapshot {
  float steering = 0.0F;
  float direct_steering = 0.0F;
  float throttle = 0.0F;
  float brake = 0.0F;
  float power_up = 0.0F;
  bool power_slide = false;
  bool use_ability = false;
};

class RemoteInputBuffer {
 public:
  // The receiver must publish a complete snapshot, not an action delta.
  bool publish(const RemoteInputSnapshot& snapshot,
               std::uint64_t received_at_ns) noexcept;

  // Returns false and supplies a neutral snapshot if no recent packet exists.
  bool read_fresh(std::uint64_t now_ns,
                  std::uint64_t max_age_ns,
                  RemoteInputSnapshot& out) const noexcept;

 private:
  static std::uint32_t float_bits(float value) noexcept;
  static float bits_float(std::uint32_t value) noexcept;
  static bool valid(const RemoteInputSnapshot& snapshot) noexcept;

  // Single-writer serialization; readers never take this mutex.
  mutable std::mutex writer_mutex_;
  std::atomic<std::uint64_t> sequence_{0};
  std::atomic<std::uint32_t> steering_{0};
  std::atomic<std::uint32_t> direct_steering_{0};
  std::atomic<std::uint32_t> throttle_{0};
  std::atomic<std::uint32_t> brake_{0};
  std::atomic<std::uint32_t> power_up_{0};
  std::atomic<std::uint8_t> power_slide_{0};
  std::atomic<std::uint8_t> use_ability_{0};
  std::atomic<std::uint64_t> received_at_ns_{0};
};

using AddFloatActionFn = void (*)(void* manager, std::int32_t controller_index,
                                  const char* action_name, float value);
using SetButtonActionFn = void (*)(void* manager, std::int32_t controller_index,
                                   const char* action_name);

// Compatible with hook APIs that return the trampoline/original function.
using HookBackendFn = int (*)(void* target, void* replacement, void** original);
using InputUpdateFn = void (*)(void* manager, float delta_time);

struct LoadedGameModuleInfo {
  std::uintptr_t load_bias = 0;
  char build_id[65]{};
};

struct NativeInputApi {
  AddFloatActionFn add_float_action = nullptr;
  SetButtonActionFn set_button_action = nullptr;
  std::int32_t remote_controller_index = 1;
  std::uintptr_t module_base = 0;
};

// This bridge is intentionally pinned to the inspected BBR1 ARM64 build.
inline constexpr char kTargetBuildId[] = "227943f23e818c588b4f626bc2eeb84e";
inline constexpr std::uintptr_t kAddFloatActionOffset = 0x516AEC;
inline constexpr std::uintptr_t kSetButtonActionOffset = 0x516A60;
inline constexpr std::uintptr_t kInputManagerUpdateOffset = 0x515C40;
inline constexpr std::uint64_t kInputFreshnessTimeoutNs = 200'000'000ULL;

// Resolves only the two verified internal methods for the exact target build.
// module_base must be the runtime load base of libmain.so, not a file offset.
bool resolve_native_input_api(std::uintptr_t module_base,
                              const char* build_id,
                              std::int32_t remote_controller_index,
                              NativeInputApi& out) noexcept;

// Parses a PT_NOTE payload and extracts NT_GNU_BUILD_ID as lowercase hex.
bool parse_gnu_build_id_note(const void* note_data,
                             std::size_t note_size,
                             char* out,
                             std::size_t out_size) noexcept;

// Finds a currently loaded module whose basename is libmain.so.
bool find_loaded_bbr1_module(LoadedGameModuleInfo& out) noexcept;

// Applies one full remote snapshot. Call only from the game-thread hook,
// immediately before the original VuInputManagerImpl update routine.
void apply_remote_input(void* manager,
                        const RemoteInputSnapshot& snapshot,
                        const NativeInputApi& api) noexcept;

}  // namespace bbr

extern "C" {

// The Android/network layer should merge partial WebSocket action deltas into
// a full snapshot before publishing it. received_at_ns must use a monotonic clock.
bool bbr_publish_remote_input(const bbr::RemoteInputSnapshot* snapshot,
                              std::uint64_t received_at_ns) noexcept;

// JNI entry point intended for a patched MainActivity declaration:
// nativePublishRemoteInput(FFFFFZZ)Z.


// Call this from a verified hook at the entry of libmain.so + 0x515C40,
// before invoking the original function. Do not call from the network thread.
void bbr_before_input_manager_update(void* manager,
                                     std::uint64_t now_ns) noexcept;

bool bbr_is_input_hook_installed() noexcept;

// Configure once after libmain.so has loaded and its build ID has been checked.
bool bbr_configure_native_input(std::uintptr_t module_base,
                                const char* build_id,
                                std::int32_t remote_controller_index) noexcept;

// Installs a pre-update detour at libmain.so + 0x515C40 using a compatible
// backend (for example DobbyHook). Intended to run during game startup.
bool bbr_install_input_update_hook(std::uintptr_t module_base,
                                   const char* build_id,
                                   std::int32_t remote_controller_index,
                                   bbr::HookBackendFn install_hook) noexcept;

// Finds libmain.so, verifies its GNU Build ID and installs the supplied hook.
bool bbr_install_loaded_game_hook(std::int32_t remote_controller_index,
                                  bbr::HookBackendFn install_hook) noexcept;

#if defined(BBR_WITH_DOBBY)
// Available only when CMake option BBR_WITH_DOBBY is enabled.
bool bbr_install_dobby_input_hook(std::uintptr_t module_base,
                                  const char* build_id,
                                  std::int32_t remote_controller_index) noexcept;
bool bbr_install_loaded_dobby_input_hook(
    std::int32_t remote_controller_index) noexcept;
#endif

}
