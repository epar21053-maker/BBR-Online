#include "bbr/remote_input_bridge.h"

#include <chrono>
#include <cmath>
#include <cstring>

namespace bbr {
namespace {

bool valid_float(float value) noexcept {
  return std::isfinite(value) && value >= -1.0F && value <= 1.0F;
}

bool valid_snapshot(const RemoteInputSnapshot& snapshot) noexcept {
  return valid_float(snapshot.steering) &&
         valid_float(snapshot.direct_steering) &&
         valid_float(snapshot.throttle) &&
         valid_float(snapshot.brake) &&
         valid_float(snapshot.power_up);
}

constexpr char kSteering[] = "Steering";
constexpr char kDirectSteering[] = "DirectSteering";
constexpr char kThrottle[] = "Throttle";
constexpr char kBrake[] = "Brake";
constexpr char kPowerUp[] = "PowerUp";
constexpr char kPowerSlide[] = "PowerSlide";
constexpr char kUseAbility[] = "UseAbility";

}  // namespace

std::uint32_t RemoteInputBuffer::float_bits(float value) noexcept {
  std::uint32_t bits = 0;
  static_assert(sizeof(bits) == sizeof(value), "float must be 32-bit");
  std::memcpy(&bits, &value, sizeof(bits));
  return bits;
}

float RemoteInputBuffer::bits_float(std::uint32_t value) noexcept {
  float result = 0.0F;
  std::memcpy(&result, &value, sizeof(result));
  return result;
}

bool RemoteInputBuffer::valid(const RemoteInputSnapshot& snapshot) noexcept {
  return valid_float(snapshot.steering) &&
         valid_float(snapshot.direct_steering) &&
         valid_float(snapshot.throttle) &&
         valid_float(snapshot.brake) &&
         valid_float(snapshot.power_up);
}

bool RemoteInputBuffer::publish(const RemoteInputSnapshot& snapshot,
                                std::uint64_t received_at_ns) noexcept {
  if (!valid(snapshot) || received_at_ns == 0) return false;

  std::lock_guard<std::mutex> lock(writer_mutex_);
  const auto current = sequence_.load(std::memory_order_seq_cst);
  sequence_.store(current + 1, std::memory_order_seq_cst);  // odd = write active

  steering_.store(float_bits(snapshot.steering), std::memory_order_seq_cst);
  direct_steering_.store(float_bits(snapshot.direct_steering), std::memory_order_seq_cst);
  throttle_.store(float_bits(snapshot.throttle), std::memory_order_seq_cst);
  brake_.store(float_bits(snapshot.brake), std::memory_order_seq_cst);
  power_up_.store(float_bits(snapshot.power_up), std::memory_order_seq_cst);
  power_slide_.store(snapshot.power_slide ? 1 : 0, std::memory_order_seq_cst);
  use_ability_.store(snapshot.use_ability ? 1 : 0, std::memory_order_seq_cst);
  received_at_ns_.store(received_at_ns, std::memory_order_seq_cst);

  sequence_.store(current + 2, std::memory_order_seq_cst);  // even = stable
  return true;
}

bool RemoteInputBuffer::read_fresh(std::uint64_t now_ns,
                                   std::uint64_t max_age_ns,
                                   RemoteInputSnapshot& out) const noexcept {
  out = {};
  for (int attempt = 0; attempt < 8; ++attempt) {
    const auto before = sequence_.load(std::memory_order_seq_cst);
    if ((before & 1U) != 0U) continue;
    if (before == 0) return false;

    RemoteInputSnapshot candidate;
    candidate.steering = bits_float(steering_.load(std::memory_order_seq_cst));
    candidate.direct_steering = bits_float(direct_steering_.load(std::memory_order_seq_cst));
    candidate.throttle = bits_float(throttle_.load(std::memory_order_seq_cst));
    candidate.brake = bits_float(brake_.load(std::memory_order_seq_cst));
    candidate.power_up = bits_float(power_up_.load(std::memory_order_seq_cst));
    candidate.power_slide = power_slide_.load(std::memory_order_seq_cst) != 0;
    candidate.use_ability = use_ability_.load(std::memory_order_seq_cst) != 0;
    const auto received = received_at_ns_.load(std::memory_order_seq_cst);

    const auto after = sequence_.load(std::memory_order_seq_cst);
    if (before != after || (after & 1U) != 0U) continue;

    if (received == 0 || now_ns < received || now_ns - received > max_age_ns) {
      return false;
    }
    out = candidate;
    return true;
  }
  return false;
}

bool resolve_native_input_api(std::uintptr_t module_base,
                              const char* build_id,
                              std::int32_t remote_controller_index,
                              NativeInputApi& out) noexcept {
  out = {};
  if (module_base == 0 || build_id == nullptr) return false;
  if (std::strcmp(build_id, kTargetBuildId) != 0) return false;
  if (remote_controller_index < 0 || remote_controller_index > 7) return false;

  out.add_float_action = reinterpret_cast<AddFloatActionFn>(
      module_base + kAddFloatActionOffset);
  out.set_button_action = reinterpret_cast<SetButtonActionFn>(
      module_base + kSetButtonActionOffset);
  out.remote_controller_index = remote_controller_index;
  out.module_base = module_base;
  return true;
}

void apply_remote_input(void* manager,
                        const RemoteInputSnapshot& snapshot,
                        const NativeInputApi& api) noexcept {
  if (manager == nullptr || api.add_float_action == nullptr ||
      api.set_button_action == nullptr ||
      api.remote_controller_index < 0 || api.remote_controller_index > 7 ||
      !valid_snapshot(snapshot)) {
    return;
  }

  const auto index = api.remote_controller_index;
  api.add_float_action(manager, index, kSteering, snapshot.steering);
  api.add_float_action(manager, index, kDirectSteering, snapshot.direct_steering);
  api.add_float_action(manager, index, kThrottle, snapshot.throttle);
  api.add_float_action(manager, index, kBrake, snapshot.brake);
  api.add_float_action(manager, index, kPowerUp, snapshot.power_up);

  // The native setter is a one-update latch. Relatch every update while held.
  if (snapshot.power_slide) api.set_button_action(manager, index, kPowerSlide);
  if (snapshot.use_ability) api.set_button_action(manager, index, kUseAbility);
}

}  // namespace bbr

namespace {
bbr::RemoteInputBuffer g_remote_input;
bbr::NativeInputApi g_native_api;
std::atomic<bool> g_native_api_ready{false};
std::atomic<bool> g_hook_installed{false};
std::atomic<bbr::InputUpdateFn> g_original_input_update{nullptr};

std::uint64_t monotonic_now_ns() noexcept {
  const auto now = std::chrono::steady_clock::now().time_since_epoch();
  return static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());
}

void input_update_detour(void* manager, float delta_time) noexcept {
  const auto original = g_original_input_update.load(std::memory_order_acquire);
  if (original == nullptr) return;

  bbr_before_input_manager_update(manager, monotonic_now_ns());
  original(manager, delta_time);
}
}

extern "C" bool bbr_publish_remote_input(
    const bbr::RemoteInputSnapshot* snapshot,
    std::uint64_t received_at_ns) noexcept {
  if (snapshot == nullptr) return false;
  return g_remote_input.publish(*snapshot, received_at_ns);
}

extern "C" bool bbr_configure_native_input(
    std::uintptr_t module_base,
    const char* build_id,
    std::int32_t remote_controller_index) noexcept {
  bbr::NativeInputApi api;
  if (!bbr::resolve_native_input_api(module_base, build_id,
                                     remote_controller_index, api)) {
    g_native_api_ready.store(false, std::memory_order_seq_cst);
    return false;
  }
  g_native_api = api;
  g_native_api_ready.store(true, std::memory_order_seq_cst);
  return true;
}

extern "C" bool bbr_install_input_update_hook(
    std::uintptr_t module_base,
    const char* build_id,
    std::int32_t remote_controller_index,
    bbr::HookBackendFn install_hook) noexcept {
  if (install_hook == nullptr) return false;

  bbr::NativeInputApi api;
  if (!bbr::resolve_native_input_api(module_base, build_id,
                                     remote_controller_index, api)) {
    return false;
  }

  void* original = nullptr;
  const auto target = reinterpret_cast<void*>(
      module_base + bbr::kInputManagerUpdateOffset);
  const int result = install_hook(
      target, reinterpret_cast<void*>(&input_update_detour), &original);
  if (result != 0 || original == nullptr) return false;

  g_native_api = api;
  g_original_input_update.store(
      reinterpret_cast<bbr::InputUpdateFn>(original), std::memory_order_release);
  g_native_api_ready.store(true, std::memory_order_release);
  g_hook_installed.store(true, std::memory_order_release);
  return true;
}

extern "C" bool bbr_is_input_hook_installed() noexcept {
  return g_hook_installed.load(std::memory_order_acquire);
}

extern "C" void bbr_before_input_manager_update(
    void* manager,
    std::uint64_t now_ns) noexcept {
  if (!g_native_api_ready.load(std::memory_order_seq_cst) || manager == nullptr) {
    return;
  }

  bbr::RemoteInputSnapshot snapshot;
  const bool fresh = g_remote_input.read_fresh(
      now_ns, bbr::kInputFreshnessTimeoutNs, snapshot);
  if (!fresh) snapshot = {};  // neutral input releases held buttons on next update
  bbr::apply_remote_input(manager, snapshot, g_native_api);
}
