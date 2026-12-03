    .section .rodata
    .balign 64
    .global bench_pcap_start
bench_pcap_start:
    .incbin BENCH_EMBED_PCAP
    .global bench_pcap_end
bench_pcap_end:
    .section .note.GNU-stack,"",@progbits