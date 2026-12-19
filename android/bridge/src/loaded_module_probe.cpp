#include "bbr/remote_input_bridge.h"

#include <elf.h>
#include <link.h>

#include <cstdint>
#include <cstring>
#include <limits>

namespace bbr {
namespace {

constexpr std::size_t align4(std::size_t value) noexcept {
  return (value + 3U) & ~std::size_t{3U};
}

struct ModuleSearch {
  LoadedGameModuleInfo result{};
  bool found = false;
};

int inspect_module(dl_phdr_info* info, std::size_t, void* opaque) {
  if (info == nullptr || opaque == nullptr || info->dlpi_name == nullptr) return 0;

  const char* path = info->dlpi_name;
  const char* slash = std::strrchr(path, '/');
  const char* basename = slash == nullptr ? path : slash + 1;
  if (std::strcmp(basename, "libmain.so") != 0) return 0;

  auto* search = static_cast<ModuleSearch*>(opaque);
  const auto load_bias = static_cast<std::uintptr_t>(info->dlpi_addr);

  for (std::size_t i = 0; i < info->dlpi_phnum; ++i) {
    const auto& note = info->dlpi_phdr[i];
    if (note.p_type != PT_NOTE || note.p_memsz == 0) continue;
    if (note.p_vaddr > std::numeric_limits<std::uintptr_t>::max() - load_bias) continue;

    const auto note_address = load_bias + static_cast<std::uintptr_t>(note.p_vaddr);
    if (note.p_memsz > std::numeric_limits<std::uintptr_t>::max() - note_address) continue;
    const auto note_end = note_address + static_cast<std::uintptr_t>(note.p_memsz);

    bool readable_load_segment = false;
    for (std::size_t j = 0; j < info->dlpi_phnum; ++j) {
      const auto& load = info->dlpi_phdr[j];
      if (load.p_type != PT_LOAD || (load.p_flags & PF_R) == 0) continue;
      if (load.p_vaddr > std::numeric_limits<std::uintptr_t>::max() - load_bias) continue;
      const auto load_start = load_bias + static_cast<std::uintptr_t>(load.p_vaddr);
      if (load.p_memsz > std::numeric_limits<std::uintptr_t>::max() - load_start) continue;
      const auto load_end = load_start + static_cast<std::uintptr_t>(load.p_memsz);
      if (note_address >= load_start && note_end <= load_end) {
        readable_load_segment = true;
        break;
      }
    }
    if (!readable_load_segment) continue;

    char build_id[65]{};
    if (parse_gnu_build_id_note(
            reinterpret_cast<const void*>(note_address),
            static_cast<std::size_t>(note.p_memsz),
            build_id, sizeof(build_id))) {
      search->result.load_bias = load_bias;
      std::memcpy(search->result.build_id, build_id, sizeof(build_id));
      search->found = true;
      return 1;
    }
  }

  return 1;  // Found libmain.so, but no valid GNU Build ID was readable.
}

}  // namespace

bool parse_gnu_build_id_note(const void* note_data,
                             std::size_t note_size,
                             char* out,
                             std::size_t out_size) noexcept {
  if (out != nullptr && out_size > 0) out[0] = '\0';
  if (note_data == nullptr || out == nullptr || out_size < 3) return false;

  const auto* bytes = static_cast<const std::uint8_t*>(note_data);
  std::size_t offset = 0;

  while (offset <= note_size && note_size - offset >= sizeof(Elf64_Nhdr)) {
    Elf64_Nhdr header{};
    std::memcpy(&header, bytes + offset, sizeof(header));
    offset += sizeof(header);

    const auto name_size = static_cast<std::size_t>(header.n_namesz);
    const auto desc_size = static_cast<std::size_t>(header.n_descsz);
    const auto padded_name = align4(name_size);
    const auto padded_desc = align4(desc_size);

    if (padded_name > note_size - offset) return false;
    const auto* name = bytes + offset;
    offset += padded_name;

    if (padded_desc > note_size - offset) return false;
    const auto* desc = bytes + offset;
    offset += padded_desc;

    if (header.n_type != NT_GNU_BUILD_ID || name_size < 4 ||
        std::memcmp(name, "GNU", 3) != 0 || desc_size == 0) {
      continue;
    }

    if (desc_size > 32 || out_size < desc_size * 2 + 1) return false;
    constexpr char hex[] = "0123456789abcdef";
    for (std::size_t i = 0; i < desc_size; ++i) {
      out[i * 2] = hex[desc[i] >> 4];
      out[i * 2 + 1] = hex[desc[i] & 0x0F];
    }
    out[desc_size * 2] = '\0';
    return true;
  }

  return false;
}

bool find_loaded_bbr1_module(LoadedGameModuleInfo& out) noexcept {
  out = {};
  ModuleSearch search{};
  dl_iterate_phdr(inspect_module, &search);
  if (!search.found) return false;
  out = search.result;
  return true;
}

}  // namespace bbr

extern "C" bool bbr_install_loaded_game_hook(
    std::int32_t remote_controller_index,
    bbr::HookBackendFn install_hook) noexcept {
  bbr::LoadedGameModuleInfo module;
  if (!bbr::find_loaded_bbr1_module(module)) return false;

  return bbr_install_input_update_hook(
      module.load_bias, module.build_id, remote_controller_index, install_hook);
}
