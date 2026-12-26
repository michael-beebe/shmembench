![Logo](extra/logo.png)

Benchmarking suite for OpenSHMEM 1.4, 1.5 and selected 1.6 APIs.

## Building
By default, the Makefile calls `oshcc`. This assumes you have `oshcc` in your PATH, shmem.h in your CPATH/C_INCLUDE_PATH, and OpenSHMEM libraries in your LD_LIBRARY_PATH:
```bash
$ make all USE_SHMEM_VERSION=15
```

Use `14` for OpenSHMEM 1.4, `15` (default) for 1.5, or `16` to enable
block-strided RMA. In 1.5 and 1.6 modes, scans require headers advertising
1.6 or later. If the library lacks `shmem_signal_wait_until`, build with
`DISABLE_SIGNAL_WAIT_UNTIL=1`; selecting it then fails rather than substituting
another operation. Use a fresh `BUILD_DIR` when changing build options.

In 1.4 mode, broadcast, collect, fcollect, all-to-all and strided all-to-all
use a barrier before each call to prevent premature reuse of `pSync`.
The reported time excludes those barriers and includes the final quiet.
Team-based versions time the batch without inter-call barriers.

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

## Optional GPU workloads

`make cuda` and `make hip` build separate C++17 drivers for the OpenSHMEM GPU
auxiliary draft (v0.2 release, September 13, 2026, sections 16.3.1–5). Neither
is part of `make all`. Supply the implementation's `shmem.h`, `shmemg.h`,
device archive, host library and any required registration/link flags.

For **RaiderSHMEM** with a shared host library and device support, retain the
kernel registration symbol and use shared CUDART on CUDA. Replace `/prefix`
with the RaiderSHMEM install prefix for each backend and match its GPU architecture:

```sh
make cuda GPUFLAGS='-arch=sm_90 -I/prefix/include --cudart=shared' \
  LDFLAGS="-Xlinker --undefined=raidershmem_kernel_state \
    -Xlinker -rpath -Xlinker /prefix/lib \
    /prefix/lib/libraidershmem_device.a /prefix/lib/libraidershmem.so"
make hip GPUFLAGS='--offload-arch=gfx942 -I/prefix/include' \
  LDFLAGS="-Wl,--undefined=raidershmem_kernel_state -Wl,-rpath,/prefix/lib \
    /prefix/lib/libraidershmem_device.a /prefix/lib/libraidershmem.so"
```

The runtime search path points to RaiderSHMEM's library directory. If the
GPU runtime is also outside the system search path, repeat the `-rpath`
option with its library directory.

Use exactly two PEs, one distinct GPU per PE. Select the local ordinal with
`--device` before initialization (default 0; the examples assume one visible
GPU per PE). Use a launcher timeout that terminates both PEs on a stalled wait
or quiet. For example, with an Open MPI launcher:

```sh
oshrun --timeout 60 -np 2 build/bin/shmembench-cuda \
  --bench shmemg_putmem_nbi --bytes 4096 --window 16 --warmup 20 --ntimes 100
oshrun --timeout 60 -np 2 build/bin/shmembench-hip \
  --bench shmemg_putmem_signal --bytes 63 --warmup 20 --ntimes 100
```

| `--bench` | Work per sample (one GPU thread per PE) |
| --- | --- |
| `shmemg_uint64_p`, `shmemg_uint64_g` | Both PEs transfer 8-byte scalars to or from the peer |
| `shmemg_putmem_nbi`, `shmemg_getmem_nbi` | Both PEs issue byte transfers on distinct window slots |
| `shmemg_uint64_atomic_add`, `shmemg_uint64_atomic_fetch_add`, `shmemg_uint64_atomic_fetch_add_nbi` | Nonfetching ADD adds the origin PE number plus one to distinct peer operands. Fetching variants add one and check each prior value |
| `shmemg_putmem_signal` | PE 0 sends a payload and signal, calls quiet and waits for PE 1 to signal back the received bytes; window must be 1 |

Defaults: `--bytes 8 --window 1 --warmup 20 --ntimes 10`. Each warmup and
timed sample checks both endpoints, guards, returns and participation before
reuse. For a fixed source PE and slot, payloads of 1 to 3 bytes cycle through
all possible values before repeating. On the same source PE, a one-byte
payload repeats every 256 samples at a fixed slot and every 128 slots
within a window. Payload checks cannot detect a swap of slots 0 and 128
or a replay with identical bytes and a current signal.

Initialization, allocation, kernel launch, host barriers, validation and
reporting are outside device timing. The clock is CUDA `%globaltimer` (ns)
or HIP `wall_clock64` at the reported kHz.

For ordinary windows `GPU_SAMPLE` records ticks from the same start to the
last call's return and through one `shmemg_quiet` on the issuing thread.
Loop, dispatch, returned-value stores and intermediate timer overhead are not
subtracted. Blocking fetch-add includes the reply in issue time. For nonblocking
fetch-add, the through-quiet time includes completion of the fetch.
`GPU_RESULT` reports means per window and amortized per operation,
not individual latencies. Per-PE rates use through-quiet time and RMA payload
bytes only (1 MiB = 1,048,576 bytes). Signal timing starts when PE 0 has
observed PE 1's ready flag and ends on the reply wait's return. PE 1's quiet
after setting the flag may overlap this interval. Report the full round trip,
not half that time or a window rate.

Require successful launcher and PE exits, `ntimes` samples and one checked
result per initiating PE (only PE 0 for signal). Discard incomplete runs.
Record placement, build flags and raw samples across independent launches;
confirm the physical route separately. These results do not identify it.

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
                         or use issue, quiet, window for checked workloads below.
                           Pt2pt RMA benchmarks support 'bw' (default) and 'bibw'.
                             - Both 'bw' and 'bibw' report average time per iteration.
                           Collectives benchmarks support 'bw' (default).
                             - The 'bw' benchmark also reports average time per iteration.
                           Atomic benchmarks default to 'latency'.
                           shmem_barrier_all supports 'latency' with one or more PEs.

Optional Parameters:
  --min <size>           Minimum message size in bytes (default: 8)
                            Note: Ignored by legacy atomic latency benchmarks.
                            Note: Not applicable for shmem_barrier_all benchmark.

  --max <size>           Maximum message size in bytes (default: 1024)
                            Note: Ignored by legacy atomic latency benchmarks.
                            Note: Not applicable for shmem_barrier_all benchmark.

  --ntimes <count>       Number of repetitions.
                         Average among them is reported (default: 10)

  --warmup <count>       Warmup iterations before timing (default: 20).
                         Zero disables warmup; --warmups is an alias.

  --stride <value>       RMA stride in elements (default: 10)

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
bash scripts/test_measurement_controls.sh --one-pe build/bin/shmembench \
    oshrun --timeout 30 -np 1
bash scripts/test_measurement_controls.sh --three-pe build/bin/shmembench \
    oshrun --timeout 30 -np 3
```

## Checked host workloads

```sh
oshrun -np 2 build/bin/shmembench --bench shmem_atomic_add \
    --benchtype window --window 32 --target peer --ntimes 1000 --warmup 100
```

Each sample issues `--window N` operations (default 1). `issue` stops timing
before the final quiet, `quiet` includes a quiet per operation, and `window`
includes one quiet per sample. Each quiet completes the selected context.
Reported rates exclude operand initialization, validation and barriers.
Ordinary atomic latency runs keep their aggregate output. Adding a workload
control such as `--window 1` selects checked per-operation quiet for atomic
latency. Checked atomics validate `1 <= --min <= --max <= INT_MAX / 2` but
always operate on one `unsigned long`. For RMA with a bandwidth default,
explicitly select a checked mode.

| Operations (omit `shmem_` prefix below) | Controls |
| --- | --- |
| `atomic_{add,inc,set,fetch,fetch_add,swap,compare_swap,and,or,xor}`, `atomic_fetch_nbi` (1.5+) | `--target peer` (next PE), `self`, or deterministic `random` uses distinct origin slots. Checked compare-and-swap measures successful comparisons, including after warmup. `contended` is ADD only: all PEs update one counter on PE 0. |
| `p`, `g`, `putmem[_nbi]`, `getmem[_nbi]`, `iput`, `iget`, `ibput` and `ibget` (last two 1.6) | Same uncontended targets. Strided sizes must contain whole `unsigned long` blocks. `--block-size` is 1 for `iput` and `iget`, and 1 through `--stride` elements for `ibput` and `ibget` (default 1). |
| `test`, `wait_until`, and 1.5+ `_{all,any,some}[_vector]` variants | `--ready 0` selects not-ready tests; waits require ready inputs. Array sizes must contain whole `unsigned long` elements. `--mask 0..100` excludes a percentage of the array prefix; `any` and `some` waits require an unmasked element. |
| 1.5+ `putmem_signal[_nbi]`, `signal_fetch`, `signal_wait_until`, `putmem_signal_nbi_overlap` | Overlap requires two PEs and `--target peer`. PE 1 computes for `--compute-us N`, polls all slots with one 5-second timeout per window after computation, then checks the payloads before a barrier. |

`--contexts N` rotates explicit contexts between samples for remote operations;
zero uses default calls. Use at least N warmups to exercise every context.
Creation time is reported separately. Expect a checked `RESULT` per PE and
size with microseconds per operation, operations/s and payload MiB/s. Local
tests, waits and signal fetches report `MiB_per_s=0` and require `--contexts 0`.
For overlap, PE 1 reports `NOTIFY_RESULT` with mean compute, polling and total
times in microseconds per window. `first_poll_ready_windows` counts timed windows
where every slot was ready on its first poll.

Run `bash scripts/test_workloads.sh 15 build/bin/shmembench oshrun --timeout 30 -np 2`
with the matching build version. Prefix the version with `--no-signal-wait`
for the disabled build.

With a 1.5 compiler wrapper and a linker supporting `--wrap` and `--gc-sections`,
run `bash scripts/test_completion_timing.sh oshcc oshrun --timeout 30 -np 2`
to check explicit-context completion and timing with a controlled clock.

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
