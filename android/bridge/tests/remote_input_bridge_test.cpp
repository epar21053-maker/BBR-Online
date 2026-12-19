#include "bbr/remote_input_bridge.h"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <vector>
#include <elf.h>
#include <vector>

namespace {

struct RecordedCall {
  std::string action;
  float value = 0.0F;
  bool button = false;
  int index = -1;
};

std::vector<RecordedCall> g_calls;

void fake_add_float(void*, std::int32_t index, const char* action, float value) {
  g_calls.push_back({action, value, false, index});
}

void fake_set_button(void*, std::int32_t index, const char* action) {
  g_calls.push_back({action, 1.0F, true, index});
}


void test_gnu_build_id_note_parser() {
  const Elf64_Nhdr header{4U, 16U, NT_GNU_BUILD_ID};
  const char owner[4] = {'G', 'N', 'U', '\\0'};
  const std::uint8_t build_id[16] = {
      0x22, 0x79, 0x43, 0xF2, 0x3E, 0x81, 0x8C, 0x58,
      0x8B, 0x4F, 0x62, 0x6B, 0xC2, 0xEE, 0xB8, 0x4E};

  std::vector<std::uint8_t> note(sizeof(header) + sizeof(owner) + sizeof(build_id));
  std::memcpy(note.data(), &header, sizeof(header));
  std::memcpy(note.data() + sizeof(header), owner, sizeof(owner));
  std::memcpy(note.data() + sizeof(header) + sizeof(owner),
              build_id, sizeof(build_id));

  char output[65]{};
  assert(bbr::parse_gnu_build_id_note(
      note.data(), note.size(), output, sizeof(output)));
  assert(std::string(output) == bbr::kTargetBuildId);

  assert(!bbr::parse_gnu_build_id_note(
      note.data(), note.size() - 1, output, sizeof(output)));
  assert(output[0] == '\\0');

  char too_small[8]{};
  assert(!bbr::parse_gnu_build_id_note(
      note.data(), note.size(), too_small, sizeof(too_small)));
}

void test_buffer_round_trip_and_timeout() {
  bbr::RemoteInputBuffer buffer;
  bbr::RemoteInputSnapshot input;
  input.steering = 0.25F;
  input.direct_steering = -0.5F;
  input.throttle = 0.9F;
  input.brake = 0.0F;
  input.power_up = 0.4F;
  input.power_slide = true;
  input.use_ability = false;

  assert(buffer.publish(input, 1'000'000'000ULL));

  bbr::RemoteInputSnapshot output;
  assert(buffer.read_fresh(1'100'000'000ULL, 200'000'000ULL, output));
  assert(std::fabs(output.steering - 0.25F) < 0.0001F);
  assert(std::fabs(output.direct_steering + 0.5F) < 0.0001F);
  assert(std::fabs(output.throttle - 0.9F) < 0.0001F);
  assert(output.power_slide);
  assert(!output.use_ability);

  assert(!buffer.read_fresh(1'300'000'001ULL, 200'000'000ULL, output));
  assert(output.steering == 0.0F);
  assert(!output.power_slide);
}

void test_invalid_values_are_rejected() {
  bbr::RemoteInputBuffer buffer;
  bbr::RemoteInputSnapshot input;
  input.steering = 1.01F;
  assert(!buffer.publish(input, 1'000'000ULL));

  input.steering = std::numeric_limits<float>::quiet_NaN();
  assert(!buffer.publish(input, 2'000'000ULL));

  input.steering = 0.2F;
  assert(!buffer.publish(input, 0));
}

void test_native_api_requires_exact_build_and_valid_slot() {
  bbr::NativeInputApi api;
  assert(!bbr::resolve_native_input_api(0x10000000ULL, "wrong-build", 1, api));
  assert(!bbr::resolve_native_input_api(0x10000000ULL, bbr::kTargetBuildId, 8, api));
  assert(bbr::resolve_native_input_api(0x10000000ULL, bbr::kTargetBuildId, 1, api));
  assert(api.module_base == 0x10000000ULL);
  assert(reinterpret_cast<std::uintptr_t>(api.add_float_action) ==
         0x10000000ULL + bbr::kAddFloatActionOffset);
  assert(reinterpret_cast<std::uintptr_t>(api.set_button_action) ==
         0x10000000ULL + bbr::kSetButtonActionOffset);
}


void* g_hook_target = nullptr;
void* g_hook_replacement = nullptr;
bool g_hook_backend_called = false;

void fake_original_update(void*, float) {}

int fake_hook_success(void* target, void* replacement, void** original) {
  g_hook_backend_called = true;
  g_hook_target = target;
  g_hook_replacement = replacement;
  if (original == nullptr) return -1;
  *original = reinterpret_cast<void*>(&fake_original_update);
  return 0;
}

int fake_hook_failure(void*, void*, void**) {
  g_hook_backend_called = true;
  return -1;
}

void test_hook_install_checks_build_and_target_address() {
  constexpr std::uintptr_t kBase = 0x71000000ULL;
  g_hook_target = nullptr;
  g_hook_replacement = nullptr;
  g_hook_backend_called = false;

  assert(!bbr_install_input_update_hook(
      kBase, "wrong-build", 1, fake_hook_success));
  assert(!g_hook_backend_called);

  assert(!bbr_install_input_update_hook(
      kBase, bbr::kTargetBuildId, 8, fake_hook_success));
  assert(!g_hook_backend_called);

  assert(!bbr_install_input_update_hook(
      kBase, bbr::kTargetBuildId, 1, nullptr));
  assert(!g_hook_backend_called);

  assert(bbr_install_input_update_hook(
      kBase, bbr::kTargetBuildId, 1, fake_hook_success));
  assert(g_hook_backend_called);
  assert(reinterpret_cast<std::uintptr_t>(g_hook_target) ==
         kBase + bbr::kInputManagerUpdateOffset);
  assert(g_hook_replacement != nullptr);
}

void test_hook_backend_failure_is_reported() {
  g_hook_backend_called = false;
  assert(!bbr_install_input_update_hook(
      0x72000000ULL, bbr::kTargetBuildId, 2, fake_hook_failure));
  assert(g_hook_backend_called);
}

void test_apply_uses_game_action_names_and_relatches_buttons() {
  g_calls.clear();
  bbr::NativeInputApi api;
  api.add_float_action = fake_add_float;
  api.set_button_action = fake_set_button;
  api.remote_controller_index = 1;

  bbr::RemoteInputSnapshot input;
  input.steering = -0.2F;
  input.direct_steering = 0.1F;
  input.throttle = 0.8F;
  input.brake = 0.0F;
  input.power_up = 1.0F;
  input.power_slide = true;
  input.use_ability = true;

  int fake_manager = 0;
  bbr::apply_remote_input(&fake_manager, input, api);
  assert(g_calls.size() == 7);
  assert(g_calls[0].action == "Steering" && g_calls[0].index == 1);
  assert(g_calls[1].action == "DirectSteering");
  assert(g_calls[2].action == "Throttle");
  assert(g_calls[3].action == "Brake");
  assert(g_calls[4].action == "PowerUp");
  assert(g_calls[5].action == "PowerSlide" && g_calls[5].button);
  assert(g_calls[6].action == "UseAbility" && g_calls[6].button);

  g_calls.clear();
  input.power_slide = false;
  input.use_ability = false;
  bbr::apply_remote_input(&fake_manager, input, api);
  assert(g_calls.size() == 5);  // no new button latch when released
}

}  // namespace

int main() {
  test_gnu_build_id_note_parser();
  test_buffer_round_trip_and_timeout();
  test_invalid_values_are_rejected();
  test_native_api_requires_exact_build_and_valid_slot();
  test_hook_install_checks_build_and_target_address();
  test_hook_backend_failure_is_reported();
  test_apply_uses_game_action_names_and_relatches_buttons();
  return 0;
}
