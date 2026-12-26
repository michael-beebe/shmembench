#!/bin/bash
set -eu

cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -f "$tmp"/{shmem.h,timing.c,timing}; rmdir "$tmp"' EXIT

cat > "$tmp/shmem.h" <<'EOF'
#pragma once
#include <stdlib.h>
#define shmem_my_pe() 0
void shmem_barrier_all(void);
void shmem_quiet(void);
#define shmem_global_exit exit
EOF

cat > "$tmp/timing.c" <<'EOF'
#include "timing.h"
#include <assert.h>

static int ticks, calls, barriers, fail_at;
double mysecond(void) {
  return (fail_at == -1 ? ticks / 1000 * 1000 : ticks) * 1e-6;
}
void shmem_barrier_all(void) {
  ++barriers;
  ticks += 1000;
}
void shmem_quiet(void) {
  assert(calls == 12);
  ticks += 9;
}
static int collective(void) {
  ++calls;
#ifdef USE_14
  assert(barriers == calls);
#else
  assert(barriers == (calls <= 3 ? 1 : 2));
#endif
  ticks += calls <= 3 ? 100 : 2;
  return calls == fail_at;
}
int main(int argc, char **argv) {
  options opts = {.warmups = 3, .ntimes = 9};
  if (argc > 1) fail_at = atoi(argv[1]);
  double average;
  MEASURE_COLLECTIVE(&opts, average, collective());
  // Nine 2 us operations and one 9 us quiet, without barriers or warmups.
  assert(calls == 12 && average > 2.999 && average < 3.001);
}
EOF

for mode in 14 15; do
  cc -std=gnu11 -DUSE_"$mode" -I"$tmp" -Isrc/include -Isrc/benchmarks/collectives \
    "$tmp/timing.c" -o "$tmp/timing"
  "$tmp/timing"
  status=0
  output=$("$tmp/timing" -1 2>&1) || status=$?
  test "$status" = 1
  grep -q 'invalid collective timing' <<<"$output"
done

# A team collective can fail during warmup or measurement.
for call in 2 5; do
  status=0
  "$tmp/timing" "$call" || status=$?
  test "$status" = 1
done
