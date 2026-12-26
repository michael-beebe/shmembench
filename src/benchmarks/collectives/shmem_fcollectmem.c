/**
  @file shmem_fcollectmem.c
  @brief Implementation of the shmem_fcollectmem benchmarks.
  @author Michael Beebe (Texas Tech University)
 */

#include "shmem_fcollectmem.h"

/**
  @brief Run the bandwidth benchmark for shmem_fcollectmem
  @param opts Benchmark options given by the user 
 */
void bench_shmem_fcollectmem_bw(options * opts) {
  /* Ensure there are at least 2 PEs available to run the benchmark */
  if (!check_if_atleast_2_pes()) {
    return;
  }

  /* Variables for message sizes, times, and bandwidths */
  int *msg_sizes;
  double *times, *bandwidths;
  int num_sizes = 0;

  /* Setup benchmark */
  setup_bench(opts->min_msg_size, opts->max_msg_size, &num_sizes, &msg_sizes, &times,
              &bandwidths);

  /* Get the number of processing elements (PEs) */
  int npes = shmem_n_pes();

  /* Run the benchmark */
  for (int i = 0, size = opts->min_msg_size; size <= opts->max_msg_size; size *= 2, i++) {
    msg_sizes[i] = size;

    /* Source array for shmem_fcollect */
    unsigned char *source = (unsigned char *)shmem_malloc(size);
    /* Destination array needs to be able to hold npes * elem_count elements */
    unsigned char *dest = (unsigned char *)shmem_malloc(npes * size);

    /* Initialize the source buffer with data */
    for (int j = 0; j < size; j++) {
      source[j] = (unsigned char) j;
    }

    double start_time, end_time;

    /* Sync PEs */
    shmem_barrier_all();

    /* Do warmup runs */
    for (int j = 0; j < opts->warmups; j++) {
#if defined(USE_15)
      shmem_fcollect(SHMEM_TEAM_WORLD, dest, source, size);
#endif
    }
    
    shmem_barrier_all();

    /* Start timer */
    start_time = mysecond();

    /* Perform the shmem_fcollect operation for the specified number of times */
    for (int j = 0; j < opts->ntimes; j++) {
#if defined(USE_15)
      shmem_fcollect(SHMEM_TEAM_WORLD, dest, source, size);
#endif
    }
    shmem_quiet();

    /* Stop timer */
    end_time = mysecond();

    /* Calculate average time per operation in useconds */
    times[i] = (end_time - start_time) * 1e6 / opts->ntimes;

    /* Calculate bandwidth */
    bandwidths[i] = calculate_bw(size, times[i]);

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
