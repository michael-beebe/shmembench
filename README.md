![Logo](extra/logo.png)

Benchmarking suite for OpenSHMEM implementations adhering to either the [v1.4](http://www.openshmem.org/site/sites/default/site_files/OpenSHMEM-1.4.pdf) or [v1.5](http://www.openshmem.org/site/sites/default/site_files/OpenSHMEM-1.5.pdf) specification.

## Building
By default, the Makefile calls `oshcc`. This assumes you have `oshcc` in your PATH, shmem.h in your CPATH/C_INCLUDE_PATH, and OpenSHMEM libraries in your LD_LIBRARY_PATH:
```bash
$ make all USE_SHMEM_VERSION=15 (or 14 for OpenSHMEM 1.4)
```

To specify a custom compiler path:
```bash
$ make all CC=/path/to/oshcc USE_SHMEM_VERSION=15
```

All build artifacts are placed in the `build` directory:
- Object files are stored in `build/src/` and related subdirectories
- The executable is placed in `build/bin/shmembench`

To clean all build artifacts:
```bash
$ make clean
```

## Running
Scan benchmarks report the largest per-PE average time and compute bandwidth
from that time and the input bytes per PE. The timing reduction is not timed.

```text
Usage:  oshrun -np <num PEs> build/bin/shmembench --bench <routine> --benchtype <type> [options]

Required Options:
  --bench <routine>      Specify the routine to benchmark
                          Available options:
                            shmem_put
                            shmem_putmem
                            shmem_iput
                            shmem_get
                            shmem_getmem
                            shmem_iget
                            shmem_put_nbi
                            shmem_putmem_nbi
                            shmem_get_nbi
                            shmem_getmem_nbi

                            shmem_alltoall
                            shmem_alltoallmem
                            shmem_alltoalls
                            shmem_alltoallsmem
                            shmem_broadcast
                            shmem_broadcastmem
                            shmem_collect
                            shmem_collectmem
                            shmem_fcollect
                            shmem_fcollectmem
                            shmem_{and,or,xor,max,min,sum,prod}_reduce
                            shmem_sum_inscan (USE_SHMEM_VERSION=15 with OpenSHMEM 1.6+)
                            shmem_sum_exscan (same requirements as inscan)
                            shmem_barrier_all

                            shmem_atomic_add
                            shmem_atomic_compare_swap
                            shmem_atomic_fetch
                            shmem_atomic_fetch_nbi
                            shmem_atomic_inc
                            shmem_atomic_set
                            shmem_atomic_swap

  --benchtype <type>     Set the benchmark type (bw, bibw, latency)
                           Pt2pt RMA benchmarks support 'bw' (default) and 'bibw'.
                             - Both 'bw' and 'bibw' report average time per iteration.
                           Collectives benchmarks support 'bw' (default).
                             - The 'bw' benchmark also reports average time per iteration.
                           Atomic benchmarks only support 'latency' (default).
                           shmem_barrier_all only supports 'latency' (default).

Optional Parameters:
  --min <size>           Minimum message size in bytes (default: 8)
                            Note: Not applicable for atomic benchmarks.
                            Note: Not applicable for shmem_barrier_all benchmark.

  --max <size>           Maximum message size in bytes (default: 1024)
                            Note: Not applicable for atomic benchmarks.
                            Note: Not applicable for shmem_barrier_all benchmark.

  --ntimes <count>       Number of repetitions.
                         Average among them is reported (default: 10)

  --warmup <count>       Warmup iterations before timing (default: 20).
                         Zero disables warmup; --warmups is an alias.

  --stride <value>       Stride value for strided operations, only used by
                         the shmem_iput and shmem_iget (default: 10)

  --help                 Display this help message

Example Usage:
   oshrun -np 2 shmembench --bench shmem_put --benchtype bw --min 128 --max 1024 --ntimes 20
   oshrun -np 2 shmembench --bench shmem_iget --benchtype bw --min 128 --max 1024 --ntimes 20 --stride 20
   oshrun -np 64 shmembench --bench shmem_broadcast --benchtype bw --min 128 --max 1024 --ntimes 20
   oshrun -np 64 shmembench --bench shmem_barrier_all --benchtype latency --ntimes 100
   oshrun -np 6 shmembench --bench shmem_atomic_add --benchtype latency --ntimes 100
```

The header reports the effective timed iteration and warmup counts. `--ntimes`
must be positive and `--warmup` nonnegative; malformed or overflowing counts
fail rather than silently selecting defaults.

Bandwidth is payload MiB/s (one MiB is 1,048,576 bytes). The bandwidth table's
average time is the timed loop divided by its iteration count, not ping-pong
latency. Completion boundaries differ: `shmem_putmem` bandwidth includes a
fence after each put and one final quiet, whereas `shmem_putmem_nbi` includes
a quiet after each operation. Do not compare these as equivalent windows.

After building, check the measurement controls using an existing launcher
configured for exactly two PEs and a timeout, for example with Open MPI:

```sh
bash scripts/test_measurement_controls.sh build/bin/shmembench \
    oshrun --timeout 30 -np 2
```

## Sample Output
```text

==============================================
===          Test Information              ===
==============================================
  OpenSHMEM Name:         Sandia OpenSHMEM
  OpenSHMEM Version:      1.5

  Number of PEs:          2
  Benchmark:              shmem_put
  Benchmark Type:         bw
  Min Msg Size (bytes):   1
  Max Msg Size (bytes):   1048576
  Ntimes:                 100
  Warmups:                20

==============================================
===          Benchmark Results             ===
==============================================
Message Size     Avg Time (us)    Avg MiB/s
1                21.18            0.36
2                21.20            0.72
4                18.86            1.62
8                18.99            3.21
16               19.01            6.42
32               19.14            12.76
64               21.63            22.57
128              31.48            31.02
256              27.33            71.46
512              28.12            138.91
1024             29.01            269.30
2048             30.27            516.15
4096             32.28            968.04
8192             38.54            1621.68
16384            49.32            2534.51
32768            69.31            3606.95
65536            122.52           4080.94
131072           276.71           3613.88
262144           558.86           3578.71
524288           1040.42          3844.61
1048576          1847.40          4330.41
```

## Contact
Michael Beebe: michael.beebe@ttu.edu
