#if defined(__HIPCC__)
#include <hip/hip_runtime.h>
constexpr auto set_device = hipSetDevice;
constexpr auto copy_bytes = hipMemcpy;
constexpr auto to_host = hipMemcpyDeviceToHost;
constexpr auto to_device = hipMemcpyHostToDevice;
constexpr auto launch_error = hipGetLastError;
constexpr auto synchronize = hipDeviceSynchronize;
constexpr auto error_string = hipGetErrorString;
constexpr auto backend = "hip";
#else
#include <cuda_runtime.h>
constexpr auto set_device = cudaSetDevice;
constexpr auto copy_bytes = cudaMemcpy;
constexpr auto to_host = cudaMemcpyDeviceToHost;
constexpr auto to_device = cudaMemcpyHostToDevice;
constexpr auto launch_error = cudaGetLastError;
constexpr auto synchronize = cudaDeviceSynchronize;
constexpr auto error_string = cudaGetErrorString;
constexpr auto backend = "cuda";
#endif

#include <shmem.h>
#include <shmemg.h>
#include <cerrno>
#include <climits>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

enum Operation { P, G, Put, Get, Add, FetchAdd, FetchAddNbi, Signal };
static const char *names[] = {
    "shmemg_uint64_p", "shmemg_uint64_g", "shmemg_putmem_nbi",
    "shmemg_getmem_nbi", "shmemg_uint64_atomic_add",
    "shmemg_uint64_atomic_fetch_add", "shmemg_uint64_atomic_fetch_add_nbi",
    "shmemg_putmem_signal"};

struct Options {
  int op = -1, bytes = 8, window = 1, warmup = 20, ntimes = 10;

  bool atomic() const { return op == Add || op == FetchAdd || op == FetchAddNbi; }
};

struct Sample {
  uint64_t issue, elapsed, epoch;
  int pe;
  int khz;
};

struct Control {
  uint64_t left, ready, middle, signal, right;
  uint64_t observed, mismatch;
  Sample sample;
};

__device__ static uint64_t ticks() {
#if defined(__HIPCC__)
  return wall_clock64();
#else
  uint64_t ns;
  asm volatile("mov.u64 %0, %%globaltimer;" : "=l"(ns) : : "memory");
  return ns;
#endif
}

__global__ void measure(Options o, unsigned char *src, unsigned char *dest,
                        size_t stride, Control *c, uint64_t epoch) {
  int me = shmemg_my_pe(), peer = 1 - me;
  if (shmemg_n_pes() != 2 || (me != 0 && me != 1)) return;
  uint64_t start, issued = 0, end;
  if (o.op == Signal) {
    if (me == 1) {
      shmemg_uint64_atomic_set(&c->ready, epoch, peer);
      shmemg_quiet();
      c->observed = shmemg_signal_wait_until(&c->signal, SHMEM_CMP_EQ, epoch);
      // Echo the received bytes, not a separately prepared reply.
      shmemg_putmem_signal(dest + stride, dest, o.bytes, &c->signal, epoch,
                           SHMEM_SIGNAL_SET, peer);
      shmemg_quiet();
      c->sample = {0, 0, epoch, me, 0};
      return;
    }
    shmemg_uint64_wait_until(&c->ready, SHMEM_CMP_EQ, epoch);
    start = ticks();
    shmemg_putmem_signal(dest, src, o.bytes, &c->signal, epoch,
                         SHMEM_SIGNAL_SET, peer);
    shmemg_quiet();
    uint64_t reply = shmemg_signal_wait_until(&c->signal, SHMEM_CMP_EQ, epoch);
    end = ticks();
    c->observed = reply;
    // Check delivery at wait return, before host synchronization.
    const volatile unsigned char *echo = dest + stride;
    for (int i = 0; i < o.bytes; ++i)
      if (src[i] != echo[i]) {
        c->mismatch = i + 1;
        break;
      }
  } else {
    start = ticks();
    for (int i = 0; i < o.window; ++i) {
      auto *s = reinterpret_cast<uint64_t *>(src + i * stride);
      auto *d = reinterpret_cast<uint64_t *>(dest + i * stride);
      switch (o.op) {
      case P: shmemg_uint64_p(d, *s, peer); break;
      case G: *d = shmemg_uint64_g(s, peer); break;
      case Put: shmemg_putmem_nbi(d, s, o.bytes, peer); break;
      case Get: shmemg_getmem_nbi(d, s, o.bytes, peer); break;
      case Add: shmemg_uint64_atomic_add(s, me + 1, peer); break;
      case FetchAdd: *d = shmemg_uint64_atomic_fetch_add(s, 1, peer); break;
      case FetchAddNbi: shmemg_uint64_atomic_fetch_add_nbi(d, s, 1, peer); break;
      }
    }
    issued = ticks() - start;
    shmemg_quiet();
    end = ticks();
  }
  c->sample = {issued, end - start, epoch, me, 0};
}

[[noreturn]] static void fail(const char *reason, uint64_t epoch = 0) {
  if (epoch)
    fprintf(stderr, "PE %d sample %llu: %s\n", shmem_my_pe(),
            (unsigned long long)epoch, reason);
  else
    fprintf(stderr, "PE %d setup: %s\n", shmem_my_pe(), reason);
  shmem_global_exit(EXIT_FAILURE);
  abort();
}

static void check(decltype(launch_error()) status, const char *action, int op,
                  uint64_t epoch = 0) {
  if (!status) return;
  char reason[512];
  snprintf(reason, sizeof(reason), "%s: %s: %s", names[op], action,
           error_string(status));
  fail(reason, epoch);
}

static bool parse(int argc, char **argv, Options &o, int &device) {
  for (int i = 1; i < argc; i += 2) {
    if (i + 1 == argc) return false;
    const char *key = argv[i], *value = argv[i + 1];
    if (!strcmp(key, "--bench")) {
      o.op = -1;
      for (int j = P; j <= Signal; ++j)
        if (!strcmp(value, names[j])) o.op = j;
      if (o.op < 0) return false;
      continue;
    }
    char *end;
    errno = 0;
    long n = strtol(value, &end, 10);
    if (errno || end == value || *end || n < 0 || n > INT_MAX) return false;
    if (!strcmp(key, "--device")) device = n;
    else if (!strcmp(key, "--warmup") || !strcmp(key, "--warmups")) o.warmup = n;
    else if (!strcmp(key, "--ntimes")) o.ntimes = n;
    else if (!strcmp(key, "--bytes")) o.bytes = n;
    else if (!strcmp(key, "--window")) o.window = n;
    else return false;
  }
  return o.op >= 0 && o.ntimes && o.window && o.bytes &&
         (o.op != Signal || o.window == 1) &&
         (o.op == Put || o.op == Get || o.op == Signal || o.bytes == 8);
}

static void agree(const Options &o, int me) {
  auto *local = static_cast<Options *>(shmem_malloc(sizeof(Options)));
  if (!local) fail("cannot allocate options");
  *local = o;
  shmem_barrier_all();
  Options peer;
  shmem_getmem(&peer, local, sizeof(peer), 1 - me);
  if (peer.op != o.op || peer.bytes != o.bytes || peer.window != o.window ||
      peer.warmup != o.warmup || peer.ntimes != o.ntimes)
    fail("workload differs between PEs");
  shmem_free(local);
}

constexpr size_t guard = sizeof(uint64_t);
constexpr uint64_t canary = UINT64_C(0xadc0ffee12345678);

static void payload(unsigned char *p, const Options &o, int pe, uint64_t epoch,
                    int slot, uint64_t increment = 0) {
  // Odd multipliers permute every low-byte prefix. Different offsets let
  // the two words distinguish both the epoch and the PE/slot pair.
  uint32_t tag = (uint32_t(slot) << 1) | pe;
  uint32_t low = (uint32_t(epoch) + tag) * UINT32_C(0x9e3779b9);
  uint32_t high = (uint32_t(epoch) + 2u * tag) * UINT32_C(0x85ebca6b);
  if (o.atomic() && slot == 0) {
    // Force a carry even for window 1, leaving room in the high word.
    low = UINT32_MAX;
    high = 1 + (epoch - 1 + pe) % (UINT32_MAX - 1);
  }
  uint64_t seed = (uint64_t(high) << 32) | low;
  if (o.bytes == 8) {
    uint64_t value = seed + increment;
    memcpy(p, &value, sizeof(value));
    return;
  }
  int i = 0;
  for (; i < o.bytes && i < 8; ++i)
    p[i] = static_cast<unsigned char>(seed >> (8 * i));
  for (; i < o.bytes; ++i) {
    seed = seed * UINT64_C(6364136223846793005) + 1;
    p[i] = 1 + (seed >> 32) % 255;
  }
}

static void destination(unsigned char *p, size_t size, size_t stride, Options o,
                        int me, uint64_t epoch, bool poison) {
  memset(p, 0, size);
  if (o.op == Add) return;
  // A reply overrun must not copy a request guard onto an identical guard.
  if (o.op == Signal) {
    memset(p + stride, 0x5a, guard);
    memset(p + stride + guard + o.bytes, 0x5a, guard);
  }
  int origin = o.op == Signal ? 0 : 1 - me;
  if (o.op == Signal && !me) p += stride;
  for (int i = 0; i < o.window; ++i) {
    auto *slot = p + i * stride + guard;
    payload(slot, o, origin, epoch, i);
    // Even an omitted zero byte must differ from the expected payload.
    if (poison)
      for (int j = 0; j < o.bytes; ++j) slot[j] ^= 0xff;
  }
}

static void verify(unsigned char *device, unsigned char *expected,
                   unsigned char *actual, size_t size, int op, uint64_t epoch,
                   const char *what) {
  check(copy_bytes(actual, device, size, to_host), what, op, epoch);
  if (memcmp(actual, expected, size)) {
    size_t i = 0;
    while (actual[i] == expected[i]) ++i;
    fprintf(stderr, "%s byte %zu: expected %u, got %u\n", what, i,
            expected[i], actual[i]);
    fail("payload, return value or guard mismatch", epoch);
  }
}

static void run(Options o, int me, Sample *samples) {
  int khz = 1000000; // CUDA globaltimer counts nanoseconds.
#if defined(__HIPCC__)
  int ordinal;
  check(hipGetDevice(&ordinal), "hipGetDevice", o.op);
  check(hipDeviceGetAttribute(&khz, hipDeviceAttributeWallClockRate, ordinal),
        "hipDeviceGetAttribute", o.op);
  if (khz <= 0) fail("invalid GPU wall clock rate");
#endif
  size_t stride = ((size_t(o.bytes) + guard - 1) / guard + 2) * guard;
  size_t slots = o.op == Signal ? 2 : o.window;
  if (slots > SIZE_MAX / stride) fail("allocation size overflow");
  size_t size = slots * stride;
  auto *src = static_cast<unsigned char *>(shmemg_malloc(size));
  auto *dest = static_cast<unsigned char *>(shmemg_malloc(size));
  auto *control = static_cast<Control *>(shmemg_malloc(sizeof(Control)));
  if (!src || !dest || !control) fail("GPU symmetric allocation failed");
  auto *expected = static_cast<unsigned char *>(malloc(size));
  auto *actual = static_cast<unsigned char *>(malloc(size));
  if (!expected || !actual) fail("host allocation failed");

  int peer = 1 - me;
  uint64_t increment = o.op == Add ? peer + 1 : 1;
  for (uint64_t epoch = 1; epoch <= uint64_t(o.warmup) + o.ntimes; ++epoch) {
    Control c = {canary, 0, canary, 0, canary, 0, 0, {}};
    memset(expected, 0xa5, size);
    for (int i = 0; i < o.window; ++i)
      payload(expected + i * stride + guard, o, me, epoch, i);
    destination(actual, size, stride, o, me, epoch, true);
    check(copy_bytes(src, expected, size, to_device), "upload source", o.op, epoch);
    check(copy_bytes(dest, actual, size, to_device), "upload destination", o.op, epoch);
    check(copy_bytes(control, &c, sizeof(c), to_device), "upload control", o.op, epoch);
    check(synchronize(), "synchronize uploads", o.op, epoch);
    shmem_barrier_all();

    measure<<<1, 1>>>(o, src + guard, dest + guard, stride, control, epoch);
    check(launch_error(), "launch measure", o.op, epoch);
    check(synchronize(), "synchronize measure", o.op, epoch);
    shmem_barrier_all();

    check(copy_bytes(&c, control, sizeof(c), to_host), "download control", o.op, epoch);
    if (c.sample.epoch != epoch || c.sample.pe != me || c.left != canary ||
        c.middle != canary || c.right != canary)
      fail("missing participant or invalid control guard", epoch);
    if (o.op == Signal) {
      if (c.observed != epoch || c.signal != epoch || c.ready != (me ? 0 : epoch))
        fail("signal did not advance", epoch);
      if (c.mismatch) fail("reply payload mismatch at signal wait", epoch);
      if (!me && !c.sample.elapsed) fail("unresolved round trip", epoch);
    } else if (!c.sample.issue || c.sample.elapsed < c.sample.issue) {
      fail("unresolved window timing", epoch);
    }
    if (o.atomic())
      for (int i = 0; i < o.window; ++i)
        payload(expected + i * stride + guard, o, me, epoch, i, increment);
    verify(src, expected, actual, size, o.op, epoch, "download source/atomic target");
    destination(expected, size, stride, o, me, epoch, false);
    verify(dest, expected, actual, size, o.op, epoch, "download destination");
    c.sample.khz = khz;
    if (epoch > unsigned(o.warmup)) samples[epoch - o.warmup - 1] = c.sample;
  }
  free(actual);
  free(expected);
  shmemg_free(control);
  shmemg_free(dest);
  shmemg_free(src);
}

static void report(const Options &o, const Sample *samples) {
  int origins = o.op == Signal ? 1 : 2;
  for (int pe = 0; pe < origins; ++pe) {
    double issue = 0, elapsed = 0;
    for (int i = 0; i < o.ntimes; ++i) {
      const Sample &s = samples[size_t(pe) * o.ntimes + i];
      double us = 1000.0 / s.khz;
      issue += s.issue * us;
      elapsed += s.elapsed * us;
      printf("GPU_SAMPLE pe=%d sample=%d timer_khz=%d ", pe, i + 1, s.khz);
      if (o.op == Signal)
        printf("round_trip_ticks=%llu\n", (unsigned long long)s.elapsed);
      else
        printf("issue_ticks=%llu through_quiet_ticks=%llu\n",
               (unsigned long long)s.issue, (unsigned long long)s.elapsed);
    }
    issue /= o.ntimes;
    elapsed /= o.ntimes;
    printf("GPU_RESULT backend=%s bench=%s pe=%d npes=2 target=peer bytes=%d "
           "window=%d warmup=%d ntimes=%d ", backend, names[o.op], pe, o.bytes,
           o.window, o.warmup, o.ntimes);
    if (o.op == Signal) {
      printf("responder=1 round_trip_us=%.9g", elapsed);
    } else {
      printf("issue_window_us=%.9g through_quiet_window_us=%.9g "
             "issue_op_us=%.9g through_quiet_op_us=%.9g ops_per_s=%.9g",
             issue, elapsed, issue / o.window, elapsed / o.window,
             1e6 * o.window / elapsed);
      if (o.op <= Get)
        printf(" MiB_per_s=%.9g", o.bytes * (1e6 / 1048576) * o.window / elapsed);
    }
    puts(" check=pass");
  }
}

int main(int argc, char **argv) {
  Options o;
  int device = 0;
  bool help = argc == 2 && !strcmp(argv[1], "--help");
  if (help || !parse(argc, argv, o, device)) {
    fprintf(stderr, "Usage: %s --bench NAME [--bytes N] [--window N] "
                    "[--warmup N] [--ntimes N] [--device N]\n", argv[0]);
    for (auto name : names) fprintf(stderr, "  %s\n", name);
    return help ? EXIT_SUCCESS : EXIT_FAILURE;
  }
  auto status = set_device(device);
  if (status) {
    fprintf(stderr, "Cannot select GPU %d: %s\n", device, error_string(status));
    return EXIT_FAILURE;
  }
  int provided;
  if (shmem_init_thread(SHMEM_THREAD_SINGLE | SHMEM_DEVICE_KERNEL_INIT, &provided)) {
    fprintf(stderr, "shmem_init_thread failed\n");
    return EXIT_FAILURE;
  }
  if (!(provided & SHMEM_DEVICE_KERNEL_INIT)) fail("kernel support unavailable");
  if (shmem_n_pes() != 2) fail("exactly two PEs required");
  int me = shmem_my_pe();
  agree(o, me);
  if (size_t(o.ntimes) > SIZE_MAX / sizeof(Sample) / 2) fail("too many samples");
  size_t size = o.ntimes * sizeof(Sample);
  auto *local = static_cast<Sample *>(shmem_malloc(size));
  if (!local) fail("sample allocation failed");
  run(o, me, local);
  shmem_barrier_all();
  Sample *all = nullptr;
  if (!me) {
    all = static_cast<Sample *>(malloc(2 * size));
    if (!all) fail("cannot gather samples");
    memcpy(all, local, size);
    shmem_getmem(all + o.ntimes, local, size, 1);
    for (int pe = 0; pe < 2; ++pe) {
      for (int i = 0; i < o.ntimes; ++i) {
        const Sample &s = all[size_t(pe) * o.ntimes + i];
        if (s.pe != pe || s.epoch != uint64_t(o.warmup) + i + 1 || s.khz <= 0)
          fail("incomplete GPU samples", uint64_t(o.warmup) + i + 1);
      }
    }
  }
  shmem_free(local);
  shmem_finalize();
  if (!me) {
    report(o, all);
    free(all);
    if (fflush(stdout) || ferror(stdout)) return EXIT_FAILURE;
  }
  return EXIT_SUCCESS;
}
