#ifndef SHMEMBENCH_COLLECTIVE_TIMING_H
#define SHMEMBENCH_COLLECTIVE_TIMING_H

#include "shmembench.h"

/* A legacy collective can return before the other PEs have finished using
   pSync. Keep the reuse barriers outside the measured intervals. */
#ifdef USE_14
#define MEASURE_COLLECTIVE(opts, average, call)                                \
  do {                                                                         \
    for (int j = 0; j < (opts)->warmups; ++j) {                                \
      shmem_barrier_all();                                                     \
      call;                                                                    \
    }                                                                          \
    double elapsed = 0;                                                        \
    for (int j = 0; j < (opts)->ntimes; ++j) {                                 \
      shmem_barrier_all();                                                     \
      double start = mysecond();                                               \
      call;                                                                    \
      if (j == (opts)->ntimes - 1)                                             \
        shmem_quiet();                                                         \
      elapsed += mysecond() - start;                                           \
    }                                                                          \
    (average) = elapsed * 1e6 / (opts)->ntimes;                                \
  } while (0)
#else
#define MEASURE_COLLECTIVE(opts, average, call)                                \
  do {                                                                         \
    shmem_barrier_all();                                                       \
    for (int j = 0; j < (opts)->warmups; ++j) {                                \
      call;                                                                    \
    }                                                                          \
    shmem_barrier_all();                                                       \
    double start = mysecond();                                                 \
    for (int j = 0; j < (opts)->ntimes; ++j) {                                 \
      call;                                                                    \
    }                                                                          \
    shmem_quiet();                                                             \
    (average) = (mysecond() - start) * 1e6 / (opts)->ntimes;                   \
  } while (0)
#endif

#endif
