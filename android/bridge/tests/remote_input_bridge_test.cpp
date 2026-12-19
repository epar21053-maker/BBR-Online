#include "bbr/remote_input_bridge.h"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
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
  test_buffer_round_trip_and_timeout();
  test_invalid_values_are_rejected();
  test_native_api_requires_exact_build_and_valid_slot();
  test_apply_uses_game_action_names_and_relatches_buttons();
  return 0;
}
