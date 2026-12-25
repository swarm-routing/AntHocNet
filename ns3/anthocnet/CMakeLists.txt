# AntHocNet ns-3 module (ns-3.46+ CMake build: the core is C++23).
#
# Installed into $(NS3DIR)/contrib/anthocnet by `make install-ns3`. The shared
# algorithm core/ is copied alongside and compiled into the module; its headers
# live under core/include and are added to the include path here.
#
# Wrap the source-tree include in $<BUILD_INTERFACE:> so it is used only while
# building (not exported for install). ns-3 folds directory include dirs into
# the module target's INTERFACE_INCLUDE_DIRECTORIES, and a raw source path there
# is rejected outright by ns-3.36's CMake ("prefixed in the source directory").
# The genex is inherited by the examples/ subdirectory, so examples and tests
# that pull in the module's public headers still resolve anthocnet/core/*.
#
# Built in place there is no copy: contrib/anthocnet is then a link to a
# checkout's ns3/anthocnet (ns3-build-contrib, the `name=owner/repo@commit:subdir`
# dependency of a release benchmark run, swarm-routing/benchmarks#213), and
# core/ is the checkout's, two directories above the link's target.
set(anthocnet_core_dir "${CMAKE_CURRENT_SOURCE_DIR}/core")
if(NOT EXISTS "${anthocnet_core_dir}/src")
  get_filename_component(anthocnet_ns3_dir "${CMAKE_CURRENT_SOURCE_DIR}" REALPATH)
  get_filename_component(anthocnet_core_dir "${anthocnet_ns3_dir}/../../core" ABSOLUTE)
endif()
include_directories($<BUILD_INTERFACE:${anthocnet_core_dir}/include>)
# swarm-core (swarm-routing/ns3-swarm-core#14): the ns-3 module the adapter
# derives from (SwarmRoutingBase, S10 of #1019) and links below; `make
# install-ns3` installs it as contrib/swarm-core at the release swarm-core.lock
# names. core/'s headers include swarm-core's primitives by bare name
# ("swarm-ports.h", as in the core's own CMake build). Their directory comes
# with ${libswarm-core}: the adapter links swarm-core's swarm::core PUBLIC
# (swarm-routing/swarm-adapter-ns3#258). Adapter v1.0.0 has no such link and
# carries them in its own core/, added to the include path where it exists.
if(NOT EXISTS ${PROJECT_SOURCE_DIR}/contrib/swarm-core/model/swarm-routing-base.h)
  message(FATAL_ERROR "anthocnet: contrib/swarm-core is missing; install with `make install-ns3`")
endif()
if(EXISTS ${PROJECT_SOURCE_DIR}/contrib/swarm-core/core/swarm-ports.h)
  include_directories($<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/contrib/swarm-core/core>)
endif()

# Adapt to ns-3 API drift by release. NS3_VER is set by ns-3 (e.g. "3.41");
# anything non-numeric (e.g. "3-dev") falls through to the modern defaults.
# The floor is ns-3.46 (the core is C++23, swarm-routing/ns3-swarm-core#14), so
# the branches below 3.46 no longer run anywhere supported; they are kept as
# they were until a cleanup removes them with the macros they define.
# These definitions are directory-scoped, so the library, the examples/
# subdirectory and the test target all see a consistent API.
#  - RouteInput callbacks went from by-value to const-reference in ns-3.37.
#  - TestSuite/TestCase enums became scoped (enum class) in ns-3.42, and the
#    deprecated unscoped aliases were removed in ns-3.47.
#  - WifiMacQueueItem was renamed to WifiMpdu (header wifi-mac-queue-item.h ->
#    wifi-mpdu.h) in ns-3.37; the WifiMac "DroppedMpdu" trace carries this type.
if(NS3_VER MATCHES "^3\\.([0-9]+)")
  if(CMAKE_MATCH_1 LESS 37)
    add_compile_definitions(ANTHOCNET_NS3_ROUTEINPUT_BYVALUE)
    add_compile_definitions(ANTHOCNET_NS3_WIFI_QUEUE_ITEM)
  endif()
  if(CMAKE_MATCH_1 GREATER_EQUAL 42)
    add_compile_definitions(ANTHOCNET_NS3_SCOPED_TEST_ENUMS)
  endif()
else()
  add_compile_definitions(ANTHOCNET_NS3_SCOPED_TEST_ENUMS)
endif()

# ADR-0027 (#768): AntHocNet's arm of the comparison harness, compiled in only
# when routing-bench is installed and enabled beside it (make install-ns3
# without BASELINES=0). The library is named through a variable, not written
# as a token: ns-3 scans module CMakeLists for library tokens to resolve
# dependencies, and AntHocNet alone (BASELINES=0) must not require it.
set(anthocnet_bench_sources)
set(anthocnet_bench_libs)
set(anthocnet_bench_module routing-bench)
if(EXISTS ${PROJECT_SOURCE_DIR}/contrib/${anthocnet_bench_module}/CMakeLists.txt
   AND anthocnet_bench_module IN_LIST ns3-all-enabled-modules)
  set(anthocnet_bench_sources helper/anthocnet-bench-arms.cc)
  set(anthocnet_bench_lib lib${anthocnet_bench_module})
  set(anthocnet_bench_libs ${${anthocnet_bench_lib}})
endif()

# Examples are defined in examples/CMakeLists.txt, which build_lib descends into
# automatically. They MUST live there, not here: build_lib_example reads
# BLIB_LIBNAME, which ns-3 only sets inside build_lib's own scope (it descends
# into examples/ from there). Calling build_lib_example in this top-level scope
# leaves BLIB_LIBNAME empty and breaks configure on ns-3.47/3.48.
build_lib(
  LIBNAME anthocnet
  SOURCE_FILES
    model/anthocnet-routing-protocol.cc
    model/anthocnet-packet.cc
    helper/anthocnet-helper.cc
    ${anthocnet_bench_sources}
    ${anthocnet_core_dir}/src/pheromone_table.cpp
    ${anthocnet_core_dir}/src/pheromone_engine.cpp
    ${anthocnet_core_dir}/src/ant_history.cpp
    ${anthocnet_core_dir}/src/ant_message_codec.cpp
    ${anthocnet_core_dir}/src/ant_router_logic.cpp
    ${anthocnet_core_dir}/src/link_metric_registry.cpp
  HEADER_FILES
    model/anthocnet-routing-protocol.h
    model/anthocnet-packet.h
    model/anthocnet-rqueue.h
    helper/anthocnet-helper.h
    helper/anthocnet-viz-trace.h
  LIBRARIES_TO_LINK
    ${libcore}
    ${libnetwork}
    ${libinternet}
    # swarm-core: SwarmRoutingBase and the core/ primitives the core calls.
    ${libswarm-core}
    # wifi: the model subscribes to the WifiMac "DroppedMpdu" trace for the MAC
    # transmit-failure detector (ADR-0008 detector D). mobility: used by the
    # link-break test below to move a node out of range.
    ${libwifi}
    ${libmobility}
    ${anthocnet_bench_libs}
  TEST_SOURCES
    test/anthocnet-test-suite.cc
)
