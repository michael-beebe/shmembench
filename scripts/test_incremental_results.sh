#!/bin/bash
set -eu

cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -f "$tmp"/{shmem.h,driver.c,driver,output,error}; rmdir "$tmp"' EXIT

# Exercise the host loop without a launcher buffering its stdout.
cat > "$tmp/shmem.h" <<'EOF'
#pragma once
#include <stdlib.h>
extern int pe;
#define shmem_my_pe() pe
#define shmem_n_pes() 2
_Noreturn void shmem_global_exit(int status);
#define shmem_finalize() ((void)0)
#define shmem_malloc malloc
#define shmem_free free
#define shmem_barrier_all() ((void)0)
void shmem_getmem(void *, const void *, size_t, int);
EOF

cat > "$tmp/driver.c" <<'EOF'
#include "shmembench.h"
#include <unistd.h>

int pe;

double __wrap_mysecond(void) {
  static double now;
  return ++now;
}

_Noreturn void shmem_global_exit(int status) {
  fprintf(stderr, "shmem_global_exit(%d)\n", status);
  _exit(status);
}

void shmem_getmem(void *dest, const void *source, size_t size, int peer) {
  if (size == 8)
    return;
  // Read the redirected file independently of stdout's stdio buffer.
  char output[1024], row[32];
  ssize_t n = pread(STDIN_FILENO, output, sizeof(output) - 1, 0);
  if (n < 0)
    exit(1);
  output[n] = '\0';
  snprintf(row, sizeof(row), "\n%zu ", size / 2);
  if (!strstr(output, row)) {
    fprintf(stderr, "Previous result not visible before size %zu\n", size);
    exit(1);
  }
}

int main(int argc, char **argv) {
  options opts = {.min_msg_size = 8, .max_msg_size = 32, .ntimes = 1};
  if (argc > 1 && !strcmp(argv[1], "barrier")) {
    bench_shmem_barrier_all_latency(&opts);
    return 0;
  }
  if (argc > 1) {
    // A single size never runs the previous-row visibility check.
    opts.max_msg_size = 8;
    if (!strcmp(argv[1], "unbuffered"))
      setbuf(stdout, NULL);
  }
  for (pe = 0; pe < 2; ++pe)
    bench_shmem_getmem_bw(&opts);
  _exit(0); // Normal exit would flush a missing final row.
}
EOF

# Requires a linker supporting --gc-sections to discard unused benchmark references.
cc -std=gnu11 -DUSE_15 -I"$tmp" -Isrc/include -ffunction-sections -fdata-sections \
  "$tmp/driver.c" src/shmembench.c src/benchmarks/rma/shmem_getmem.c \
  src/benchmarks/collectives/shmem_barrier_all.c \
  -Wl,--gc-sections,--wrap=mysecond -o "$tmp/driver"
"$tmp/driver" > "$tmp/output" < "$tmp/output"
test "$(grep -c 'Benchmark Results' "$tmp/output")" = 1
grep -Eq '^Message Size +Avg Time \(us\) +Avg MiB/s' "$tmp/output"
test "$(awk '/^[0-9]/ {print $1}' "$tmp/output")" = $'8\n16\n32'

if [ -c /dev/full ] && [ -w /dev/full ]; then
  for mode in buffered unbuffered barrier; do
    status=0
    "$tmp/driver" "$mode" > /dev/full 2> "$tmp/error" || status=$?
    test "$status" = 1
    bytes=8
    if [ "$mode" = barrier ]; then bytes=0; fi
    grep -q "stdout.*$bytes bytes" "$tmp/error"
    grep -qx 'shmem_global_exit(1)' "$tmp/error"
  done
fi
