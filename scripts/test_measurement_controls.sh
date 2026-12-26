#!/bin/bash

set -eu

one_pe=0
if [ "${1:-}" = --one-pe ]; then
  shift
  one_pe=1
fi

if [ "$#" -lt 2 ]; then
  echo "Usage: $0 [--one-pe] BENCHMARK LAUNCHER [LAUNCHER_ARGS...]" >&2
  echo "Use a bounded launcher with two PEs, or one PE with --one-pe." >&2
  exit 1
fi

benchmark=$1
shift
output=$(mktemp)
trap 'rm -f "$output"' EXIT

run() {
  if ! "$@" > "$output" 2>&1; then
    cat "$output" >&2
    exit 1
  fi
}

run "$@" "$benchmark" --bench shmem_barrier_all --ntimes 7 --warmups 2
grep -Eq 'Warmups: +2$' "$output"
awk '/^Avg Time per Barrier \(us\): / { avg = $NF }
     /^Total Time for 7 Barriers \(us\): / { total = $NF }
     END { exit !(avg ~ /^[0-9]+\.[0-9]+$/ && avg+0 > 0 &&
                  total ~ /^[0-9]+\.[0-9]+$/ && total+0 > 0) }' "$output"
if [ "$one_pe" = 1 ]; then
  grep -Eq 'Number of PEs: +1$' "$output"
  for bench in shmem_iput shmem_atomic_add; do
    status=0
    "$@" "$benchmark" --bench "$bench" > "$output" 2>&1 || status=$?
    if [ "$status" != 1 ] || ! grep -q 'at least 2 PEs' "$output" ||
       grep -Eq '^(RESULT|NOTIFY_RESULT|Avg Time per |Message Size)' "$output"; then
      cat "$output" >&2
      exit 1
    fi
  done
  exit 0
fi

for warmup in default 0 3; do
  args=()
  expected=20
  if [ "$warmup" != default ]; then
    args=(--warmup "$warmup")
    expected=$warmup
  fi
  run "$@" "$benchmark" --bench shmem_getmem --min 8 --max 8 \
    --ntimes 7 "${args[@]}"
  grep -Eq "Warmups: +$expected$" "$output"
  grep -Eq 'Ntimes: +7$' "$output"
  grep -Eq 'Avg Time \(us\) +Avg MiB/s' "$output"
  grep -Eq '^8 +[0-9]+\.[0-9]+ +[0-9]+\.[0-9]+ *$' "$output"
done

for option in warmup warmups ntimes; do
  values=(-1 invalid 1x 2147483648 999999999999999999999999999 '')
  if [ "$option" = ntimes ]; then
    values+=(0)
  fi
  for value in "${values[@]}"; do
    status=0
    "$@" "$benchmark" --bench shmem_barrier_all \
      "--$option" "$value" > "$output" 2>&1 || status=$?
    if [ "$status" -ne 1 ]; then
      echo "Expected exit 1 for --$option '$value', got $status" >&2
      cat "$output" >&2
      exit 1
    fi
    if ! grep -q "Invalid --$option count:" "$output"; then
      cat "$output" >&2
      exit 1
    fi
    if grep -q 'Avg Time per Barrier' "$output"; then
      echo "Invalid count produced a benchmark result" >&2
      exit 1
    fi
  done
done

echo "Measurement controls passed."
