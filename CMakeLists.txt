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

# Optional observational trace support; the numerical solver has no JSON logic.
add_library(placement_tracer STATIC src/tracer/placement_tracer.cpp
                                   src/tracer/placement_metrics.cpp)
target_include_directories(placement_tracer PUBLIC src)
target_link_libraries(placement_tracer PUBLIC opendb_core Eigen3::Eigen PRIVATE placement_json placement_openmp)
target_compile_options(placement_tracer PRIVATE -Wall -Wextra -Wpedantic)

# Algorithm targets belong here. Learning tools build separately in docs/plan/tools.
add_executable(odb_hello src/main.cpp)
target_include_directories(odb_hello PRIVATE src)
target_link_libraries(odb_hello PRIVATE opendb_core Eigen3::Eigen placement_json placement_tracer placement_openmp)
target_compile_options(odb_hello PRIVATE -Wall -Wextra -Wpedantic)

# Rebuild a run's global_placement.odb from its trace (make bench-run).
add_executable(trace_to_odb src/trace_to_odb.cpp)
target_include_directories(trace_to_odb PRIVATE src)
target_link_libraries(trace_to_odb PRIVATE opendb_core placement_json)
target_compile_options(trace_to_odb PRIVATE -Wall -Wextra -Wpedantic)

# Give standalone first-party headers the application's exact compiler flags.
# Keep the full compilation database unchanged for normal source-file tooling.
# Only for the editor: cmake/ is not in git, so a fresh clone builds without it.
if(EXISTS "${CMAKE_SOURCE_DIR}/cmake/UpdateClangdDatabase.cmake")
  add_custom_target(clangd_database
    COMMAND "${CMAKE_COMMAND}"
      "-DGP_BUILD_DIR=${CMAKE_BINARY_DIR}"
      "-DGP_SOURCE_DIR=${CMAKE_SOURCE_DIR}"
      -P "${CMAKE_SOURCE_DIR}/cmake/UpdateClangdDatabase.cmake"
    BYPRODUCTS "${CMAKE_BINARY_DIR}/clangd/compile_commands.json"
    VERBATIM)
  add_dependencies(odb_hello clangd_database)
endif()

include(CTest)
if(BUILD_TESTING)
  # Opt-in: requires a real ORFS ODB, so it is not an automatic CTest test.
  add_executable(real_design_audit EXCLUDE_FROM_ALL tests/real_design_audit.cpp)
  target_include_directories(real_design_audit PRIVATE src)
  target_link_libraries(real_design_audit PRIVATE opendb_core Eigen3::Eigen placement_openmp)
  target_compile_options(real_design_audit PRIVATE -Wall -Wextra -Wpedantic)

  add_executable(constraint_system_smoke tests/constraint_system_smoke.cpp)
  target_include_directories(constraint_system_smoke PRIVATE src)
  target_link_libraries(constraint_system_smoke PRIVATE opendb_core Eigen3::Eigen)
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

  add_executable(region_obstacles_smoke tests/region_obstacles_smoke.cpp)
  target_include_directories(region_obstacles_smoke PRIVATE src)
  target_link_libraries(region_obstacles_smoke PRIVATE opendb_core Eigen3::Eigen)
  target_compile_options(region_obstacles_smoke PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME region_obstacles_smoke COMMAND region_obstacles_smoke)

  add_executable(hypergraph_smoke tests/hypergraph_smoke.cpp)
  target_include_directories(hypergraph_smoke PRIVATE src)
  target_link_libraries(hypergraph_smoke PRIVATE Eigen3::Eigen)
  add_test(NAME hypergraph_smoke COMMAND hypergraph_smoke)

  add_executable(gkl_smoke tests/gkl_smoke.cpp)
  target_include_directories(gkl_smoke PRIVATE src)
  target_link_libraries(gkl_smoke PRIVATE Eigen3::Eigen)
  target_compile_options(gkl_smoke PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME gkl_smoke COMMAND gkl_smoke)

  add_executable(fm_smoke tests/fm_smoke.cpp)
  target_include_directories(fm_smoke PRIVATE src)
  target_link_libraries(fm_smoke PRIVATE Eigen3::Eigen)
  target_compile_options(fm_smoke PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME fm_smoke COMMAND fm_smoke)

  add_executable(slot_grid_smoke tests/slot_grid_smoke.cpp)
  target_include_directories(slot_grid_smoke PRIVATE src)
  target_link_libraries(slot_grid_smoke PRIVATE Eigen3::Eigen)
  target_compile_options(slot_grid_smoke PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME slot_grid_smoke COMMAND slot_grid_smoke)

  add_executable(block_smoke tests/block_smoke.cpp)
  target_include_directories(block_smoke PRIVATE src)
  target_link_libraries(block_smoke PRIVATE Eigen3::Eigen)
  target_compile_options(block_smoke PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME block_smoke COMMAND block_smoke)

  add_executable(make_slot_grid_smoke tests/make_slot_grid_smoke.cpp)
  target_include_directories(make_slot_grid_smoke PRIVATE src)
  target_link_libraries(make_slot_grid_smoke PRIVATE opendb_core Eigen3::Eigen)
  target_compile_options(make_slot_grid_smoke PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME make_slot_grid_smoke COMMAND make_slot_grid_smoke)

  add_executable(netlist_smoke tests/netlist_smoke.cpp)
  target_include_directories(netlist_smoke PRIVATE src)
  target_link_libraries(netlist_smoke PRIVATE opendb_core Eigen3::Eigen placement_openmp)
  target_compile_options(netlist_smoke PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME netlist_smoke COMMAND netlist_smoke)

  add_executable(block_problem_smoke tests/block_problem_smoke.cpp)
  target_include_directories(block_problem_smoke PRIVATE src)
  target_link_libraries(block_problem_smoke PRIVATE opendb_core Eigen3::Eigen placement_openmp)
  target_compile_options(block_problem_smoke PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME block_problem_smoke COMMAND block_problem_smoke)

  add_executable(quadrature_smoke tests/quadrature_smoke.cpp)
  target_include_directories(quadrature_smoke PRIVATE src)
  target_link_libraries(quadrature_smoke PRIVATE opendb_core Eigen3::Eigen placement_openmp)
  target_compile_options(quadrature_smoke PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME quadrature_smoke COMMAND quadrature_smoke)

  add_executable(module_registry_views tests/module_registry_views.cpp)
  target_include_directories(module_registry_views PRIVATE src)
  target_link_libraries(module_registry_views PRIVATE opendb_core)
  target_compile_options(module_registry_views PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME module_registry_views COMMAND module_registry_views)

endif()
