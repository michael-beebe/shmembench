#include "shmem_scan.h"
#include "shmembench.h"

#ifdef SHMEMBENCH_HAS_SCAN
void bench_shmem_sum_scan_bw(options *opts) {
  if (!check_if_atleast_2_pes())
    shmem_global_exit(EXIT_FAILURE);

  int rank = shmem_my_pe();
  bool inclusive = strcmp(opts->bench, "shmem_sum_inscan") == 0;
  int (*scan)(shmem_team_t, unsigned long *, const unsigned long *, size_t) =
      inclusive ? shmem_ulong_sum_inscan : shmem_ulong_sum_exscan;
  int *sizes, num_sizes;
  double *times, *bandwidths;
  setup_bench(opts->min_msg_size, opts->max_msg_size, &num_sizes, &sizes,
              &times, &bandwidths);

  for (int i = 0, size = opts->min_msg_size; i < num_sizes; ++i, size *= 2) {
    sizes[i] = validate_typed_size(size, sizeof(unsigned long), "unsigned long");
    size_t count = size / sizeof(unsigned long);
    unsigned long *source = shmem_malloc(size);
    unsigned long *dest = shmem_malloc(size);
    if (!source || !dest)
      shmem_global_exit(EXIT_FAILURE);
    for (size_t k = 0; k < count; ++k)
      source[k] = rank + 1UL + k;

    shmem_barrier_all();
    for (int j = 0; j < opts->warmups; ++j)
      if (scan(SHMEM_TEAM_WORLD, dest, source, count))
        shmem_global_exit(EXIT_FAILURE);
    memset(dest, 0xff, size);
    shmem_barrier_all();
    double start = mysecond();
    for (int j = 0; j < opts->ntimes; ++j)
      if (scan(SHMEM_TEAM_WORLD, dest, source, count))
        shmem_global_exit(EXIT_FAILURE);
    shmem_quiet();
    // PE 0 can finish its prefix before other PEs receive their inputs.
    static double local_time, max_time;
    local_time = (mysecond() - start) * 1e6 / opts->ntimes;
    if (shmem_double_max_reduce(SHMEM_TEAM_WORLD, &max_time, &local_time, 1))
      shmem_global_exit(EXIT_FAILURE);
    times[i] = max_time;
    bandwidths[i] = calculate_bw(size, times[i]);

    unsigned long long n = rank + inclusive;
    for (size_t k = 0; k < count; ++k) {
      unsigned long expected = n * (n + 1) / 2 + n * k;
      if (dest[k] != expected) {
        fprintf(stderr, "PE %d: %s mismatch at element %zu\n", rank,
                opts->bench, k);
        shmem_global_exit(EXIT_FAILURE);
      }
    }
    shmem_barrier_all();
    shmem_free(dest);
    shmem_free(source);
  }
  if (rank == 0)
    display_results(times, sizes, bandwidths, "bw", num_sizes);
  free(sizes);
  free(times);
  free(bandwidths);
}
#endif
