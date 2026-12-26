#!/bin/bash
set -eu

# Pass an executable and a bounded launcher configured for at least two PEs.
bench=$1
shift
# Exercise pSync reuse within warmups, measured iterations and across sizes.
for op in alltoall alltoalls broadcast collect fcollect; do
  output=$("$@" "$bench" --bench "shmem_$op" \
    --min 32 --max 64 --warmup 3 --ntimes 9)
  for bytes in 32 64; do
    awk -v bytes="$bytes" '$1 == bytes && $2 ~ /^[0-9]+\.[0-9]+$/ &&
      $3 ~ /^[0-9]+\.[0-9]+$/ && $2 > 0 && $3 > 0 { rows++ }
      END { exit rows != 1 }' <<<"$output"
  done
done
echo "Repeated collective checks passed."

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
