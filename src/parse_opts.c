/**
  @file parse_opts.c @details Parse the runtime options from the command line @author Michael Beebe (Texas Tech University)
 */

#include "parse_opts.h"
#include "benchmarks/collectives/shmem_scan.h"
#include <errno.h>
#include <limits.h>

static int parse_count(const char *value, int min, int max) {
  char *end;
  errno = 0;
  long count = strtol(value, &end, 10);
  if (errno == ERANGE || end == value || *end || count < min || count > max)
    return -1;
  return (int)count;
}

/**
  @brief Parses runtime options
  @param argc Number of command-line arguments.
  @param argv Array of command-line argument strings.
  @param opts Reference to the test options structure.
  @return True if parsing is successful, false otherwise.
 */
bool parse_opts(int argc, char *argv[], options *opts) {
  /* Initialize all options to default values */
  memset(opts, 0, sizeof(*opts));

  /* Set default value for Warmup Rounds */

  opts->warmups = DEFAULT_WARMUP_ITERATIONS;

  /* Set default values for min_msg_size, max_msg_size, ntimes, and stride */
  opts->min_msg_size = 8;
  opts->max_msg_size = 1024;
  opts->ntimes = 10;
  opts->stride = DEFAULT_STRIDE;
  opts->window = 1;
  opts->block_size = 1;
  opts->ready = true;
  opts->target = "peer";

  /* Define runtime options */
  static struct option long_options[] = {
      {"bench", required_argument, 0, 0},
      {"benchtype", required_argument, 0, 0},
      {"min", required_argument, 0, 0},
      {"max", required_argument, 0, 0},
      {"ntimes", required_argument, 0, 'n'},
      {"warmup", required_argument, 0, 'a'},
      {"warmups", required_argument, 0, 'a'},
      {"stride", required_argument, 0, 0},
      {"window", required_argument, 0, 'w'},
      {"contexts", required_argument, 0, 'c'},
      {"compute-us", required_argument, 0, 'u'},
      {"block-size", required_argument, 0, 'b'},
      {"target", required_argument, 0, 't'},
      {"ready", required_argument, 0, 'r'},
      {"mask", required_argument, 0, 'm'},
      {"help", no_argument, 0, 0},
      {0, 0, 0, 0} /* Terminator */
  };

  /* Change what errors getopt_long will print */
  opterr = 1;

  int option_index = 0;
  int c;
  while ((c = getopt_long(argc, argv, "", long_options, &option_index)) != -1) {
    if (c == 0) {
      const char *option_name = long_options[option_index].name;

      if (strcmp(option_name, "bench") == 0) {
        free(opts->bench);
        opts->bench = strdup(optarg);
      } else if (strcmp(option_name, "benchtype") == 0) {
        if (strcmp(optarg, "bw") == 0 || strcmp(optarg, "bibw") == 0 ||
            strcmp(optarg, "latency") == 0 || strcmp(optarg, "issue") == 0 ||
            strcmp(optarg, "quiet") == 0 || strcmp(optarg, "window") == 0) {
          free(opts->benchtype);
          opts->benchtype = strdup(optarg);
          if (!opts->benchtype)
            return false;
        } else {
          if (shmem_my_pe() == 0) {
            fprintf(stderr,
                    "Invalid benchtype specified: %s. "
                    "Must be bw, bibw, latency, issue, quiet, or window.\n",
                    optarg);
          }
          return false;
        }
      } else if (strcmp(option_name, "min") == 0 ||
                 strcmp(option_name, "max") == 0) {
        /* Legacy atomics and barriers ignore the message size range. */
        int size = parse_count(optarg, 1, INT_MAX);
        if (strcmp(option_name, "min") == 0)
          opts->min_msg_size = size;
        else
          opts->max_msg_size = size;
      } else if (strcmp(option_name, "stride") == 0) {
        opts->stride = parse_count(optarg, 1, INT_MAX);
      } else if (strcmp(option_name, "help") == 0) {
        opts->help = true;
      }
      continue;
    }
    if (c == '?') return false;
    if (c != 'n' && c != 'a')
      opts->workload_controls = true;
    if (c == 't') {
      if (strcmp(optarg, "peer") && strcmp(optarg, "self") &&
          strcmp(optarg, "random") && strcmp(optarg, "contended")) {
        if (!shmem_my_pe())
          fprintf(stderr, "Invalid --target: %s\n", optarg);
        return false;
      }
      opts->target = optarg;
      opts->target_explicit = true;
      continue;
    }
    int min = c == 'n' || c == 'w' || c == 'b' ? 1 : 0;
    int max = c == 'm' ? 100 : c == 'r' ? 1 : INT_MAX;
    int count = parse_count(optarg, min, max);
    if (count < 0) {
      if (!shmem_my_pe())
        fprintf(stderr,
                "Invalid --%s count: '%s'. Must be an integer "
                "from %d to %d.\n",
                long_options[option_index].name, optarg, min, max);
      return false;
    }
    switch (c) {
    case 'n':
      opts->ntimes = count;
      break;
    case 'a':
      opts->warmups = count;
      break;
    case 'w':
      opts->window = count;
      break;
    case 'c':
      opts->contexts = count;
      break;
    case 'u':
      opts->compute_us = count;
      break;
    case 'b':
      opts->block_size = count;
      break;
    case 'm':
      opts->mask = count;
      break;
    case 'r':
      opts->ready = count != 0;
      break;
    default:
      return false;
    }
  }

  /* return false if benchmark not specified */
  if (opts->help) return true;
  if (!opts->bench || !*opts->bench || optind != argc) {
    return false;
  }

  /* Set default benchtype if not provided by user */
  if (opts->benchtype == NULL || strlen(opts->bench) == 0) {
    /* Atomics: default to latency */
    if (strstr(opts->bench, "atomic") != NULL) {
      opts->benchtype = strdup("latency");
    }
    /* Barrier: default to latency */
    else if (strcmp(opts->bench, "shmem_barrier_all") == 0) {
      opts->benchtype = strdup("latency");
    }
#ifdef SHMEMBENCH_HAS_SCAN
    else if (strcmp(opts->bench, "shmem_sum_inscan") == 0 ||
             strcmp(opts->bench, "shmem_sum_exscan") == 0) {
      opts->benchtype = strdup("bw");
    }
#endif
    else if (strstr(opts->bench, "_reduce") != NULL) {
      opts->benchtype = strdup("bw");
    }
    /* Collectives and pt2pt RMA: default to bw */
    else if (strcmp(opts->bench, "shmem_put") == 0 ||
             strcmp(opts->bench, "shmem_putmem") == 0 ||
             strcmp(opts->bench, "shmem_iput") == 0 ||
             strcmp(opts->bench, "shmem_get") == 0 ||
             strcmp(opts->bench, "shmem_getmem") == 0 ||
             strcmp(opts->bench, "shmem_iget") == 0 ||
             strcmp(opts->bench, "shmem_put_nbi") == 0 ||
             strcmp(opts->bench, "shmem_putmem_nbi") == 0 ||
             strcmp(opts->bench, "shmem_get_nbi") == 0 ||
             strcmp(opts->bench, "shmem_getmem_nbi") == 0 ||
             strcmp(opts->bench, "shmem_alltoall") == 0 ||
             strcmp(opts->bench, "shmem_alltoallmem") == 0 ||
             strcmp(opts->bench, "shmem_alltoalls") == 0 ||
             strcmp(opts->bench, "shmem_alltoallsmem") == 0 ||
             strcmp(opts->bench, "shmem_broadcast") == 0 ||
             strcmp(opts->bench, "shmem_broadcastmem") == 0 ||
             strcmp(opts->bench, "shmem_collectmem") == 0 ||
             strcmp(opts->bench, "shmem_collect") == 0 ||
             strcmp(opts->bench, "shmem_fcollect") == 0 ||
             strcmp(opts->bench, "shmem_fcollectmem") == 0) {
      opts->benchtype = strdup("bw");
    }
    else {
      opts->benchtype = strdup("quiet");
    }
  }
  /* Retain the legacy bandwidth benchmarks' invalid-stride fallback. */
  if (opts->stride < 1 && opts->benchtype &&
      (!strcmp(opts->benchtype, "bw") || !strcmp(opts->benchtype, "bibw")))
    opts->stride = DEFAULT_STRIDE;
  return opts->benchtype != NULL;
}

/**
  @brief Displays usage information for the test suite.
  Prints out the usage information and available options.
 */
/* clang-format off */
void display_help() {
  printf("\n\nThis program is a performance benchmark suite for "
         "OpenSHMEM Implementations (v1.4, v1.5 and selected v1.6 APIs)\n");

  printf("\nUsage:  oshrun -np <num PEs> shmembench --bench <routine> "
         "--benchtype <type> [options]\n");

  printf("\nRequired Options:\n");
  printf("  --bench <routine>      Specify the routine to benchmark\n");
  printf("                          Available options:\n");
  printf("                            shmem_put\n");
  printf("                            shmem_putmem\n");
  printf("                            shmem_iput\n");
  printf("                            shmem_get\n");
  printf("                            shmem_getmem\n");
  printf("                            shmem_iget\n");
  printf("                            shmem_put_nbi\n");
  printf("                            shmem_putmem_nbi\n");
  printf("                            shmem_get_nbi\n");
  printf("                            shmem_getmem_nbi\n");
  printf("\n");
  printf("                            shmem_alltoall\n");
  printf("                            shmem_alltoallmem\n");
  printf("                            shmem_alltoalls\n");
  printf("                            shmem_alltoallsmem\n");
  printf("                            shmem_broadcast\n");
  printf("                            shmem_broadcastmem\n");
  printf("                            shmem_collect\n");
  printf("                            shmem_collectmem\n");
  printf("                            shmem_fcollect\n");
  printf("                            shmem_fcollectmem\n");
  printf("                            shmem_{and,or,xor,max,min,sum,prod}_reduce\n");
#ifdef SHMEMBENCH_HAS_SCAN
  printf("                            shmem_sum_inscan\n");
  printf("                            shmem_sum_exscan\n");
#endif
  printf("                            shmem_barrier_all\n");
  printf("\n");
  printf("                            shmem_atomic_add\n");
  printf("                            shmem_atomic_compare_swap\n");
  printf("                            shmem_atomic_fetch\n");
  printf("                            shmem_atomic_fetch_nbi\n");
  printf("                            shmem_atomic_inc\n");
  printf("                            shmem_atomic_set\n");
  printf("                            shmem_atomic_swap\n");
  printf("\n");
  printf("  --benchtype <type>     Set the benchmark type (bw, bibw, latency)\n");
  printf("                           Pt2pt RMA benchmarks support 'bw' (default) and 'bibw'.\n");
  printf("                             - Both 'bw' and 'bibw' report average time per iteration.\n");
  printf("                           Collectives benchmarks support 'bw' (default).\n");
  printf("                             - The 'bw' benchmark also reports average time per iteration.\n");
  printf("                           Atomics default to latency; world barrier accepts one or more PEs.\n");
  printf("\nChecked workloads (see README for supported operations):\n");
  printf("  --benchtype issue|quiet|window   Quiet after timing, per operation, or per window\n");
  printf("  --window <count>       Operations per sample (default: 1)\n");
  printf("  --target peer|self|random|contended  Contention is for atomic ADD only\n");
  printf("  --contexts <count>     Rotate explicit contexts (default: 0, default context)\n");
  printf("  --compute-us <count>   Receiver compute interval for signal overlap (default: 0)\n");
  printf("  --block-size <count>   Elements per ibput/ibget block (default: 1)\n");
  printf("  --ready 0|1            Test readiness (default: 1; waits require 1)\n");
  printf("  --mask <percent>       Excluded array prefix (0-100, default: 0)\n");
  printf("\nOptional Parameters:\n");
  printf("  --min <size>           Minimum message size in bytes (default: 8)\n");
  printf("                            Note: Not applicable for atomic benchmarks.\n");
  printf("                            Note: Not applicable for shmem_barrier_all benchmark.\n");
  printf("\n");
  printf("  --max <size>           Maximum message size in bytes (default: 1024)\n");
  printf("                            Note: Not applicable for atomic benchmarks.\n");
  printf("                            Note: Not applicable for shmem_barrier_all benchmark.\n");
  printf("\n");
  printf("  --ntimes <count>       Number of repetitions.\n");
  printf("                         Average among them is reported (default: 10)\n");
  printf("\n");
  printf("  --warmup <count>       Warmup iterations before timing (default: %d).\n",
         DEFAULT_WARMUP_ITERATIONS);
  printf("                         Zero disables warmup; --warmups is an alias.\n");
  printf("\n");
  printf("  --stride <value>       RMA stride in elements (default: 10)\n");
  printf("\n");
  printf("  --help                 Display this help message\n");

  printf("\nExample Usage:\n");
  printf("   oshrun -np 2 shmembench --bench shmem_put --benchtype bw --min 128 --max 1024 --ntimes 20\n");
  printf("   oshrun -np 2 shmembench --bench shmem_iget --benchtype bw --min 128 --max 1024 --ntimes 20 --stride 20\n");
  printf("   oshrun -np 64 shmembench --bench shmem_broadcast --benchtype bw --min 128 --max 1024 --ntimes 20\n");
  printf("   oshrun -np 64 shmembench --bench shmem_barrier_all --benchtype latency --ntimes 100\n");
  printf("   oshrun -np 6 shmembench --bench shmem_atomic_add --benchtype latency --ntimes 100\n");
  printf("\n");
}
/* clang-format on */
