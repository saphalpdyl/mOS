# Injected after ipsec-mb's project() (CMAKE_PROJECT_intel-ipsec-mb_INCLUDE): its unix.cmake
# overwrites CMAKE_C_FLAGS, but compile options land after those on the command line.
# -mno-red-zone: the library runs in the Unikraft kernel
# -U_FORTIFY_SOURCE: undoes its -D_FORTIFY_SOURCE=2
# Unikraft's libc has no __memcpy_chk
add_compile_options("$<$<COMPILE_LANGUAGE:C>:-mno-red-zone;-U_FORTIFY_SOURCE>")
