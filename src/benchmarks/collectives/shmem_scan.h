#ifndef SHMEMBENCH_SCAN_H
#define SHMEMBENCH_SCAN_H

#include "parse_opts.h"

#if defined(USE_15) && (SHMEM_MAJOR_VERSION > 1 || \
    (SHMEM_MAJOR_VERSION == 1 && SHMEM_MINOR_VERSION >= 6))
#define SHMEMBENCH_HAS_SCAN 1
void bench_shmem_sum_scan_bw(options *opts);
#endif

#endif
