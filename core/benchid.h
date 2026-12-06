/* Which compiler built STRATA's hot loops, for BENCH's report (core/bench.hpp). The *.ti.c files
 * go through TI's cl6x in the build that ships and through GCC in the GCC-only build and on the
 * host, so a function in one of them can say which: the report names the build its figures
 * belong to, and a file dropped into a thread a week later still says it. */
#ifndef STRATA_BENCHID_H
#define STRATA_BENCHID_H

#ifdef __cplusplus
extern "C" {
#endif

/* 1 when this file was compiled by cl6x, 0 otherwise. */
int strata_bench_cl6x(void);

#ifdef __cplusplus
}
#endif

#endif
