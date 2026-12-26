/**
  @file shmem_getmem.c
  @author Michael Beebe (Texas Tech University)
*/

#include "shmem_getmem.h"

/**
  @brief Run the bandwidth benchmark for shmem_get
  @param opts Benchmark options given by user 
 */
void bench_shmem_getmem_bw(options * opts) {
  /* Check the number of PEs before doing anything */
  if (!check_if_exactly_2_pes()) {
    return;
  }

  int mype = shmem_my_pe();

  /* Stuff that will be used throughout the benchmark */
  int *msg_sizes;
  double *times, *bandwidths;
  int num_sizes = 0;

  /* Setup the benchmark */
  setup_bench(opts->min_msg_size, opts->max_msg_size, &num_sizes, &msg_sizes, &times,
              &bandwidths);

  /* Run the benchmark */
  for (int i = 0, size = opts->min_msg_size; size <= opts->max_msg_size; size *= 2, i++) {
    /* Save message size */
    msg_sizes[i] = size;

    /* Source and destination byte arrays for the shmem_getmem */
    unsigned char *source = (unsigned char *)shmem_malloc(size);
    unsigned char *dest = (unsigned char *)shmem_malloc(size);

    /* Initialize source buffer */
    for (int j = 0; j < size; j++) {
      source[j] = (unsigned char) j;
    }

    /* Initialize start and end time */
    double start_time, end_time;

    /* Sync PEs */
    shmem_barrier_all();
    
    /* Do warmup runs */
    if (mype == 0) {
      for (int j = 0; j < opts->warmups; j++) {
#if defined(USE_14) || defined(USE_15)
        shmem_getmem(dest, source, size, 1);
#endif
      }
    }

    shmem_barrier_all();

    /* Start timer */
    start_time = mysecond();

    /* Perform opts->ntimes shmem_getmems with P0 */
    if (mype == 0) {
      for (int j = 0; j < opts->ntimes; j++) {
#if defined(USE_14) || defined(USE_15)
        shmem_getmem(dest, source, size, 1);
#endif
      }
    }
    
    /* Stop timer */
    end_time = mysecond();

    /* Calculate average time per operation in useconds */
    times[i] = (end_time - start_time) * 1e6 / opts->ntimes;

    /* Calculate bandwidth using actual bytes transferred */
    bandwidths[i] = calculate_bw(size, times[i]);

    /* Sync PEs */
    shmem_barrier_all();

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

/*************************************************************
  @brief Run the bidirectional bandwidth benchmark for shmem_get
  @param opts Benchmark options given by user 
 *************************************************************/
void bench_shmem_getmem_bibw(options * opts) {
  /* Check the number of PEs before doing anything */
  if (!check_if_exactly_2_pes()) {
    return;
  }

  int mype = shmem_my_pe();
  int peer = (mype == 0) ? 1 : 0;

  /* Stuff that will be used throughout the benchmark */
  int *msg_sizes;
  double *times, *bandwidths;
  int num_sizes = 0;

  /* Setup the benchmark */
  setup_bench(opts->min_msg_size, opts->max_msg_size, &num_sizes, &msg_sizes, &times,
              &bandwidths);

  /* Run the benchmark */
  for (int i = 0, size = opts->min_msg_size; size <= opts->max_msg_size; size *= 2, i++) {
    /* Save message size */
    msg_sizes[i] = size;

    /* Source and destination byte arrays for the shmem_getmem */
    unsigned char *source = (unsigned char *)shmem_malloc(size);
    unsigned char *dest = (unsigned char *)shmem_malloc(size);

    /* Initialize source buffer */
    for (int j = 0; j < size; j++) {
      source[j] = (unsigned char) j;
    }

    /* Initialize start and end time */
    double start_time, end_time;

    /* Sync PEs */
    shmem_barrier_all();

    /* Do warmup runs */
    for (int j = 0; j < opts->warmups; j++) {
#if defined(USE_14) || defined(USE_15)
      shmem_getmem(dest, source, size, peer); /* each PE gets from other PE */
#endif
    }

    shmem_barrier_all();

    /* Start timer */
    start_time = mysecond();

    /* Perform opts->ntimes bidirectional shmem_getmems */
    for (int j = 0; j < opts->ntimes; j++) {
#if defined(USE_14) || defined(USE_15)
      shmem_getmem(dest, source, size, peer); /* each PE gets from other PE */
#endif
    }

    /* Stop timer */
    end_time = mysecond();

    /* Calculate average time per operation in useconds */
    times[i] = (end_time - start_time) * 1e6 / (opts->ntimes);
    /* Calculate bidirectional bandwidth using actual bytes transferred */
    bandwidths[i] = calculate_bibw(size, times[i]);

    /* Sync PEs */
    shmem_barrier_all();

    /* Free the buffers */
    shmem_free(source);
    shmem_free(dest);

    display_result(i, num_sizes, msg_sizes[i], times[i], bandwidths[i], "bibw");
  }

  /* Free memory */
  free(msg_sizes);
  free(times);
  free(bandwidths);
}

/*************************************************************
  @brief Run the latency benchmark for shmem_get
  @param opts Benchmark options given by user 
 *************************************************************/
void bench_shmem_getmem_latency(options * opts) {
  /* Check the number of PEs before doing anything */
  if (!check_if_exactly_2_pes()) {
    return;
  }

  int mype = shmem_my_pe();

  /* Stuff that will be used throughout the benchmark */
  int *msg_sizes;
  double *times, *latencies;
  int num_sizes = 0;

  /* Setup the benchmark */
  setup_bench(opts->min_msg_size, opts->max_msg_size, &num_sizes, &msg_sizes, &times,
              &latencies);

  /* Run the benchmark */
  for (int i = 0, size = opts->min_msg_size; size <= opts->max_msg_size; size *= 2, i++) {
    /* Save message size and allocate byte buffers */
    msg_sizes[i] = size;

    /* Source and destination byte arrays for the shmem_getmem */
    unsigned char *source = (unsigned char *)shmem_malloc(size);
    unsigned char *dest = (unsigned char *)shmem_malloc(size);

    /* Initialize source buffer */
    for (int j = 0; j < size; j++) {
      source[j] = (unsigned char) j;
    }

    /* Initialize total time */
    double total_time = 0.0;

    /* Sync PEs */
    shmem_barrier_all();

    /* Do warmup runs */
    if (mype == 0) {
      for (int j = 0; j < opts->warmups; j++) {
#if defined(USE_14) || defined(USE_15)
        shmem_getmem(dest, source, size, 1);
#endif
      }
    }

    shmem_barrier_all();

    /* Perform opts->ntimes shmem_gets and accumulate total time */
    if (mype == 0) {
      for (int j = 0; j < opts->ntimes; j++) {
        double start_time = mysecond();
#if defined(USE_14) || defined(USE_15)
        shmem_getmem(dest, source, size, 1);
#endif
        double end_time = mysecond();
        total_time += (end_time - start_time) * 1e6;
      }
    }

    /* Calculate average latency per operation in microseconds */
    times[i] = total_time / opts->ntimes;

    /* Record latency */
    latencies[i] = times[i];

    /* Sync PEs */
    shmem_barrier_all();

    /* Free the buffers */
    shmem_free(source);
    shmem_free(dest);

    display_result(i, num_sizes, msg_sizes[i], times[i], latencies[i], "latency");
  }

  /* Free memory */
  free(msg_sizes);
  free(times);
  free(latencies);
}
