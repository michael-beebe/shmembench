/**
  @file shmem_alltoallmem.c
  @brief Implementation of the shmem_alltoallmem benchmark
  @author Michael Beebe (Texas Tech University)
*/

#include "shmem_alltoallmem.h"

/**
  @brief Run the bandwidth benchmark for shmem_alltoallmem
  @param opts Benchmark options given by the user 
 */
void bench_shmem_alltoallmem_bw(options * opts) {
  /* Check the number of PEs before doing anything */
  if (!check_if_atleast_2_pes()) {
    return;
  }

  /* Stuff that will be used throughout the benchmark */
  int *msg_sizes;
  double *times, *bandwidths;
  int num_sizes = 0;

  /* Setup the benchmark */
  setup_bench(opts->min_msg_size, opts->max_msg_size, &num_sizes, &msg_sizes, &times,
              &bandwidths);

  /* Get the number of PEs and PE number */
  int npes = shmem_n_pes();
  int mype = shmem_my_pe();

  /* Run the benchmark */
  for (int i = 0, size = opts->min_msg_size; size <= opts->max_msg_size; size *= 2, i++) {
    /* Save message size */
    msg_sizes[i] = size;

    /* Source and destination arrays for shmem_alltoallmem */
    unsigned char *source = (unsigned char *)shmem_malloc(size * npes);
    unsigned char *dest   = (unsigned char *)shmem_malloc(size * npes);

    /* Initialize source buffer */
    for (int j = 0; j < size * npes; j++) {
      source[j] = (unsigned char) (mype + j);
    }

    /* Initialize start and end time */
    double start_time, end_time;

    /* Sync PEs */
    shmem_barrier_all();

    /* Do warmup runs */
    for (int j = 0; j < opts->warmups; j++) {
#if defined(USE_15)
      shmem_alltoallmem(SHMEM_TEAM_WORLD, dest, source, size);
#endif
    }

    shmem_barrier_all();

    /* Start timer */
    start_time = mysecond();

    /* Perform NTIMES shmem_alltoall operations */
    for (int j = 0; j < opts->ntimes; j++) {
#if defined(USE_15)
      shmem_alltoallmem(SHMEM_TEAM_WORLD, dest, source, size);
#endif
    }
    shmem_quiet();

    /* Stop timer */
    end_time = mysecond();

    /* Calculate average time per operation in useconds */
    times[i] = (end_time - start_time) * 1e6 / opts->ntimes;

    /* Calculate bandwidth */
    bandwidths[i] = calculate_bw(size * npes, times[i]);

    /* Free the buffers */
    shmem_free(source);
    shmem_free(dest);

    display_result(i, num_sizes, msg_sizes[i], times[i], bandwidths[i], "bw");
  }

  /* Free memory */
  free(msg_sizes);
  free(times);
  free(bandwidths);
}
