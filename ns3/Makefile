# AntHocNet — NS-3 installer.
#
#   make doctor    NS3DIR=/path/to/ns-3-dev   # check the tree first (#605; `make ns3-doctor` from the root)
#   make install   NS3DIR=/path/to/ns-3-dev   # BASELINES=0: AntHocNet only
#   make uninstall NS3DIR=/path/to/ns-3-dev
#
# AntHocNet is an additive ns-3 module: install drops it (plus the shared
# core/) into $(NS3DIR)/contrib/anthocnet. No core ns-3 files are edited, so
# there is no patch to apply or revert. After installing, reconfigure/build
# ns-3 yourself. Nothing here ships a copy of ns-3.

NS3DIR ?=
# BASELINES=0 installs only contrib/anthocnet (#605). The comparison harnesses
# (anthocnet-compare, isl-grid, leo-walker) link the comparison modules,
# so ns-3 skips building them; the module, its test suite and anthocnet-example
# are unaffected. Default 1: install them all, as before.
BASELINES ?= 1
HERE   := $(abspath $(CURDIR))
ROOT   := $(abspath $(CURDIR)/..)
CORE   := $(ROOT)/core
# Source layout (#608): our module in anthocnet/, vendored comparison arms in
# baselines/<name>/. The installed contrib/ layout is unchanged.
ANT    := $(HERE)/anthocnet
BASE   := $(HERE)/baselines
DEST    = $(NS3DIR)/contrib/anthocnet
# swarm-core, the module the adapter links (S10 of #1019); the marker file says
# this installer put it there.
SWARMDEST = $(NS3DIR)/contrib/swarm-core
SWARMMARK = .installed-by-anthocnet
# #296: the vendored GPSR baseline is a second, self-contained contrib module
# (provenance: baselines/gpsr/README.md). Installed alongside so the comparison
# harness's gpsr arm builds; the anthocnet module itself does not depend on it.
GPSRDEST = $(NS3DIR)/contrib/gpsr
# Vendored AOMDV baseline module (#296) — installed alongside anthocnet so the
# comparison harness can link it. See baselines/aomdv/README.md for provenance.
AOMDV_DEST = $(NS3DIR)/contrib/aomdv
# #296 item 1: the oracle shortest-path control (provenance + design:
# baselines/oracle/README.md). Also self-contained, and it carries the one core/ source
# it needs (the Dijkstra layer) the same way the anthocnet module carries the
# algorithm core.
ORACLEDEST = $(NS3DIR)/contrib/oracle
# v2.5.0 (#563): the adaptive-routing comparators (ARA, Q-routing, BeeAdHoc),
# one self-contained module written from the papers (baselines/adaptive/README.md).
ADAPTIVEDEST = $(NS3DIR)/contrib/adaptive
# v2.6.0 (ADR-0027, #766): routing-bench, the protocol-agnostic comparison
# harness module (arm contract, registry, stock arms). Links only stock ns-3.
# It lives in swarm-routing/ns3-tools (ns3-tools#29): install-baselines copies
# the release pinned in ../ns3-tools.lock, which tools/ns3_tools.py fetches and
# checks against its sha256 (NS3_TOOLS_DIR=<checkout> uses a local one).
NS3_TOOLS = python3 $(ROOT)/tools/ns3_tools.py
BENCHDEST = $(NS3DIR)/contrib/routing-bench

.PHONY: install install-baselines uninstall doctor require-ns3dir

doctor:
	@sh $(HERE)/doctor.sh "$(NS3DIR)"

require-ns3dir:
	@if [ -z "$(NS3DIR)" ]; then \
	  echo "error: set NS3DIR, e.g. make install NS3DIR=/opt/ns-3-dev"; exit 1; fi
	@if [ ! -d "$(NS3DIR)/contrib" ]; then \
	  echo "error: '$(NS3DIR)' does not look like an ns-3 tree (no contrib/)"; exit 1; fi

install: require-ns3dir
	@echo ">> Installing AntHocNet module into $(DEST)"
	mkdir -p "$(DEST)/model" "$(DEST)/helper" "$(DEST)/examples" "$(DEST)/test"
	cp $(ANT)/model/*.h   $(ANT)/model/*.cc   "$(DEST)/model/"
	cp $(ANT)/helper/*.h  $(ANT)/helper/*.cc  "$(DEST)/helper/"
	cp $(ANT)/examples/*.cc "$(DEST)/examples/"
	cp $(ANT)/examples/CMakeLists.txt "$(DEST)/examples/"
	cp $(ANT)/examples/wscript "$(DEST)/examples/" 2>/dev/null || true
	cp $(ANT)/test/*.cc   "$(DEST)/test/"
	cp $(ANT)/CMakeLists.txt "$(DEST)/"
	cp $(ANT)/wscript "$(DEST)/" 2>/dev/null || true
	# Shared algorithm core (headers + sources compiled into the module).
	mkdir -p "$(DEST)/core/include/anthocnet/core" "$(DEST)/core/src"
	cp $(CORE)/include/anthocnet/core/*.h "$(DEST)/core/include/anthocnet/core/"
	cp $(CORE)/src/*.cpp "$(DEST)/core/src/"
	cp $(CORE)/LICENSE "$(DEST)/core/"   # MIT OR GPL-2.0-only (ADR-0028)
	# swarm-core, the ns-3 module the adapter derives from (SwarmRoutingBase) and
	# whose swarm-core headers the algorithm core includes, at the
	# swarm-routing/swarm-adapter-ns3 release swarm-adapter-ns3.lock names
	# (swarm-routing/ns3-swarm-core#14, S10 of #1019): installed as
	# contrib/swarm-core, which the anthocnet module links.
	# tools/swarm_core.py fetches it; SWARM_CORE_MODULE=<adapter checkout> uses a
	# local adapter tree (from v2.0.0 it has no core/,
	# swarm-routing/swarm-adapter-ns3#258), SWARM_CORE_DIR=<checkout>/core one
	# that still has. A contrib/swarm-core this installer did not put there (another
	# protocol's) is kept: at the same version silently, at another with a
	# warning, never overwritten.
	@sc=$$(python3 $(ROOT)/tools/swarm_core.py module) && test -f "$$sc/model/swarm-routing-base.h" && \
	  want=$$(cat "$$sc/VERSION") && \
	  if [ -d "$(SWARMDEST)" ] && [ ! -f "$(SWARMDEST)/$(SWARMMARK)" ]; then \
	    have=$$(cat "$(SWARMDEST)/VERSION" 2>/dev/null || echo unknown); \
	    if [ "$$have" = "$$want" ]; then echo ">> contrib/swarm-core $$have is already installed: kept"; \
	    else echo ">> WARNING: contrib/swarm-core is $$have, AntHocNet installs $$want: kept, not overwritten (AntHocNet is built and tested with $$want)"; fi; \
	  else \
	    echo ">> Installing swarm-core $$want ($${SWARM_CORE_MODULE:-$$(python3 $(ROOT)/tools/swarm_core.py module-pin)}) into $(SWARMDEST)"; \
	    mkdir -p "$(SWARMDEST)" && cp -r "$$sc/." "$(SWARMDEST)/" && \
	    echo "$$want" > "$(SWARMDEST)/$(SWARMMARK)"; \
	  fi
	@if [ "$(BASELINES)" = 0 ]; then \
	  echo ">> BASELINES=0: skipping the aomdv, gpsr, oracle, adaptive and routing-bench comparison modules."; \
	  echo "   ns-3 will skip anthocnet-compare, isl-grid and leo-walker (they link them);"; \
	  echo "   the module, its test suite and anthocnet-example build as usual."; \
	else $(MAKE) --no-print-directory install-baselines NS3DIR="$(NS3DIR)"; fi
	@echo ""
	@echo ">> Done. Reconfigure and build ns-3:"
	@echo "     cd $(NS3DIR) && ./ns3 configure --enable-examples --enable-tests && ./ns3 build"
	@echo "   Run:    ./ns3 run anthocnet-example   (comparison: ./ns3 run routing-compare)"
	@echo "   Test:   ./test.py -s anthocnet"

install-baselines: require-ns3dir
	@echo ">> Installing GPSR baseline module into $(GPSRDEST)"
	mkdir -p "$(GPSRDEST)/model" "$(GPSRDEST)/helper"
	cp $(BASE)/gpsr/model/*.h  $(BASE)/gpsr/model/*.cc  "$(GPSRDEST)/model/"
	cp $(BASE)/gpsr/helper/*.h $(BASE)/gpsr/helper/*.cc "$(GPSRDEST)/helper/"
	cp $(BASE)/gpsr/CMakeLists.txt "$(GPSRDEST)/"
	@echo ">> Installing AOMDV baseline module into $(AOMDV_DEST)"
	mkdir -p "$(AOMDV_DEST)/model" "$(AOMDV_DEST)/helper" "$(AOMDV_DEST)/test"
	cp $(BASE)/aomdv/model/*.h  $(BASE)/aomdv/model/*.cc  "$(AOMDV_DEST)/model/"
	cp $(BASE)/aomdv/helper/*.h $(BASE)/aomdv/helper/*.cc "$(AOMDV_DEST)/helper/"
	cp $(BASE)/aomdv/test/*.cc "$(AOMDV_DEST)/test/"
	cp $(BASE)/aomdv/CMakeLists.txt $(BASE)/aomdv/README.md "$(AOMDV_DEST)/"
	@echo ">> Installing oracle control module into $(ORACLEDEST)"
	mkdir -p "$(ORACLEDEST)/model" "$(ORACLEDEST)/helper" "$(ORACLEDEST)/test" \
	         "$(ORACLEDEST)/core/include/anthocnet/core" "$(ORACLEDEST)/core/src"
	cp $(BASE)/oracle/model/*.h  $(BASE)/oracle/model/*.cc  "$(ORACLEDEST)/model/"
	cp $(BASE)/oracle/helper/*.h $(BASE)/oracle/helper/*.cc "$(ORACLEDEST)/helper/"
	cp $(BASE)/oracle/test/*.cc "$(ORACLEDEST)/test/"
	cp $(BASE)/oracle/CMakeLists.txt "$(ORACLEDEST)/"
	cp $(CORE)/include/anthocnet/core/shortest_path.h \
	   "$(ORACLEDEST)/core/include/anthocnet/core/"
	cp $(CORE)/src/shortest_path.cpp "$(ORACLEDEST)/core/src/"
	cp $(CORE)/LICENSE "$(ORACLEDEST)/core/"
	@echo ">> Installing adaptive comparator module into $(ADAPTIVEDEST)"
	mkdir -p "$(ADAPTIVEDEST)/model" "$(ADAPTIVEDEST)/helper" "$(ADAPTIVEDEST)/test"
	cp $(BASE)/adaptive/model/*.h  $(BASE)/adaptive/model/*.cc  "$(ADAPTIVEDEST)/model/"
	cp $(BASE)/adaptive/helper/*.h $(BASE)/adaptive/helper/*.cc "$(ADAPTIVEDEST)/helper/"
	cp $(BASE)/adaptive/test/*.cc "$(ADAPTIVEDEST)/test/" 2>/dev/null || true
	cp $(BASE)/adaptive/CMakeLists.txt "$(ADAPTIVEDEST)/"
	@echo ">> Installing routing-bench harness module ($$($(NS3_TOOLS) pin)) into $(BENCHDEST)"
	@bench=$$($(NS3_TOOLS) path routing-bench) && test -f "$$bench/CMakeLists.txt" && \
	  mkdir -p "$(BENCHDEST)" && cp -r "$$bench/." "$(BENCHDEST)/"

uninstall: require-ns3dir
	@echo ">> Removing $(DEST)"
	rm -rf "$(DEST)"
	@echo ">> Removing $(GPSRDEST)"
	rm -rf "$(GPSRDEST)"
	@echo ">> Removing $(AOMDV_DEST)"
	rm -rf "$(AOMDV_DEST)"
	@echo ">> Removing $(ORACLEDEST)"
	rm -rf "$(ORACLEDEST)"
	@echo ">> Removing $(ADAPTIVEDEST)"
	rm -rf "$(ADAPTIVEDEST)"
	@echo ">> Removing $(BENCHDEST)"
	rm -rf "$(BENCHDEST)"
	@echo ">> Kept $(SWARMDEST): other protocols' modules may link it; delete it yourself if none does."
	@echo ">> Done. Reconfigure/build ns-3 to drop the modules."
