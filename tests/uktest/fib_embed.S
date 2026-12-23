    .section .rodata
    .balign 64
    .global uktest_fib_routes
uktest_fib_routes:
    /* empty when routes.txt wasn't there at build time */
#ifdef UKTEST_FIB_ROUTES
    .incbin UKTEST_FIB_ROUTES
#endif
    .global uktest_fib_routes_end
uktest_fib_routes_end:
    .section .note.GNU-stack,"",@progbits
