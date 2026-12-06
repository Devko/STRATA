/* See benchid.h. Not a loop: the one *.ti.c file that only answers which compiler built it. */
#include "benchid.h"

int strata_bench_cl6x(void) {
#ifdef __TI_COMPILER_VERSION__
    return 1;
#else
    return 0;
#endif
}
