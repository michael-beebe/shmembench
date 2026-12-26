/**
  @file shmem_alltoall.c
  @brief Implementation of the shmem_alltoall benchmark
  @author Michael Beebe (Texas Tech University)
*/

#include "shmem_alltoall.h"
#include "timing.h"

/**
  @brief Run the bandwidth benchmark for shmem_alltoall
  @param opts Benchmark options given by the user 
 */
void bench_shmem_alltoall_bw(options * opts) {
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

#if defined(USE_14)
  /* Setup pSync array */
  long *pSync = (long *)shmem_malloc(SHMEM_ALLTOALL_SYNC_SIZE * sizeof(long));
  for (int i = 0; i < SHMEM_ALLTOALL_SYNC_SIZE; i++) {
    pSync[i] = SHMEM_SYNC_VALUE;
  }
  shmem_barrier_all();
#endif

  /* Run the benchmark */
  for (int i = 0, size = opts->min_msg_size; size <= opts->max_msg_size; size *= 2, i++) {
    /* Validate the message size for the long datatype */
    int valid_size = validate_typed_size(size, sizeof(long), "long");
    msg_sizes[i] = valid_size;

    /* Calculate the number of elements based on the validated size */
    int elem_count = calculate_elem_count(valid_size, sizeof(long));

    /* Source and destination arrays for shmem_alltoall */
    long *source = (long *)shmem_malloc(elem_count * npes * sizeof(long));
    long *dest = (long *)shmem_malloc(elem_count * npes * sizeof(long));

    /* Initialize source buffer */
    for (int j = 0; j < elem_count * npes; j++) {
      source[j] = mype + j;
    }

#if defined(USE_14)
    MEASURE_COLLECTIVE(
        opts, times[i],
        shmem_alltoall64(dest, source, elem_count, 0, 0, npes, pSync));
#elif defined(USE_15)
    MEASURE_COLLECTIVE(
        opts, times[i],
        shmem_alltoall(SHMEM_TEAM_WORLD, dest, source, elem_count));
#endif

    /* Calculate bandwidth */
    bandwidths[i] = calculate_bw(valid_size * npes, times[i]);

    /* Free the buffers */
    shmem_free(source);
    shmem_free(dest);

    display_result(i, num_sizes, msg_sizes[i], times[i], bandwidths[i], "bw");
  }

#if defined(USE_14)
  /* Free pSync allocated for OpenSHMEM 1.4 path */
  shmem_free(pSync);
#endif

  /* Free memory */
  free(msg_sizes);
  free(times);
  free(bandwidths);
}
