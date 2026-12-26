#!/usr/bin/env python3
import math
import subprocess
import sys


def check(output, bench, size, window):
    signal = bench == "shmemg_putmem_signal"
    origins = range(1 if signal else 2)
    samples = {pe: {} for pe in origins}
    clocks = {}
    results = {}
    for line in output.splitlines():
        if "GPU_SAMPLE" not in line and "GPU_RESULT" not in line:
            continue
        kind, *fields = line.split()
        row = dict(field.split("=", 1) for field in fields)
        if len(row) != len(fields):
            raise ValueError("duplicate field")
        pe = int(row.pop("pe"))
        if pe not in origins:
            raise ValueError("unexpected initiator")
        if kind == "GPU_RESULT" and pe not in results:
            results[pe] = row
            continue
        if kind != "GPU_SAMPLE":
            raise ValueError("unexpected record or duplicate result")
        index = int(row.pop("sample"))
        khz = int(row.pop("timer_khz"))
        elapsed = int(row.pop("round_trip_ticks" if signal else "through_quiet_ticks"))
        issue = 0 if signal else int(row.pop("issue_ticks"))
        if row or index in samples[pe] or khz <= 0 or elapsed <= 0:
            raise ValueError("invalid or duplicate sample")
        if clocks.setdefault(pe, khz) != khz:
            raise ValueError(f"timer_khz changed for PE {pe}")
        if not signal and not 0 < issue <= elapsed:
            raise ValueError("invalid issue or through-quiet timing")
        samples[pe][index] = (issue * 1000 / khz, elapsed * 1000 / khz)

    backend = results[0]["backend"]
    for pe, records in samples.items():
        if records.keys() != {1, 2, 3} or pe not in results:
            raise ValueError(f"incomplete PE {pe}")
        if backend == "cuda" and clocks[pe] != 1000000:
            raise ValueError(f"invalid CUDA timer_khz for PE {pe}")
        issue, elapsed = (sum(times) / len(records) for times in zip(*records.values()))
        row = results[pe]
        if signal:
            metrics = {"round_trip_us": elapsed}
        else:
            rate = window * 1e6 / elapsed
            metrics = dict(issue_window_us=issue, through_quiet_window_us=elapsed,
                           issue_op_us=issue / window, through_quiet_op_us=elapsed / window,
                           ops_per_s=rate)
            if "atomic" not in bench:
                metrics["MiB_per_s"] = rate * size / 1048576
        for name, expected in metrics.items():
            # The driver prints nine significant digits.
            if not math.isclose(float(row.pop(name)), expected, rel_tol=5e-9):
                raise ValueError(f"inconsistent {name} for PE {pe}")
        metadata = dict(backend=backend, bench=bench, npes="2", target="peer", bytes=str(size),
                        window=str(window), warmup="1", ntimes="3", check="pass")
        if signal:
            metadata["responder"] = "1"
        if backend not in ("cuda", "hip") or row != metadata:
            raise ValueError(f"invalid result for PE {pe}")


def run(op, size, window, reject=False):
    bench = "shmemg_" + op
    args = [sys.argv[1], "--bench", bench, "--bytes", str(size), "--window", str(window),
            "--warmup", "1", "--ntimes", "3"]
    # Invalid options must fail before device selection or SHMEM initialization.
    command = args if reject else sys.argv[2:] + args
    try:
        job = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                             text=True, timeout=5 if reject else None)
        if reject:
            usage = f"Usage: {args[0]} --bench NAME [--bytes N] [--window N]"
            if (job.returncode != 1 or not job.stdout.startswith(usage)
                    or "GPU_SAMPLE" in job.stdout or "GPU_RESULT" in job.stdout):
                raise ValueError("expected argument rejection without records")
        else:
            job.check_returncode()
            check(job.stdout, bench, size, window)
    except subprocess.TimeoutExpired as error:
        sys.exit(str(error))
    except (KeyError, ValueError, subprocess.CalledProcessError) as error:
        sys.exit(f"{' '.join(args)} (exit {job.returncode}): {error}\n{job.stdout}")


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(f"Usage: {sys.argv[0]} BENCHMARK LAUNCHER [LAUNCHER_ARGS...]\n"
                 "The launcher must start exactly two PEs and bound execution time.")
    for op in ("uint64_p", "uint64_g", "uint64_atomic_add", "uint64_atomic_fetch_add",
               "uint64_atomic_fetch_add_nbi"):
        run(op, 8, 3)
        run(op, 7, 1, reject=True)
        run(op, 9, 1, reject=True)
    for op in ("putmem_nbi", "getmem_nbi"):
        run(op, 1, 1)
        run(op, 63, 3)
    run("putmem_signal", 63, 1)
    run("putmem_signal", 63, 2, reject=True)
    run("putmem_nbi", 0, 1, reject=True)
    run("getmem_nbi", 1, 0, reject=True)
    print("GPU workload checks passed.")
