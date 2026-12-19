if(NOT DEFINED DOBBY_SOURCE_DIR OR NOT EXISTS "${DOBBY_SOURCE_DIR}/source/Backend/UserMode/PlatformUtil/Linux/ProcessRuntime.cc")
  message(FATAL_ERROR "Dobby source directory is missing or invalid")
endif()

set(process_runtime "${DOBBY_SOURCE_DIR}/source/Backend/UserMode/PlatformUtil/Linux/ProcessRuntime.cc")
file(READ "${process_runtime}" source)

string(FIND "${source}" "return (a.start < b.start);" comparator_pos)
if(comparator_pos EQUAL -1)
  message(FATAL_ERROR "Pinned Dobby ProcessRuntime comparator did not match; review the compatibility patch")
endif()

string(FIND "${source}" "module.load_address" legacy_field_pos)
if(legacy_field_pos EQUAL -1)
  message(FATAL_ERROR "Pinned Dobby RuntimeModule field did not match; review the compatibility patch")
endif()

string(REPLACE "return (a.start < b.start);" "return (a.start() < b.start());" source "${source}")
string(REPLACE "module.load_address" "module.base" source "${source}")

string(FIND "${source}" "module.load_address" remaining_legacy_field)
if(NOT remaining_legacy_field EQUAL -1)
  message(FATAL_ERROR "Dobby ProcessRuntime compatibility patch was incomplete")
endif()

file(WRITE "${process_runtime}" "${source}")
message(STATUS "Applied local Dobby ProcessRuntime compatibility patch")
