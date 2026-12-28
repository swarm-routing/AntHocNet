# AOMDV baseline ns-3 module (ns-3.46+ CMake build) — vendored for #296.
#
# Installed into $(NS3DIR)/contrib/aomdv by `make install-ns3`, alongside the
# anthocnet module. Provenance: stock ns-3.36 src/aodv rebased with the AOMDV
# delta from CharithaS/Implementation-of-AOMDV-Routing-Protocol-in-ns-3
# (GPLv2) — see README.md in this directory.

# ADR-0027 (#768): this module's arm(s) of the comparison harness, compiled in
# only when routing-bench is installed and enabled beside it. The library is
# named through a variable, not written as a token: ns-3 scans module
# CMakeLists for library tokens to resolve dependencies, and this module must
# still build alone.
set(aomdv_bench_sources)
set(aomdv_bench_libs)
set(aomdv_bench_tests)
set(aomdv_bench_module routing-bench)
if(EXISTS ${PROJECT_SOURCE_DIR}/contrib/${aomdv_bench_module}/CMakeLists.txt
   AND aomdv_bench_module IN_LIST ns3-all-enabled-modules)
  set(aomdv_bench_sources helper/aomdv-bench-arms.cc)
  # Installs the protocol behind routing-bench's ICMP error guard.
  set(aomdv_bench_tests test/aomdv-route-update-test-suite.cc)
  set(aomdv_bench_lib lib${aomdv_bench_module})
  set(aomdv_bench_libs ${${aomdv_bench_lib}})
endif()

build_lib(
  LIBNAME aomdv
  SOURCE_FILES
    ${aomdv_bench_sources}
    model/aomdv-id-cache.cc
    model/aomdv-dpd.cc
    model/aomdv-rtable.cc
    model/aomdv-rqueue.cc
    model/aomdv-packet.cc
    model/aomdv-neighbor.cc
    model/aomdv-routing-protocol.cc
    helper/aomdv-helper.cc
  HEADER_FILES
    model/aomdv-id-cache.h
    model/aomdv-dpd.h
    model/aomdv-rtable.h
    model/aomdv-rqueue.h
    model/aomdv-packet.h
    model/aomdv-neighbor.h
    model/aomdv-routing-protocol.h
    helper/aomdv-helper.h
  LIBRARIES_TO_LINK
    ${aomdv_bench_libs}
    ${libinternet}
    # wifi: the model subscribes to the WifiMac "DroppedMpdu" trace for MAC
    # transmit-failure detection (inherited from the stock ns-3.36 aodv base).
    ${libwifi}
  TEST_SOURCES
    test/aomdv-id-cache-test-suite.cc
    ${aomdv_bench_tests}
)
