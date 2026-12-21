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
echo "Reduction checks passed."
