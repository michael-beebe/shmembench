/**
  @file shmem_alltoallsmem.c
  @brief Implementation of the shmem_alltoallsmem benchmarks
  @author Michael Beebe (Texas Tech University)
*/

#include "shmem_alltoallsmem.h"

/**
  @brief Run the bandwidth benchmark for shmem_alltoallsmem
  @param opts Benchmark options given by the user 
 */
void bench_shmem_alltoallsmem_bw(options * opts) {
  /* Ensure there are at least 2 PEs available to run the benchmark */
  if (!check_if_atleast_2_pes()) {
    return;
  }

  /* Variables for message sizes, times, and bandwidths */
  int *msg_sizes;
  double *times, *bandwidths;
  int num_sizes = 0;

  check_strided_range(opts, shmem_n_pes(), 1);
  setup_bench(opts->min_msg_size, opts->max_msg_size, &num_sizes, &msg_sizes, &times,
              &bandwidths);

  /* Get the number of processing elements (PEs) and PE number */
  int npes = shmem_n_pes();
  int mype = shmem_my_pe();

  /* Run through the benchmark */
  for (int i = 0, size = opts->min_msg_size; size <= opts->max_msg_size; size *= 2, i++) {
    /* Save message size */
    msg_sizes[i] = size;

    /* Allocate memory for source and destination arrays */
    size_t bytes = (size_t)size * npes * DEFAULT_STRIDE;
    unsigned char *source = checked_symmetric_alloc(bytes);
    unsigned char *dest = checked_symmetric_alloc(bytes);

    /* Initialize the source buffer with data */
    for (int j = 0; j < size * npes; j++) {
      source[j * DEFAULT_STRIDE] = (unsigned char)((unsigned)mype + j);
    }

  /* Initialize start and end time */
    double start_time, end_time;

    /* Sync PEs */
    shmem_barrier_all();

    /* Do warmup runs */
    for (int j = 0; j < opts->warmups; j++) {
#if defined(USE_15)
      shmem_alltoallsmem(SHMEM_TEAM_WORLD, dest, source, DEFAULT_STRIDE, DEFAULT_STRIDE, size);
#endif
    }

    shmem_barrier_all();

    /* Start timer */
    start_time = mysecond();

    /* Perform NTIMES shmem_alltoallsmem operations */
    for (int j = 0; j < opts->ntimes; j++) {
#if defined(USE_15)
      shmem_alltoallsmem(SHMEM_TEAM_WORLD, dest, source, DEFAULT_STRIDE, DEFAULT_STRIDE, size);
#endif
    }
    shmem_quiet();
    
    /* Stop timer */
    end_time = mysecond();

    /* Calculate the average time per operation in useconds */
    times[i] = (end_time - start_time) * 1e6 / opts->ntimes;

    /* Calculate bandwidth */
    bandwidths[i] = calculate_bw(size * npes, times[i]);

    /* Free the allocated memory for source and destination arrays */
    shmem_free(source);
    shmem_free(dest);

    display_result(i, num_sizes, msg_sizes[i], times[i], bandwidths[i], "bw");
  }

  /* Free the memory allocated for message sizes, times, and bandwidths */
  free(msg_sizes);
  free(times);
  free(bandwidths);
}
