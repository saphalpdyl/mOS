# Convenience wrapper. The real build is CMake.
BUILD_DIR ?= cmake-build-debug
BIN       ?= $(BUILD_DIR)/mos

S ?=
comma := ,
empty :=
space := $(empty) $(empty)
S_LIST = $(subst $(space),$(comma),$(strip $(subst $(comma),$(space),$(S))))

.PHONY: pa
pa:
	@command -v pahole >/dev/null || { echo "pahole not found: sudo apt install dwarves"; exit 1; }
	@test -n "$(S)" || { echo 'usage: make pa S="mlib_buffer [other_struct ...]" [BIN=path]'; exit 1; }
	@out=$$(cmake --build $(BUILD_DIR) --target $(notdir $(BIN)) 2>&1) || { echo "$$out"; exit 1; }
	@pahole -C $(S_LIST) $(BIN) 2>&1 | grep -v 'tag not supported' | grep . || \
		echo "nothing found for '$(S)' in $(BIN): is the struct actually used in code linked into it?"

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
