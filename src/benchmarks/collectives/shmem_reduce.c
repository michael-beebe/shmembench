/**
  @file shmem_reduce.c
  @brief Bandwidth benchmarks for OpenSHMEM reductions.
 */

#include "shmem_reduce.h"
#include "shmembench.h"

#ifdef USE_14
typedef long element;
#define REDUCE(op)                                                             \
  shmem_long_##op##_to_all(dest, source, count, 0, 0, npes,                    \
                           work + (j % 2) * nw,                                \
                           sync + (j % 2) * SHMEM_REDUCE_SYNC_SIZE)
#else
typedef unsigned long element;
#define REDUCE(op)                                                             \
  do {                                                                         \
    if (shmem_ulong_##op##_reduce(SHMEM_TEAM_WORLD, dest, source, count))      \
      shmem_global_exit(EXIT_FAILURE);                                         \
  } while (0)
#endif

void bench_shmem_reduce_bw(options *opts) {
  if (!check_if_atleast_2_pes())
    shmem_global_exit(EXIT_FAILURE);

  int npes = shmem_n_pes(), rank = shmem_my_pe();
  int *sizes, num_sizes;
  double *times, *bandwidths;
  setup_bench(opts->min_msg_size, opts->max_msg_size, &num_sizes, &sizes,
              &times, &bandwidths);

  for (int i = 0, size = opts->min_msg_size; i < num_sizes; ++i, size *= 2) {
    sizes[i] = validate_typed_size(size, sizeof(element), "long");
    int count = size / sizeof(element);
    element *source = shmem_malloc(size);
    element *dest = shmem_malloc(size);
    if (!source || !dest)
      shmem_global_exit(EXIT_FAILURE);
    // One zero per element keeps products and sums bounded for large PE counts.
    for (int k = 0; k < count; ++k) {
      source[k] = rank != k % npes;
    }
#ifdef USE_14
    // A PE may enter the next reduction before all peers have left this one.
    size_t nw = count / 2 + 1;
    if (nw < SHMEM_REDUCE_MIN_WRKDATA_SIZE)
      nw = SHMEM_REDUCE_MIN_WRKDATA_SIZE;
    long *work = shmem_malloc(2 * nw * sizeof(long));
    long *sync = shmem_malloc(2 * SHMEM_REDUCE_SYNC_SIZE * sizeof(long));
    if (!work || !sync)
      shmem_global_exit(EXIT_FAILURE);
    for (size_t k = 0; k < 2 * SHMEM_REDUCE_SYNC_SIZE; ++k)
      sync[k] = SHMEM_SYNC_VALUE;
#endif

#define RUN(op, expected)                                                      \
  if (!strcmp(opts->bench, "shmem_" #op "_reduce")) {                          \
    shmem_barrier_all();                                                       \
    for (int j = 0; j < opts->warmups; ++j) {                                  \
      REDUCE(op);                                                              \
    }                                                                          \
    for (int k = 0; k < count; ++k)                                            \
      dest[k] = (element)-1;                                                   \
    shmem_barrier_all();                                                       \
    double start = mysecond();                                                 \
    for (int j = 0; j < opts->ntimes; ++j) {                                   \
      REDUCE(op);                                                              \
    }                                                                          \
    shmem_quiet();                                                             \
    times[i] = (mysecond() - start) * 1e6 / opts->ntimes;                      \
    for (int k = 0; k < count; ++k) {                                          \
      if (dest[k] != (element)(expected)) {                                    \
        fprintf(stderr, "PE %d: %s mismatch at element %d\n", rank,            \
                opts->bench, k);                                               \
        shmem_global_exit(EXIT_FAILURE);                                       \
      }                                                                        \
    }                                                                          \
  }
    RUN(and, 0);
    RUN(or, 1);
    RUN(xor, (npes - 1) % 2);
    RUN(max, 1);
    RUN(min, 0);
    RUN(sum, npes - 1);
    RUN(prod, 0);
#undef RUN

    bandwidths[i] = calculate_bw(size, times[i]);
    shmem_barrier_all();
#ifdef USE_14
    shmem_free(sync);
    shmem_free(work);
#endif
    shmem_free(dest);
    shmem_free(source);
  }
  if (rank == 0)
    display_results(times, sizes, bandwidths, "bw", num_sizes);
  free(sizes);
  free(times);
  free(bandwidths);
}
