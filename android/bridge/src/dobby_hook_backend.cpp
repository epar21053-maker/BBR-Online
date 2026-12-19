#include "bbr/remote_input_bridge.h"

#include <dobby.h>

namespace {

int dobby_hook_backend(void* target, void* replacement, void** original) {
  return DobbyHook(target, replacement, original);
}

}  // namespace

extern "C" bool bbr_install_dobby_input_hook(
    std::uintptr_t module_base,
    const char* build_id,
    std::int32_t remote_controller_index) noexcept {
  return bbr_install_input_update_hook(module_base, build_id,
                                       remote_controller_index,
                                       dobby_hook_backend);
}

extern "C" bool bbr_install_loaded_dobby_input_hook(
    std::int32_t remote_controller_index) noexcept {
  return bbr_install_loaded_game_hook(remote_controller_index,
                                      dobby_hook_backend);
}
