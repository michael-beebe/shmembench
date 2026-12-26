#!/bin/bash
set -eu

if [ "$#" -lt 2 ]; then
  echo "Usage: $0 OSHCC LAUNCHER [LAUNCHER_ARGS...]" >&2
  exit 1
fi
cc=$1
shift
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -f "$tmp"/{timing.c,timing}; rmdir "$tmp"' EXIT

# Charge real OpenSHMEM calls deterministic costs, not wall time.
cat > "$tmp/timing.c" <<'EOF'
#include "shmembench.h"

static unsigned ticks, issued, drains, pending;
static shmem_ctx_t issuer;

double __wrap_mysecond(void) { return ticks * 1e-6; }

int __real_shmem_ctx_create(long, shmem_ctx_t *);
int __wrap_shmem_ctx_create(long flags, shmem_ctx_t *ctx) {
  ticks += 100;
  return __real_shmem_ctx_create(flags, ctx);
}

void __real_shmem_ctx_putmem_nbi(shmem_ctx_t, void *, const void *, size_t, int);
void __wrap_shmem_ctx_putmem_nbi(shmem_ctx_t ctx, void *d, const void *s,
                                size_t bytes, int pe) {
  if (pending && issuer != ctx) shmem_global_exit(2);
  issuer = ctx;
  ++issued;
  ++pending;
  ticks += 2;
  __real_shmem_ctx_putmem_nbi(ctx, d, s, bytes, pe);
}

void __real_shmem_ctx_quiet(shmem_ctx_t);
void __wrap_shmem_ctx_quiet(shmem_ctx_t ctx) {
  if (!pending || issuer != ctx) shmem_global_exit(3);
  pending = 0;
  ++drains;
  ticks += 9;
  __real_shmem_ctx_quiet(ctx);
}

void __real_shmem_barrier_all(void);
void __wrap_shmem_barrier_all(void) {
  if (pending) shmem_global_exit(4);
  ticks += 1000;
  __real_shmem_barrier_all();
}

int main(int argc, char **argv) {
  shmem_init();
  options opts = {.bench = "shmem_putmem_nbi", .benchtype = argv[1],
                  .target = "peer", .min_msg_size = 32, .max_msg_size = 32,
                  .stride = 1, .block_size = 1, .ready = true, .contexts = 2,
                  .window = 3, .warmups = 2, .ntimes = 2};
  if (!run_workload(&opts) || issued != 12 || pending ||
      drains != (!strcmp(argv[1], "quiet") ? 12 : 4))
    shmem_global_exit(5);
  shmem_finalize();
  return 0;
}
EOF

"$cc" -std=gnu11 -DUSE_15 -Isrc/include -ffunction-sections -fdata-sections \
  "$tmp/timing.c" src/workloads.c src/shmembench.c -Wl,--gc-sections \
  -Wl,--wrap=mysecond,--wrap=shmem_ctx_create,--wrap=shmem_ctx_putmem_nbi \
  -Wl,--wrap=shmem_ctx_quiet,--wrap=shmem_barrier_all -o "$tmp/timing"

for mode in issue window quiet; do
  case $mode in
    issue) expected=2 ;;
    window) expected=5 ;;
    quiet) expected=11 ;;
  esac
  output=$("$@" "$tmp/timing" "$mode")
  awk -v expected="$expected" '/^RESULT / {
    for (i=1; i<=NF; i++) if ($i == "us=" expected) rows++
  } END { exit rows != 2 }' <<<"$output"
done
