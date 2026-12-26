/**
  @file shmem_alltoalls.c
  @brief Implementation of the shmem_alltoalls benchmarks
  @author Michael Beebe (Texas Tech University)
*/

#include "shmem_alltoalls.h"
#include <stdint.h>

/**
  @brief Run the bandwidth benchmark for shmem_alltoalls
  @param opts Benchmark options given by the user 
 */
void bench_shmem_alltoalls_bw(options * opts) {
  /* Ensure there are at least 2 PEs available to run the benchmark */
  if (!check_if_atleast_2_pes()) {
    return;
  }

  /* Variables for message sizes, times, and bandwidths */
  int *msg_sizes;
  double *times, *bandwidths;
  int num_sizes = 0;

#if defined(USE_14)
  typedef uint64_t element_t;
  const char *type_name = "uint64_t";
#else
  typedef long element_t;
  const char *type_name = "long";
#endif
  check_strided_range(opts, shmem_n_pes(), sizeof(element_t));
  setup_bench(opts->min_msg_size, opts->max_msg_size, &num_sizes, &msg_sizes, &times,
              &bandwidths);

  /* Get the number of processing elements (PEs) and PE number */
  int npes = shmem_n_pes();
  int mype = shmem_my_pe();

#if defined(USE_14)
  /* Setup pSync array */
  long *pSync = checked_symmetric_alloc(SHMEM_ALLTOALLS_SYNC_SIZE * sizeof(long));
  for (int i = 0; i < SHMEM_ALLTOALLS_SYNC_SIZE; i++) {
    pSync[i] = SHMEM_SYNC_VALUE;
  }
  shmem_barrier_all();
#endif

  /* Run the benchmark */
  for (int i = 0, size = opts->min_msg_size; size <= opts->max_msg_size; size *= 2, i++) {
    int valid_size = validate_typed_size(size, sizeof(element_t), type_name);
    msg_sizes[i] = valid_size;

    /* Calculate the number of elements based on the validated size */
    int elem_count = calculate_elem_count(valid_size, sizeof(element_t));

    /* Allocate memory for source and destination arrays */
#if defined(USE_14)
    size_t source_stride = elem_count, dest_stride = 1;
#else
    size_t source_stride = DEFAULT_STRIDE, dest_stride = DEFAULT_STRIDE;
#endif
    size_t bytes = (size_t)valid_size * npes;
    element_t *source = checked_symmetric_alloc(bytes * source_stride);
    element_t *dest = checked_symmetric_alloc(bytes * dest_stride);

    /* Initialize the source buffer with data */
    for (int j = 0; j < elem_count * npes; j++) {
      source[j * source_stride] = (element_t)mype + j;
    }

    /* Initialize start and end time */
    double start_time, end_time;

    /* Sync PEs */
    shmem_barrier_all();

    /* Do warmup runs */
    for (int j = 0; j < opts->warmups; j++) {
#if defined(USE_14)
      shmem_alltoalls64(dest, source, dest_stride, source_stride, elem_count, 0, 0, npes, pSync);
#elif defined(USE_15)
      shmem_alltoalls(SHMEM_TEAM_WORLD, dest, source, dest_stride, source_stride, elem_count);
#endif
    }

    shmem_barrier_all();

    /* Start timer */
    start_time = mysecond();

    /* Perform NTIMES shmem_alltoalls operations */
    for (int j = 0; j < opts->ntimes; j++) {
#if defined(USE_14)
      shmem_alltoalls64(dest, source, dest_stride, source_stride, elem_count, 0, 0, npes, pSync);
#elif defined(USE_15)
      shmem_alltoalls(SHMEM_TEAM_WORLD, dest, source, dest_stride, source_stride, elem_count);
#endif
    }
    shmem_quiet();

    /* Stop timer */
    end_time = mysecond();

    /* Calculate the average time per operation in useconds */
    times[i] = (end_time - start_time) * 1e6 / opts->ntimes;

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

  /* Free the memory allocated for message sizes, times, and bandwidths */
  free(msg_sizes);
  free(times);
  free(bandwidths);
}
