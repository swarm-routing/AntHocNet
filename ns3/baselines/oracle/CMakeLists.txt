# Oracle shortest-path control module (ns-3.46+ CMake build) — the
# global-knowledge upper bound for the AntHocNet comparison harnesses
# (#296 item 1, #216).
#
# Installed into $(NS3DIR)/contrib/oracle by `make install-ns3`, alongside the
# anthocnet and gpsr modules. Design, exactness per propagation model and the
# recompute cadence are in README.md next to this file.
#
# The Dijkstra + first-hop layer is shared, simulator-agnostic code and lives in
# the repository's core/ (with a core unit test, AGENTS.md rule 7); the
# installer copies just that pair of files under core/ here, the same way the
# anthocnet module carries the algorithm core.
include_directories($<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/core/include>)

# ADR-0027 (#768): this module's arm(s) of the comparison harness, compiled in
# only when routing-bench is installed and enabled beside it. The library is
# named through a variable, not written as a token: ns-3 scans module
# CMakeLists for library tokens to resolve dependencies, and this module must
# still build alone.
set(oracle_bench_sources)
set(oracle_bench_libs)
set(oracle_bench_module routing-bench)
if(EXISTS ${PROJECT_SOURCE_DIR}/contrib/${oracle_bench_module}/CMakeLists.txt
   AND oracle_bench_module IN_LIST ns3-all-enabled-modules)
  set(oracle_bench_sources helper/oracle-bench-arms.cc)
  set(oracle_bench_lib lib${oracle_bench_module})
  set(oracle_bench_libs ${${oracle_bench_lib}})
endif()

build_lib(
  LIBNAME oracle
  SOURCE_FILES
    ${oracle_bench_sources}
    model/oracle-decode-budget.cc
    model/oracle-topology.cc
    model/oracle-routing-protocol.cc
    helper/oracle-helper.cc
    core/src/shortest_path.cpp
  HEADER_FILES
    model/oracle-decode-budget.h
    model/oracle-topology.h
    model/oracle-routing-protocol.h
    helper/oracle-helper.h
  LIBRARIES_TO_LINK
    ${oracle_bench_libs}
    ${libcore}
    ${libnetwork}
    ${libinternet}
    # wifi + propagation: on a shared medium the oracle derives adjacency from
    # the channel's own propagation-loss chain and the PHYs' tx power /
    # sensitivity. mobility: that budget is a function of node positions.
    ${libwifi}
    ${libpropagation}
    ${libmobility}
  TEST_SOURCES
    test/oracle-test-suite.cc
)
