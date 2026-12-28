# Adaptive-routing comparator module (ns-3.46+ CMake build) — the v2.5.0 arms
# of the AntHocNet comparison harness (#563): ARA (#586) and tabular
# Q-routing (#588), and BeeAdHoc (#589, v2.7.0), each written from its paper.
# Provenance, the fidelity sheet of every parameter and each deviation are in
# README.md next to this file.
#
# Installed into $(NS3DIR)/contrib/adaptive by `make install-ns3`, alongside
# the anthocnet, aomdv, gpsr and oracle modules.

# ADR-0027 (#768): this module's arm(s) of the comparison harness, compiled in
# only when routing-bench is installed and enabled beside it. The library is
# named through a variable, not written as a token: ns-3 scans module
# CMakeLists for library tokens to resolve dependencies, and this module must
# still build alone.
set(adaptive_bench_sources)
set(adaptive_bench_libs)
set(adaptive_bench_module routing-bench)
if(EXISTS ${PROJECT_SOURCE_DIR}/contrib/${adaptive_bench_module}/CMakeLists.txt
   AND adaptive_bench_module IN_LIST ns3-all-enabled-modules)
  set(adaptive_bench_sources helper/adaptive-bench-arms.cc)
  # The test suite's arm-registration case compiles only with the arms.
  add_compile_definitions(ADAPTIVE_WITH_ROUTING_BENCH)
  set(adaptive_bench_lib lib${adaptive_bench_module})
  set(adaptive_bench_libs ${${adaptive_bench_lib}})
endif()

build_lib(
  LIBNAME adaptive
  SOURCE_FILES
    ${adaptive_bench_sources}
    model/adaptive-routing-base.cc
    model/adaptive-packet.cc
    model/adaptive-ara-routing-protocol.cc
    model/adaptive-qrouting-routing-protocol.cc
    model/adaptive-beeadhoc-routing-protocol.cc
    helper/adaptive-helper.cc
  HEADER_FILES
    model/adaptive-routing-base.h
    model/adaptive-packet.h
    model/adaptive-tables.h
    # Prefixed (adaptive-*): a module that exports ns3/<protocol>-routing-protocol.h
    # (swarm-routing/Termite, ARA, BeeAdHoc, Q-Swarm) builds in the same tree.
    model/adaptive-ara-routing-protocol.h
    model/adaptive-qrouting-routing-protocol.h
    model/adaptive-beeadhoc-routing-protocol.h
    helper/adaptive-helper.h
  LIBRARIES_TO_LINK
    ${adaptive_bench_libs}
    ${libcore}
    ${libnetwork}
    ${libinternet}
    # wifi: the "DroppedMpdu" MAC transmit-failure trace (link loss).
    ${libwifi}
  TEST_SOURCES
    test/adaptive-test-suite.cc
)
