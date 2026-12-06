    .section .rodata
    .balign 64
    .global uktest_fib_routes
uktest_fib_routes:
    .incbin UKTEST_FIB_ROUTES
    .global uktest_fib_routes_end
uktest_fib_routes_end:
    .section .note.GNU-stack,"",@progbits
