#!/bin/bash
set -eu

# Pass an executable and a bounded launcher configured for at least two PEs.
bench=$1
shift
for op in and or xor max min sum prod; do
  output=$("$@" "$bench" --bench "shmem_${op}_reduce" \
    --min 8 --max 2048 --warmup 1 --ntimes 3)
  grep -Eq '^2048 +[0-9]+\.[0-9]+ +[0-9]+\.[0-9]+' <<<"$output"
done
for max in 8 16x 4294967312; do
  if output=$("$@" "$bench" --min 16 --max "$max" --bench shmem_sum_reduce 2>&1); then
    echo "Unexpected success for --min 16 --max $max" >&2
    exit 1
  fi
  grep -q 'Invalid message size range' <<<"$output"
done
echo "Reduction checks passed."
help=$("$@" "$bench" --help)
if grep -q 'shmem_sum_inscan' <<<"$help"; then
  for op in inscan exscan; do
    output=$("$@" "$bench" --bench "shmem_sum_$op" \
      --min 8 --max 4096 --warmup 1 --ntimes 3)
    grep -Eq '^4096 +[0-9]+\.[0-9]+ +[0-9]+\.[0-9]+' <<<"$output"
  done
  echo "Scan checks passed."
fi
