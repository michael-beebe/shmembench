/**
  @file shmembench.c
  @author Michael Beebe (Texas Tech University)
 */

#include "shmembench.h"
#include "parse_opts.h"
#include <limits.h>
#include <stdint.h>
#include <time.h>
#include <unistd.h>

/* Function pointer type for benchmarks without stride */
typedef void (*benchmark_func_t)(options *opts);

/* Function pointer type for benchmarks with stride */
typedef void (*benchmark_func_with_stride_t)(options * opts);

/* Function pointer type for benchmarks without message size parameters (like
 * barriers and atomics) */
typedef void (*benchmark_func_no_size_t)(options * opts);

/* Mapping of benchmarks and their types to functions */
typedef struct {
  const char *benchmark;
  const char *benchtype;
  benchmark_func_t func;
  benchmark_func_with_stride_t func_with_stride;
  benchmark_func_no_size_t func_no_size;
  bool uses_stride;
} benchmark_entry_t;

/* Dispatch table for benchmarks */
benchmark_entry_t benchmark_table[] = {
    {"shmem_put", "bw", bench_shmem_put_bw, NULL, NULL, false},
    {"shmem_put", "bibw", bench_shmem_put_bibw, NULL, NULL, false}, 

    {"shmem_get", "bw", bench_shmem_get_bw, NULL, NULL, false},
    {"shmem_get", "bibw", bench_shmem_get_bibw, NULL, NULL, false}, 

    {"shmem_putmem", "bw", bench_shmem_putmem_bw, NULL, NULL, false},
    {"shmem_putmem", "bibw", bench_shmem_putmem_bibw, NULL, NULL, false}, 

    {"shmem_getmem", "bw", bench_shmem_getmem_bw, NULL, NULL, false},
    {"shmem_getmem", "bibw", bench_shmem_getmem_bibw, NULL, NULL, false}, 

    {"shmem_iput", "bw", NULL, bench_shmem_iput_bw, NULL, true},
    {"shmem_iput", "bibw", NULL, bench_shmem_iput_bibw, NULL, true}, 
 
    {"shmem_iget", "bw", NULL, bench_shmem_iget_bw, NULL, true},
    {"shmem_iget", "bibw", NULL, bench_shmem_iget_bibw, NULL, true}, 

    {"shmem_put_nbi", "bw", bench_shmem_put_nbi_bw, NULL, NULL, false},
    {"shmem_put_nbi", "bibw", bench_shmem_put_nbi_bibw, NULL, NULL, false},

    {"shmem_get_nbi", "bw", bench_shmem_get_nbi_bw, NULL, NULL, false},
    {"shmem_get_nbi", "bibw", bench_shmem_get_nbi_bibw, NULL, NULL, false},

    {"shmem_putmem_nbi", "bw", bench_shmem_putmem_nbi_bw, NULL, NULL, false},
    {"shmem_putmem_nbi", "bibw", bench_shmem_putmem_nbi_bibw, NULL, NULL, false},

    {"shmem_getmem_nbi", "bw", bench_shmem_getmem_nbi_bw, NULL, NULL, false},
    {"shmem_getmem_nbi", "bibw", bench_shmem_getmem_nbi_bibw, NULL, NULL, false}, 

    {"shmem_alltoall", "bw", bench_shmem_alltoall_bw, NULL, NULL, false}, 

    {"shmem_alltoalls", "bw", bench_shmem_alltoalls_bw, NULL, NULL, false},

    {"shmem_broadcast", "bw", bench_shmem_broadcast_bw, NULL, NULL, false}, 

    {"shmem_collect", "bw", bench_shmem_collect_bw, NULL, NULL, false}, 

    {"shmem_fcollect", "bw", bench_shmem_fcollect_bw, NULL, NULL, false},
#ifdef USE_15
    {"shmem_alltoallmem", "bw", bench_shmem_alltoallmem_bw, NULL, NULL, false},
    {"shmem_alltoallsmem", "bw", bench_shmem_alltoallsmem_bw, NULL, NULL, false},
    {"shmem_broadcastmem", "bw", bench_shmem_broadcastmem_bw, NULL, NULL, false},
    {"shmem_collectmem", "bw", bench_shmem_collectmem_bw, NULL, NULL, false},
    {"shmem_fcollectmem", "bw", bench_shmem_fcollectmem_bw, NULL, NULL, false},
#endif

#ifdef SHMEMBENCH_HAS_SCAN
    {"shmem_sum_inscan", "bw", bench_shmem_sum_scan_bw, NULL, NULL, false},
    {"shmem_sum_exscan", "bw", bench_shmem_sum_scan_bw, NULL, NULL, false},
#endif
    {"shmem_and_reduce", "bw", bench_shmem_reduce_bw, NULL, NULL, false},
    {"shmem_or_reduce", "bw", bench_shmem_reduce_bw, NULL, NULL, false},
    {"shmem_xor_reduce", "bw", bench_shmem_reduce_bw, NULL, NULL, false},
    {"shmem_max_reduce", "bw", bench_shmem_reduce_bw, NULL, NULL, false},
    {"shmem_min_reduce", "bw", bench_shmem_reduce_bw, NULL, NULL, false},
    {"shmem_sum_reduce", "bw", bench_shmem_reduce_bw, NULL, NULL, false},
    {"shmem_prod_reduce", "bw", bench_shmem_reduce_bw, NULL, NULL, false},

    {"shmem_barrier_all", "latency", NULL, NULL,
     bench_shmem_barrier_all_latency, false},

    {"shmem_atomic_add", "latency", NULL, NULL, bench_shmem_atomic_add_latency,
     false}, 
    {"shmem_atomic_compare_swap", "latency", NULL, NULL,
     bench_shmem_atomic_compare_swap_latency, false}, 
#ifdef USE_15
    {"shmem_atomic_fetch_nbi", "latency", NULL, NULL,
     bench_shmem_atomic_fetch_nbi_latency, false},
#endif
    {"shmem_atomic_fetch", "latency", NULL, NULL,
     bench_shmem_atomic_fetch_latency, false}, 
    {"shmem_atomic_inc", "latency", NULL, NULL, bench_shmem_atomic_inc_latency,
     false}, 
    {"shmem_atomic_set", "latency", NULL, NULL, bench_shmem_atomic_set_latency,
     false}, 
    {"shmem_atomic_swap", "latency", NULL, NULL,
     bench_shmem_atomic_swap_latency, false}}; 

/**
  @brief Run the selected benchmark
  @param opts Benchmark options given by the user 
 */
bool run_benchmark(options *opts) {
  for (int i = 0; i < sizeof(benchmark_table) / sizeof(benchmark_entry_t);
       i++) {
    if (!opts->workload_controls &&
        strcmp(opts->bench, benchmark_table[i].benchmark) == 0 &&
        strcmp(opts->benchtype, benchmark_table[i].benchtype) == 0) {
      if (benchmark_table[i].func_no_size != bench_shmem_barrier_all_latency &&
          !check_if_atleast_2_pes())
        return false;
      if (benchmark_table[i].uses_stride) {
        benchmark_table[i].func_with_stride(opts);
      } else if (benchmark_table[i].func != NULL) {
        benchmark_table[i].func(opts);
      } else if (benchmark_table[i].func_no_size != NULL) {
        benchmark_table[i].func_no_size(opts);
      }
      return true;
    }
  }
  if (run_workload(opts)) return true;
  if (shmem_my_pe() == 0) {
    fprintf(stderr, "Error: Benchmark or benchtype not found.\n");
  }
  return false;
}

/**
  @brief Calculate bandwidth based on message size and time
  @param size Message size for the test in bytes
  @param time Time taken for the operation in microseconds
  @return The calculated bandwidth in MiB/s
 */
double calculate_bw(int size, double time) {
  if (time <= 0.0) {
    return 0.0;
  }
  return (size / (1024.0 * 1024.0)) / (time / 1e6);
}

// /**
//   @brief Calculate collective bandwidth based on message size,
//     time, and number of PEs
//   @param size Message size for the test in bytes
//   @param time Time taken for the operation in microseconds
//   @param npes Number of PEs involved in the collective operation
//   @return The calculated collective bandwidth in MiB/s
//  */
// double calculate_collective_bw(int size, double time, int npes) {
//   return (size * npes / (1024.0 * 1024.0)) / (time / 1e6);
// }

/**
  @brief Calculate bidirectional bandwidth based on message size and time
  @param size Message size for the test in bytes
  @param time Time taken for the operation in microseconds
  @return The calculated bidirectional bandwidth in MiB/s
 */
double calculate_bibw(int size, double time) {
  if (time <= 0.0) {
    return 0.0;
  }
  return (2 * size / (1024.0 * 1024.0)) / (time / 1e6);
}

/**
  @brief Calculate latency based on time
  @param time Time taken for the operation in microseconds
  @return The calculated latency in microseconds
 */
double calculate_latency(double time) { return time; }

static void display_results_header(bool latency) {
  printf("==============================================\n");
  printf("===          Benchmark Results             ===\n");
  printf("==============================================\n");

  if (latency) {
    printf("%-16s %-16s\n", "Message Size", "Latency (us)");
  } else {
    printf("%-16s %-16s %-14s\n", "Message Size", "Avg Time (us)", "Avg MiB/s");
  }
}

void display_result(int index, int num_sizes, int size, double time,
                    double result, const char *benchtype) {
  if (shmem_my_pe() == 0) {
    bool latency = strcmp(benchtype, "latency") == 0;
    if (index == 0)
      display_results_header(latency);
    if (latency) {
      printf("%-16d %-16.2f\n", size, result);
    } else {
      printf("%-16d %-16.2f %-14.2f\n", size, time, result);
    }
    if (index + 1 == num_sizes)
      printf("\n");
    flush_result(size);
  }

  /* Keep peers out of the next size until PE 0 finishes writing. */
  shmem_barrier_all();
}

void flush_result(size_t bytes) {
  if (ferror(stdout) || fflush(stdout) == EOF) {
    fprintf(stderr, "PE 0: Failed to write benchmark result to stdout "
                    "for message size %zu bytes\n", bytes);
    shmem_global_exit(EXIT_FAILURE);
  }
}

/**
  @brief Display results for atomic latency benchmarks
  @param benchmark The name of the benchmark (e.g., "shmem_atomic_add")
  @param total_time The total time taken for the operations in microseconds
  @param ntimes The number of times the operation was performed
 */
void display_atomic_latency_results(const char *benchmark, double total_time,
                                    int ntimes) {
  double avg_time = total_time / ntimes;

  printf("==============================================\n");
  printf("%s Latency        \n", benchmark);
  printf("==============================================\n");
  printf("Avg Time per Operation (us):   %.2f\n", avg_time);
  printf("Total Time for %d Operations (us): %.2f\n", ntimes, total_time);
  printf("==============================================\n");
}

/**
  @return Current time in seconds
 */
double mysecond(void) {
  /* Use clock_gettime with CLOCK_MONOTONIC for higher resolution and to
     avoid issues with system clock adjustments. Returns seconds as a
     double. */
#if defined(_POSIX_TIMERS) && !defined(__APPLE__)
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) {
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1.e-9;
  }
  /* Fallback to gettimeofday if clock_gettime isn't available or fails. */
  struct timeval tp;
  gettimeofday(&tp, NULL);
  return ((double)tp.tv_sec + (double)tp.tv_usec * 1.e-6);
#else
  struct timeval tp;
  gettimeofday(&tp, NULL);
  return ((double)tp.tv_sec + (double)tp.tv_usec * 1.e-6);
#endif
}

/**
  @brief Check if there are exactly 2 PEs
  @return True if there are exactly 2 PEs, false otherwise
 */
bool check_if_exactly_2_pes(void) {
  if (shmem_n_pes() != 2) {
    if (shmem_my_pe() == 0) {
      printf(RED_COLOR "\nERROR: " RESET_COLOR "This test requires"
                       " exactly 2 PEs!\n\n");
    }
    return false;
  }
  return true;
}

/**
  @brief Check if there are at least 2 PEs
  @return True if there are at least 2 PEs, false otherwise
 */
bool check_if_atleast_2_pes(void) {
  if (!(shmem_n_pes() >= 2)) {
    if (shmem_my_pe() == 0) {
      printf(RED_COLOR "\nERROR: " RESET_COLOR "This test requires"
                       " at least 2 PEs!\n\n");
    }
    return false;
  }
  return true;
}

void *checked_symmetric_alloc(size_t bytes) {
  void *p = shmem_malloc(bytes);
  if (!p) {
    fprintf(stderr, "PE %d: symmetric allocation failed (%zu bytes)\n",
            shmem_my_pe(), bytes);
    shmem_global_exit(EXIT_FAILURE);
  }
  return p;
}

/* Check the largest size actually visited, before allocating any buffers. */
void check_strided_range(const options *opts, int npes, size_t width) {
  int size = opts->min_msg_size;
  if (size <= 0 || opts->max_msg_size < size || opts->max_msg_size > INT_MAX / 2)
    return; /* setup_bench diagnoses invalid ranges. */
  while (size <= opts->max_msg_size / 2)
    size *= 2;

  size_t elements = size / width;
  size_t stride = npes == 1 ? opts->stride : DEFAULT_STRIDE;
#ifdef USE_14
  if (npes > 1 && width == sizeof(uint64_t))
    stride = elements; /* shmem_alltoalls64 source stride */
#endif
  /* Bandwidth uses int bytes. RMA and byte collectives also used signed
     element counts; reject overflowing requests even for a fixed stride. */
  if ((npes == 1 && opts->stride <= 0) || size > INT_MAX / npes ||
      ((npes == 1 || width == 1) && elements * npes > INT_MAX / stride) ||
      (stride && (size_t)size * npes > SIZE_MAX / stride)) {
    fprintf(stderr, "PE %d: strided size overflow for %s\n", shmem_my_pe(),
            opts->bench);
    shmem_global_exit(EXIT_FAILURE);
  }
}

/**
  @brief Setup the benchmark by calculating the number of message
         sizes and allocating arrays
  @param min_msg_size Minimum message size for the benchmark in bytes
  @param max_msg_size Maximum message size for the benchmark in bytes
  @param num_sizes Pointer to store the number of message sizes
  @param msg_sizes Pointer to an array to store the message sizes
  @param times Pointer to an array to store the timing results
  @param results Pointer to an array to store the results
                (e.g., bandwidth or latency)
  @return True if setup was successful, false otherwise
 */
bool setup_bench(int min_msg_size, int max_msg_size, int *num_sizes,
                 int **msg_sizes, double **times, double **results) {
  if (min_msg_size <= 0 || max_msg_size < min_msg_size ||
      max_msg_size > INT_MAX / 2) {
    if (!shmem_my_pe())
      fprintf(stderr, "Invalid message size range\n");
    shmem_barrier_all();
    shmem_global_exit(EXIT_FAILURE);
  }
  /* Determine the number of message sizes */
  *num_sizes = 0;
  for (int size = min_msg_size; size <= max_msg_size; size *= 2) {
    (*num_sizes)++;
  }

  /* Allocate memory for arrays */
  *msg_sizes = (int *)malloc(*num_sizes * sizeof(int));
  *times = (double *)malloc(*num_sizes * sizeof(double));
  *results = (double *)malloc(*num_sizes * sizeof(double));

  if (*msg_sizes == NULL || *times == NULL || *results == NULL ||
      *num_sizes <= 0) {
    printf(RED_COLOR "\nERROR: " RESET_COLOR "Unable to set up test!\n\n");
    shmem_global_exit(EXIT_FAILURE);
  }

  return true;
}

/**
 * @brief Displays the ASCII art logo.
 *
 * This function prints out the ASCII art logo for the benchmark suite.
 */
void display_logo() {
  printf("     _                   _               _   \n"
         " ___| |_ _____ ___ _____| |_ ___ ___ ___| |_ \n"
         "|_ -|   |     | -_|     | . | -_|   |  _|   |\n"
         "|___|_|_|_|_|_|___|_|_|_|___|___|_|_|___|_|_|\n");
}

/**
 * @brief Displays information about the test suite.
 *
 * This function prints out information about the OpenSHMEM library being
 * tested, including the library name, version, the number of PEs
 * (Processing Elements), and the benchmark that's being tested
 *
 * @param shmem_name Name of the OpenSHMEM library.
 * @param shmem_version Version of the OpenSHMEM library.
 * @param npes Number of PEs (Processing Elements).
 * @param benchmark Selected benchmark
 * @param benchtype The type of benchmark to run, either "bw", "bibw", or
 *"latency"
 * @param min_msg_size Minimum message size for test in bytes
 * @param max_msg_size Maximum message size for test in bytes
 * @param ntimes Number of times the benchmark should run
 * @param warmups Number of untimed warmup iterations
 * @param stride Stride value to use for the benchmark (only applicable to
 *certain benchmarks)
 */
void display_header(char *shmem_name, char *shmem_version, int npes,
                    char *benchmark, char *benchtype, int min_msg_size,
                    int max_msg_size, int ntimes, int warmups, int stride) {
  printf("\n");
  printf("==============================================\n");
  printf("===          Test Information              ===\n");
  printf("==============================================\n");
  printf("  OpenSHMEM Name:         %s\n", shmem_name);
  printf("  OpenSHMEM Version:      %s\n", shmem_version);
  printf("\n");
  printf("  Number of PEs:          %d\n", npes);
  printf("  Benchmark:              %s\n", benchmark);
  printf("  Benchmark Type:         %s\n", benchtype);
  if (strstr(benchmark, "atomic") == NULL &&
      strstr(benchmark, "shmem_barrier_all") == NULL) {
    printf("  Min Msg Size (bytes):   %d\n", min_msg_size);
    printf("  Max Msg Size (bytes):   %d\n", max_msg_size);
  }
  printf("  Ntimes:                 %d\n", ntimes);
  printf("  Warmups:                %d\n", warmups);
  if (strcmp(benchmark, "shmem_iput") == 0 ||
      strcmp(benchmark, "shmem_iget") == 0) {
    printf("  Stride:                 %d\n", stride);
  }
  printf("\n");
}

/**
  @brief Validate message size for typed operations.
  Ensures the size is a multiple of the specified type size.
  If size is invalid, prints error message and terminates program.
  @param size The requested message size in bytes
  @param type_size Size of the datatype (e.g., sizeof(long))
  @param type_name String name of the type (for error messages)
  @return The validated message size
 */
int validate_typed_size(int size, size_t type_size, const char *type_name) {
  if (size < type_size) {
    if (shmem_my_pe() == 0) {
      fprintf(
          stderr,
          "ERROR: Minimum message size (%d) is less than sizeof(%s) (%ld).\n",
          size, type_name, type_size);
      fprintf(stderr,
              "       Message sizes must be at least sizeof(%s) bytes.\n",
              type_name);
    }
    shmem_finalize();
    exit(EXIT_FAILURE);
  }

  // If size is not a multiple of type_size, terminate program
  int remainder = size % type_size;
  if (remainder != 0) {
    if (shmem_my_pe() == 0) {
      fprintf(
          stderr,
          "ERROR: Message size (%d) is not a multiple of sizeof(%s) (%ld).\n",
          size, type_name, type_size);
      fprintf(stderr, "       Message sizes must be multiples of sizeof(%s).\n",
              type_name);
    }
    shmem_finalize();
    exit(EXIT_FAILURE);
  }

  return size;
}

/**
  @brief Calculate the number of elements needed based on byte size
  @param byte_size Desired message size in bytes
  @param type_size Size of each element in bytes
  @return Number of elements
 */
int calculate_elem_count(int byte_size, size_t type_size) {
  int elem_count = byte_size / type_size;
  if (elem_count == 0)
    elem_count = 1;
  return elem_count;
}
