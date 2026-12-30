# Convenience wrapper. The real build is CMake.
BUILD_DIR ?= cmake-build-debug
BIN       ?= $(BUILD_DIR)/mos

build-everything: kernel-clab mosctl-clab

kernel-clab:
	$(MAKE) -s -C unikraft clab-build
	mkdir -p clab/build
	cp $(CURDIR)/unikraft/.unikraft/clab-build/mos-kernel_qemu-x86_64 clab/build/

########################################################

configure-ipsec-mb:
	cmake -S third_party/ipsec-mb -B build/ipsec-mb -DBUILD_SHARED_LIBS=OFF -DBUILD_LIBRARY_ONLY=ON \
		-DCMAKE_PROJECT_intel-ipsec-mb_INCLUDE=$(CURDIR)/cmake/ipsec-mb-flags.cmake

build-ipsec-mb: configure-ipsec-mb
	cmake --build build/ipsec-mb --parallel

# mosctl, the Go CLI for mctrl; binary in go/bin/
.PHONY: mosctl-build mosctl
mosctl-build:
	$(MAKE) -s -C go mosctl

mosctl: mosctl-build
	go/bin/mosctl $(if $(ADDR),--addr $(ADDR)) $(ARGS)

mosctl-agnostic:
	$(MAKE) -s -C go mosctl-agnostic

mosctl-clab: export BUILD_TO=$(CURDIR)/clab/build/mosctl
mosctl-clab: mosctl-agnostic

########################################################

########################################################
# Turn off boost and cap CPU 10 (dcore) to 2.5 Ghz
cap-cpu:
	echo 0 | sudo tee /sys/devices/system/cpu/cpufreq/boost
	echo 2500000 | sudo tee /sys/devices/system/cpu/cpu10/cpufreq/scaling_max_freq
	echo 2500000 | sudo tee /sys/devices/system/cpu/cpu26/cpufreq/scaling_max_freq

no-cap-cpu:
	echo 1 | sudo tee /sys/devices/system/cpu/cpufreq/boost
	echo 5883197 | sudo tee /sys/devices/system/cpu/cpu10/cpufreq/scaling_max_freq
	echo 5883197 | sudo tee /sys/devices/system/cpu/cpu26/cpufreq/scaling_max_freq
########################################################

########################################################
# Extra utils
.PHONY: pcaps
pcaps:
	uv run --project tools/pcapgen tools/pcapgen/gen.py

GRAPH_DOT ?= tests/data/out/mos_graph.dot

.PHONY: graph
graph:
	@command -v dot >/dev/null || { echo "dot not found: sudo apt install graphviz"; exit 1; }
	@test -f $(GRAPH_DOT) || { echo "$(GRAPH_DOT) missing: run a debug build's tests first"; exit 1; }
	@mkdir -p out
	dot -Tsvg $(GRAPH_DOT) -o out/mos_graph.svg

.PHONY: benchmark
benchmark:
	cmake --build cmake-build-release --target bench_fwd
	@old=$$(cat /proc/sys/kernel/perf_event_paranoid); \
	sudo sysctl -q kernel.perf_event_paranoid=1 || exit 1; \
	trap 'sudo sysctl -q kernel.perf_event_paranoid=$$old; echo "perf_event_paranoid restored to $$old" >&2' EXIT; \
	trap 'exit 130' INT TERM; \
	bash scripts/benchmark.sh

# Runs perf record on the release build with debug flags (hence the -g)
# Assumes you have already built the executable
.PHONY: perf-record
perf-record:
	perf record -g -o /tmp/perf.data -- taskset -c 2 ./cmake-build-release-g/bench_fwd tests/data/bench/srv6_encap_1500.pcap 5

.PHONY: perf-report
perf-report:
	perf report -i /tmp/perf.data --no-children -s sym,srcfile

perf-record-stress:
	perf record -g -o /tmp/perf.data -- taskset -c 2 ./cmake-build-release-g/bench_fwd tests/data/bench/fib/ipv6_64.pcap 5 0 tests/data/bench/fib/routes.txt

# Used to test compiler intrinsics for both compiler
clang-release:
	CC=clang cmake -S . -B cmake-build-clang-release -G Ninja -DCMAKE_BUILD_TYPE=Release
	cmake --build cmake-build-clang-release

S ?=
comma := ,
empty :=
space := $(empty) $(empty)
S_LIST = $(subst $(space),$(comma),$(strip $(subst $(comma),$(space),$(S))))
pa:
	@command -v pahole >/dev/null || { echo "pahole not found: sudo apt install dwarves"; exit 1; }
	@test -n "$(S)" || { echo 'usage: make pa S="mlib_buffer [other_struct ...]" [BIN=path]'; exit 1; }
	@out=$$(cmake --build $(BUILD_DIR) --target $(notdir $(BIN)) 2>&1) || { echo "$$out"; exit 1; }
	@pahole -C $(S_LIST) $(BIN) 2>&1 | grep -v 'tag not supported' | grep . || \
		echo "nothing found for '$(S)' in $(BIN): is the struct actually used in code linked into it?"

########################################################
# nanopb C code for every proto/*.proto (and its .options) into src/mctrl/proto/
PROTO_DIR  := proto
PROTO_OUT_C  := src/mctrl/proto
PROTO_OUT_GO := go/mospb/
NANOPB_GEN := third_party/nanopb/generator/nanopb_generator.py
.PHONY: proto
proto:
	@command -v protoc >/dev/null || { echo "protoc not found: sudo apt install protobuf-compiler"; exit 1; }
	@ls $(PROTO_DIR)/*.proto >/dev/null 2>&1 || { echo "no .proto files in $(PROTO_DIR)/"; exit 1; }
	@mkdir -p $(PROTO_OUT_C)
	uv run --quiet --no-project --with protobuf python3 $(NANOPB_GEN) -I $(PROTO_DIR) -D $(PROTO_OUT_C) $(PROTO_DIR)/*.proto
	@mkdir -p $(PROTO_OUT_GO)
	protoc -I $(PROTO_DIR) --go_out=$(PROTO_OUT_GO) --go_opt=paths=source_relative $(PROTO_DIR)/*.proto
