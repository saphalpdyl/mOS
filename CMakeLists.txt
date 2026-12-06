cmake_minimum_required(VERSION 4.4)
project(mos C ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

enable_testing()

# Sanitizers on by default, off for Release (benchmarks). Override with -DMOS_SANITIZE=ON/OFF.
if (CMAKE_BUILD_TYPE STREQUAL "Release")
    set(MOS_SANITIZE_DEFAULT OFF)
else ()
    set(MOS_SANITIZE_DEFAULT ON)
endif ()
option(MOS_SANITIZE "Build with ASan/UBSan" ${MOS_SANITIZE_DEFAULT})

#[[Main library that defines the processing logic]]
add_library(mlib OBJECT
        include/mos/lib/core/buffer.h
        include/mos/lib/core/buffer_pool.h
        include/mos/lib/core/fifo.h
        include/mos/lib/core/log.h
        src/lib/core/buffer.c
        src/lib/core/buffer_pool.c
        src/lib/core/log.c
        include/mos/lib/graph/frame.h
        include/mos/lib/graph/node.h
        include/mos/lib/graph/worker.h
        src/lib/graph/frame.c
        src/lib/graph/node.c
        src/lib/graph/worker.c
        src/lib/graph/graph_dot.c
        src/lib/graph/drop.c
        include/mos/lib/core/pool.h
        include/mos/lib/core/simd.h
)
target_include_directories(mlib PUBLIC include)
# -g stays on in Release so perf can resolve symbols
target_compile_options(mlib PUBLIC -Wall -Wextra -Wshadow -Werror -msse4.2 -g)
if (MOS_SANITIZE)
    target_compile_options(mlib PUBLIC -fsanitize=address,undefined)
    target_link_options(mlib PUBLIC -fsanitize=address,undefined)
endif ()
if (CMAKE_BUILD_TYPE STREQUAL "Release")
    target_compile_options(mlib PUBLIC -march=native)
endif ()
# Debug-only graph dump (src/lib/graph/graph_dot.c)
target_compile_definitions(mlib PRIVATE MLIB_GRAPH_DOT_PATH="${CMAKE_SOURCE_DIR}/tests/data/out/mos_graph.dot")

#[[Network nodes; MUST stay portable (no host-only code)]]
add_library(mnet OBJECT
        include/mos/net/ethernet/ethernet.h
        src/net/ethernet/ethernet_input.c
        src/net/ethernet/ethernet.c
        include/mos/net/ip6/ip6.h
        include/mos/net/ethernet/mac.h
        include/mos/net/interface.h
        include/mos/net/scratch/scratch.h
        include/mos/net/ip6/ip6_hdr.h
        src/net/ip6/ip6_input.c
        include/mos/net/endian.h
        include/mos/net/scratch/ip6_scratch.h
        src/net/ip6/ip6_lookup.c
        include/mos/net/fib/lpm.h
        include/mos/net/fib/hash.h
        src/net/fib/lpm.c
        include/mos/net/fib/lko.h
        src/net/fib/lko.c
        include/mos/net/fib/adj.h
        src/net/fib/adj.c
        src/net/mnet.c
        include/mos/net/mnet.h
        src/net/interface.c
        src/net/ip6/ip6_rewrite.c
        src/net/ip6/ip6_hdr.c
        src/net/interface_tx.c
        src/net/interface_rx.c
        include/mos/net/srv6/seg6.h
        src/net/fib/seg6.c
        src/net/srv6/seg6_local.c
        src/net/srv6/seg6_decap.c
        src/net/srv6/seg6_encap.c
)
target_link_libraries(mnet PUBLIC mlib)

add_library(mapi OBJECT
        include/mos/api/mapi.h
        src/api/mapi.c
)
target_link_libraries(mapi PUBLIC mlib mnet)

#[[Contains pcap-related definitions not applicable to unikraft build]]
add_library(mio_host OBJECT
        include/mos/io/pcap.h
        src/io/host/pcap.c
        src/io/host/pcap_driver.c
        include/mos/io/argparse.h
        src/io/argparse.c
)
target_link_libraries(mio_host PUBLIC mlib)

#[[Main executable]]
add_executable(mos main.c)
target_link_libraries(mos PRIVATE mlib mnet mapi)

#[[Tests]]
add_library(mtest_common OBJECT
        tests/test_main.c
        tests/test_common.c
        tests/lsan_debugger.c
)
target_include_directories(mtest_common PUBLIC tests)
target_link_libraries(mtest_common PUBLIC mlib)

add_library(mtest_pcap_common OBJECT
        tests/test_pcap_common.c
)
target_include_directories(mtest_pcap_common PUBLIC tests)
target_link_libraries(mtest_pcap_common PUBLIC mlib mio_host)

#[[Graph engine only]]
add_executable(fwd_tests
        tests/nodes/send.c
        tests/lib/test_pool.c
        tests/lib/test_generic_pool.c
        tests/lib/test_buffer.c
        tests/lib/test_graph.c
)
target_link_libraries(fwd_tests PRIVATE mtest_common mlib)
add_test(NAME fwd_tests COMMAND fwd_tests)

#[[pcap backend only]]
add_executable(io_tests
        tests/io/test_pcap.c
)
target_link_libraries(io_tests PRIVATE mtest_common mtest_pcap_common mlib mio_host)
target_compile_definitions(io_tests PRIVATE MOS_TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/tests/data")
add_test(NAME io_tests COMMAND io_tests)

#[[Real mnet nodes fed by pcap]]
add_executable(net_tests
        tests/net/test_ethernet_input.c
        tests/net/test_mac.c
        tests/net/test_ip6.c
        tests/net/test_lpm.c
        tests/net/test_ip6_lookup.c
        tests/net/test_srv6_end_x.c
        tests/net/test_srv6_end.c
        tests/net/test_srv6_end_dt6.c
        tests/net/test_srv6_encap.c
        tests/net/test_ip6_rewrite.c
        tests/nodes/null_tx.c
)
target_link_libraries(net_tests PRIVATE mtest_common mtest_pcap_common mlib mnet mapi mio_host)
target_compile_definitions(net_tests PRIVATE MOS_TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/tests/data")
add_test(NAME net_tests COMMAND net_tests)

#[[Forwarding benchmark; built in Release.]]
set(BENCH_PCAP ${CMAKE_SOURCE_DIR}/tests/data/bench/ipv6_64.pcap)
add_executable(bench_fwd
        bench/bench_fwd.c
        bench/pcap_replay_rx.c
        bench/pcap_embed.S
        src/io/host/pcap.c
        tests/nodes/null_tx.c
        src/io/argparse.c
)
target_link_libraries(bench_fwd PRIVATE mlib mnet mapi)
target_compile_definitions(bench_fwd PRIVATE BENCH_EMBED_PCAP="${BENCH_PCAP}")
set_source_files_properties(bench/pcap_embed.S PROPERTIES OBJECT_DEPENDS ${BENCH_PCAP})


#[[ Editor-only: indexes unikraft's headers ]]
set(UK_IDE_FLAGS ${CMAKE_SOURCE_DIR}/unikraft/.unikraft/build/ide_flags.cmake)
if (EXISTS ${UK_IDE_FLAGS})
    include(${UK_IDE_FLAGS})
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${UK_IDE_FLAGS})
    file(GLOB UK_IDE_SOURCES CONFIGURE_DEPENDS unikraft/*.c src/io/unikr
            aft/*.c)
    add_library(unikraft_ide OBJECT EXCLUDE_FROM_ALL ${UK_IDE_SOURCES})
    target_include_directories(unikraft_ide PRIVATE ${UK_IDE_INCLUDES})
    target_compile_definitions(unikraft_ide PRIVATE ${UK_IDE_DEFINES})
    target_compile_options(unikraft_ide PRIVATE ${UK_IDE_OPTIONS})
endif ()
