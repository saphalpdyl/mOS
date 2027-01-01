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

list(APPEND CMAKE_MODULE_PATH ${CMAKE_SOURCE_DIR}/cmake)
set(NANOPB_SRC_ROOT_FOLDER ${CMAKE_SOURCE_DIR}/third_party/nanopb)
find_package(Nanopb REQUIRED)

#[[nanopb runtime + the C code `make proto` generates]]
file(GLOB MPROTO_SRCS CONFIGURE_DEPENDS src/mctrl/proto/*.pb.c)
add_library(mproto OBJECT ${MPROTO_SRCS} ${NANOPB_SRCS})
target_include_directories(mproto PUBLIC src/mctrl/proto ${NANOPB_INCLUDE_DIRS})

#[[ipsec-mb]]
add_library(ipsec_mb STATIC IMPORTED)
SET_TARGET_PROPERTIES(ipsec_mb PROPERTIES IMPORTED_LOCATION ${CMAKE_SOURCE_DIR}/build/ipsec-mb/lib/libIPSec_MB.a)
target_include_directories(ipsec_mb INTERFACE ${CMAKE_SOURCE_DIR}/third_party/ipsec-mb/lib)

#[[Main library that defines the processing logic]]
add_library(mlib OBJECT
        src/mlib/core/ring.c
        src/mlib/core/buffer.c
        src/mlib/core/buffer_pool.c
        src/mlib/core/log.c
        src/mlib/core/probe.c
        src/mlib/graph/frame.c
        src/mlib/graph/node.c
        src/mlib/graph/worker.c
        src/mlib/graph/graph_dot.c
        src/mlib/graph/drop.c
        include/mos/mlib/core/rcu.h
        include/mos/mlib/core/ring.h
)
target_include_directories(mlib PUBLIC include)
# -g stays on in Release so perf can resolve symbols
target_compile_options(mlib PUBLIC -Wall -Wextra -Wshadow -Werror -fno-strict-aliasing -msse4.2 -g)
if (MOS_SANITIZE)
    target_compile_options(mlib PUBLIC -fsanitize=address,undefined)
    target_link_options(mlib PUBLIC -fsanitize=address,undefined)
endif ()
if (CMAKE_BUILD_TYPE STREQUAL "Release")
    target_compile_options(mlib PUBLIC -march=native)
endif ()
# Debug-only graph dump (src/mlib/graph/graph_dot.c)
target_compile_definitions(mlib PRIVATE MLIB_GRAPH_DOT_PATH="${CMAKE_SOURCE_DIR}/tests/data/out/mos_graph.dot")

#[[Network nodes; MUST stay portable (no host-only code)]]
add_library(mnet OBJECT
        src/mnet/ethernet/ethernet_input.c
        src/mnet/ethernet/ethernet.c
        src/mnet/ip6/ip6_input.c
        src/mnet/ip6/ip6_lookup.c
        src/mnet/fib/lpm.c
        src/mnet/fib/lko.c
        src/mnet/fib/adj.c
        src/mnet/mnet.c
        src/mnet/interface.c
        src/mnet/ip6/ip6_rewrite.c
        src/mnet/ip6/ip6_hdr.c
        src/mnet/interface_tx.c
        src/mnet/interface_rx.c
        src/mnet/fib/seg6.c
        src/mnet/srv6/seg6_local.c
        src/mnet/srv6/seg6_decap.c
        src/mnet/srv6/seg6_encap.c
        src/mnet/control/punt.c
        src/mnet/control/punt.c
        src/mnet/ip6/ip6_icmp_rewrite.c
        src/mnet/ip6/ip6_icmp_input.c
        include/mos/mnet/ip6/icmp6.h
        src/mnet/ip6/ip6_local.c
        src/mnet/control/punt_dispatch.c
        src/mnet/ip6/ip6_icmp_write.c
        src/mnet/control/ping.c
        src/mnet/ip6/ip6_neigh.c
        src/mnet/ip6/ip6_mcast_write.c
        src/mnet/crypto/esp-decrypt.c
        src/mnet/crypto/ipsec.c
        src/mnet/crypto/esp-encrypt.c
        src/mnet/ip6/ip6_tun_rewrite.c
)
target_link_libraries(mnet PUBLIC mlib ipsec_mb)

add_library(mapi OBJECT
        src/mapi/mapi.c
)
target_link_libraries(mapi PUBLIC mlib mnet)

#[[Contains pcap-related definitions not applicable to unikraft build]]
add_library(mio_host OBJECT
        src/mio/host/pcap.c
        src/mio/host/pcap_driver.c
        src/mio/argparse.c
)
target_link_libraries(mio_host PUBLIC mlib)

#[[moxy-82599]]
file(GLOB MOXY_82599_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/drivers/net/moxy-82599/*.c"
)
add_library(moxy_82599 OBJECT
        ${MOXY_82599_SOURCES}
)
target_include_directories(moxy_82599 PUBLIC drivers/net/moxy-82599/include/)
target_link_libraries(moxy_82599 PRIVATE mlib)

#[[moxy-virtio]]
file(GLOB MOXY_VIRTIO_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/drivers/net/moxy-virtio/*.c")
add_library(moxy_virtio OBJECT ${MOXY_VIRTIO_SOURCES})
target_include_directories(moxy_virtio PUBLIC drivers/net/moxy-virtio/include/)
target_link_libraries(moxy_virtio PRIVATE mlib)


#[[mctrl executable]]
add_library(mctrl OBJECT
        src/mctrl/lifecycle.c
        src/mctrl/mctrl.c
        src/mctrl/mctrl_handle_request.c
        src/mctrl/mctrl_ping.c
        src/mctrl/event_loop.c
        src/mctrl/nd.c
)
target_link_libraries(mctrl PRIVATE mlib mnet mapi mproto)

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
        tests/lib/test_atomic_ring.c
)
find_package(Threads REQUIRED)
target_link_libraries(fwd_tests PRIVATE mtest_common mlib Threads::Threads)
add_test(NAME fwd_tests COMMAND fwd_tests)

#[[pcap backend only]]
add_executable(io_tests
        tests/io/test_pcap.c
)
target_link_libraries(io_tests PRIVATE mtest_common mtest_pcap_common mlib mnet mio_host)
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
        tests/net/test_mctrl.c
        tests/net/test_icmp6.c
        tests/net/test_event_loop.c
        tests/nodes/null_tx.c
        tests/net/test_ipsec.c
        tests/net/test_esp_decrypt.c
        tests/net/test_esp_encrypt.c
)
target_link_libraries(net_tests PRIVATE mtest_common mtest_pcap_common mlib mnet mapi mio_host mctrl mproto)
target_compile_definitions(net_tests PRIVATE MOS_TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/tests/data")
add_test(NAME net_tests COMMAND net_tests)

#[[Forwarding benchmark; built in Release.]]
set(BENCH_PCAP ${CMAKE_SOURCE_DIR}/tests/data/bench/ipv6_64.pcap)
add_executable(bench_fwd
        bench/bench_fwd.c
        bench/pcap_replay_rx.c
        bench/pcap_embed.S
        src/mio/host/pcap.c
        tests/nodes/null_tx.c
        src/mio/argparse.c
        include/mos/mctrl/net_stack.h
)
target_link_libraries(bench_fwd PRIVATE mlib mnet mapi mctrl mproto)
target_compile_definitions(bench_fwd PRIVATE BENCH_EMBED_PCAP="${BENCH_PCAP}")
set_source_files_properties(bench/pcap_embed.S PROPERTIES OBJECT_DEPENDS ${BENCH_PCAP})


#[[ Editor-only: indexes unikraft's headers ]]
set(UK_IDE_FLAGS ${CMAKE_SOURCE_DIR}/unikraft/.unikraft/build/ide_flags.cmake)
if (EXISTS ${UK_IDE_FLAGS})
    include(${UK_IDE_FLAGS})
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${UK_IDE_FLAGS})
    file(GLOB UK_IDE_SOURCES CONFIGURE_DEPENDS
            unikraft/*.c
            src/mio/unikraft/*.c
            src/mctrl/unikraft/*.c

            src/mio/moxy-82599/*.c

            drivers/net/moxy-82599/*.c
            drivers/net/moxy-82599/unikraft/*.c

            drivers/net/moxy-virtio/*.c
            drivers/net/moxy-virtio/unikraft/*.c
    )

    add_library(unikraft_ide OBJECT EXCLUDE_FROM_ALL ${UK_IDE_SOURCES})
    target_include_directories(unikraft_ide PRIVATE ${UK_IDE_INCLUDES} drivers/net/moxy-82599/include drivers/net/moxy-virtio/include
            drivers/net/moxy-common
    )
    target_compile_definitions(unikraft_ide PRIVATE ${UK_IDE_DEFINES})
    target_compile_options(unikraft_ide PRIVATE ${UK_IDE_OPTIONS})
endif ()
