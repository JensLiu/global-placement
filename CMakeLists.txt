cmake_minimum_required(VERSION 3.24)
project(global_placement LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Application libraries are static; the operating-system C/C++ runtime may be
# shared. Dependency sources can be reused from the existing OpenROAD cache.
set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build static application libraries" FORCE)
set(GP_DEPENDENCY_CACHE "" CACHE PATH
    "Existing OpenROAD Bazel external directory containing dependency sources")
# OpenMP supports both first-party parallel code and Eigen's eligible kernels.
find_package(OpenMP REQUIRED COMPONENTS CXX)
add_library(placement_openmp INTERFACE)
target_link_libraries(placement_openmp INTERFACE OpenMP::OpenMP_CXX)
add_subdirectory(src/libs)

add_library(placement_database STATIC src/database/module_ref.cpp
                                      src/database/module_registry.cpp
                                      src/database/net_ref.cpp)
target_include_directories(placement_database PUBLIC src)
target_link_libraries(placement_database PUBLIC opendb_core)
target_compile_options(placement_database PRIVATE -Wall -Wextra -Wpedantic)

# Optional observational trace support; the numerical solver has no JSON logic.
add_library(placement_tracer STATIC src/tracer/placement_tracer.cpp
                                   src/tracer/rbsm_trace.cpp
                                   src/tracer/placement_metrics.cpp)
target_include_directories(placement_tracer PUBLIC src)
target_link_libraries(placement_tracer PUBLIC placement_database Eigen3::Eigen PRIVATE placement_json placement_openmp)
target_compile_options(placement_tracer PRIVATE -Wall -Wextra -Wpedantic)

# Algorithm targets belong here. Learning tools build separately in docs/plan/tools.
add_executable(odb_hello src/main.cpp)
target_include_directories(odb_hello PRIVATE src)
target_link_libraries(odb_hello PRIVATE opendb_core Eigen3::Eigen placement_json placement_tracer placement_openmp)
target_compile_options(odb_hello PRIVATE -Wall -Wextra -Wpedantic)

add_executable(rbsm_trial EXCLUDE_FROM_ALL tests/rbsm_trial.cpp)
target_link_libraries(rbsm_trial PRIVATE placement_tracer placement_boost_headers placement_openmp)
target_compile_options(rbsm_trial PRIVATE -Wall -Wextra -Wpedantic)

# Give standalone first-party headers the application's exact compiler flags.
# Keep the full compilation database unchanged for normal source-file tooling.
# Rebuild a run's global_placement.odb from its trace (make bench-run).
add_executable(trace_to_odb src/trace_to_odb.cpp)
target_include_directories(trace_to_odb PRIVATE src)
target_link_libraries(trace_to_odb PRIVATE opendb_core placement_json)
target_compile_options(trace_to_odb PRIVATE -Wall -Wextra -Wpedantic)

add_custom_target(clangd_database
  COMMAND "${CMAKE_COMMAND}"
    "-DGP_BUILD_DIR=${CMAKE_BINARY_DIR}"
    "-DGP_SOURCE_DIR=${CMAKE_SOURCE_DIR}"
    -P "${CMAKE_SOURCE_DIR}/cmake/UpdateClangdDatabase.cmake"
  BYPRODUCTS "${CMAKE_BINARY_DIR}/clangd/compile_commands.json"
  VERBATIM)
add_dependencies(odb_hello clangd_database)

include(CTest)
if(BUILD_TESTING)
  # Optional operator audit. PyTorch runs separately, not inside the placer.
  add_executable(rbsm_gradients EXCLUDE_FROM_ALL tests/rbsm_gradients.cpp)
  target_link_libraries(rbsm_gradients PRIVATE placement_tracer placement_json placement_boost_headers)
  target_compile_options(rbsm_gradients PRIVATE -Wall -Wextra -Wpedantic)

  # Opt-in: requires a real ORFS ODB, so it is not an automatic CTest test.
  add_executable(real_design_audit EXCLUDE_FROM_ALL tests/real_design_audit.cpp)
  target_include_directories(real_design_audit PRIVATE src)
  target_link_libraries(real_design_audit PRIVATE placement_database Eigen3::Eigen placement_openmp)
  target_compile_options(real_design_audit PRIVATE -Wall -Wextra -Wpedantic)

  add_executable(constraint_system_smoke tests/constraint_system_smoke.cpp)
  target_include_directories(constraint_system_smoke PRIVATE src)
  target_link_libraries(constraint_system_smoke PRIVATE placement_database Eigen3::Eigen)
  target_compile_options(constraint_system_smoke PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME constraint_system_smoke COMMAND constraint_system_smoke)

  add_executable(placement_tracer_smoke tests/placement_tracer_smoke.cpp)
  target_link_libraries(placement_tracer_smoke PRIVATE placement_tracer placement_json)
  target_compile_options(placement_tracer_smoke PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME placement_tracer_smoke COMMAND placement_tracer_smoke)

  add_executable(json_smoke tests/json_smoke.cpp)
  target_link_libraries(json_smoke PRIVATE placement_json)
  target_compile_options(json_smoke PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME json_smoke COMMAND json_smoke)

  add_executable(eigen_smoke tests/eigen_smoke.cpp)
  target_link_libraries(eigen_smoke PRIVATE Eigen3::Eigen)
  target_compile_options(eigen_smoke PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME eigen_smoke COMMAND eigen_smoke)

  add_executable(gordian_builder_smoke tests/gordian_builder_smoke.cpp)
  target_include_directories(gordian_builder_smoke PRIVATE src)
  target_link_libraries(gordian_builder_smoke PRIVATE opendb_core Eigen3::Eigen placement_tracer placement_openmp)
  target_compile_options(gordian_builder_smoke PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME gordian_builder_smoke COMMAND gordian_builder_smoke)

  add_executable(placement_registry_smoke tests/placement_registry_smoke.cpp)
  target_link_libraries(placement_registry_smoke PRIVATE placement_tracer placement_boost_headers)
  target_compile_options(placement_registry_smoke PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME placement_registry_smoke COMMAND placement_registry_smoke)

  add_executable(module_registry_views tests/module_registry_views.cpp)
  target_include_directories(module_registry_views PRIVATE src)
  target_link_libraries(module_registry_views PRIVATE placement_database)
  target_compile_options(module_registry_views PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME module_registry_views COMMAND module_registry_views)

endif()
