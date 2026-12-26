cmake_minimum_required(VERSION 3.20)
project(TNWatch1 VERSION 0.1.0 LANGUAGES C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_C_COMPILER_ID MATCHES "^(Clang|AppleClang|GNU)$")
  message(FATAL_ERROR "Use Clang, AppleClang or GCC for this development baseline")
endif()
add_compile_options(-Wall -Wextra -Wpedantic -Werror -Wconversion -Wshadow -Wstrict-prototypes)

# Reuse the controlled R-FOS 0.2.0 host kernel baseline unchanged.  R-FOS is
# never edited by this project; its source files are compiled in place.
set(RFOS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../R-FOS" CACHE PATH "Path to controlled R-FOS baseline")
if(NOT EXISTS "${RFOS_ROOT}/include/rfos.h")
  message(FATAL_ERROR "Controlled R-FOS baseline not found at ${RFOS_ROOT}")
endif()
find_package(Threads REQUIRED)

set(RFOS_CORE
  ${RFOS_ROOT}/kernel/core.c
  ${RFOS_ROOT}/kernel/time.c
  ${RFOS_ROOT}/fdir/monitor.c
  ${RFOS_ROOT}/kernel/signal.c
  ${RFOS_ROOT}/kernel/sync.c
  ${RFOS_ROOT}/kernel/queue.c
  ${RFOS_ROOT}/memory/pool.c
  ${RFOS_ROOT}/hal/host.c
)
add_library(rfos_core OBJECT ${RFOS_CORE})
target_include_directories(rfos_core PUBLIC ${RFOS_ROOT}/include PRIVATE ${RFOS_ROOT}/kernel)
target_compile_definitions(rfos_core PRIVATE RF_INJECTION)

add_library(rfos STATIC ${RFOS_ROOT}/ports/host/posix.c)
target_include_directories(rfos PRIVATE ${RFOS_ROOT}/kernel)
target_link_libraries(rfos PUBLIC rfos_core Threads::Threads)
target_compile_definitions(rfos PUBLIC RF_INJECTION)

add_library(tnw STATIC
  src/tnw_crc32.c
  src/tnw_fence.c
  src/tnw_eps.c
  src/tnw_sensors.c
  src/tnw_payload.c
  src/tnw_comm.c
  src/tnw_supervisor.c
)
target_include_directories(tnw PUBLIC include)

enable_testing()
function(tnw_test name)
  add_executable(${name} tests/${name}.c tests/test_util.c)
  target_include_directories(${name} PRIVATE tests)
  target_link_libraries(${name} PRIVATE tnw)
  add_test(NAME ${name} COMMAND ${name})
  set_tests_properties(${name} PROPERTIES TIMEOUT 30)
endfunction()

tnw_test(test_fence)
tnw_test(test_eps)
tnw_test(test_sensors)
tnw_test(test_payload)
tnw_test(test_comm)
tnw_test(test_supervisor)

# Integration test: mission modules run as R-FOS tasks on the host POSIX
# simulation port.  This is host simulation evidence only, not target proof.
add_executable(test_kernel_integration tests/test_kernel_integration.c tests/test_util.c)
target_include_directories(test_kernel_integration PRIVATE tests)
target_link_libraries(test_kernel_integration PRIVATE tnw rfos)
add_test(NAME test_kernel_integration COMMAND test_kernel_integration)
set_tests_properties(test_kernel_integration PROPERTIES TIMEOUT 30)
