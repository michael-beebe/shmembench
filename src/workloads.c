#include "shmembench.h"

#include <limits.h>
#include <math.h>
#include <stdint.h>

enum operation {
  ADD,
  INC,
  SET,
  FETCH,
  FETCH_ADD,
  SWAP,
  CSWAP,
  AND,
  OR,
  XOR,
  FETCH_NBI,
  PUT,
  GET,
  PUT_NBI,
  GET_NBI,
  P,
  G,
  IPUT,
  IGET,
  IBPUT,
  IBGET,
  SIGNAL,
  SIGNAL_NBI,
  SIGNAL_OVERLAP,
  SIGNAL_FETCH,
  SIGNAL_WAIT,
  TEST,
  WAIT,
  TEST_ALL,
  TEST_ANY,
  TEST_SOME,
  WAIT_ALL,
  WAIT_ANY,
  WAIT_SOME,
  TEST_ALL_VECTOR,
  TEST_ANY_VECTOR,
  TEST_SOME_VECTOR,
  WAIT_ALL_VECTOR,
  WAIT_ANY_VECTOR,
  WAIT_SOME_VECTOR
};

static const struct {
  const char *name;
  enum operation op;
  int version;
} operations[] = {{"shmem_atomic_add", ADD, 14},
                  {"shmem_atomic_inc", INC, 14},
                  {"shmem_atomic_set", SET, 14},
                  {"shmem_atomic_fetch", FETCH, 14},
                  {"shmem_atomic_fetch_add", FETCH_ADD, 14},
                  {"shmem_atomic_swap", SWAP, 14},
                  {"shmem_atomic_compare_swap", CSWAP, 14},
                  {"shmem_atomic_and", AND, 14},
                  {"shmem_atomic_or", OR, 14},
                  {"shmem_atomic_xor", XOR, 14},
                  {"shmem_atomic_fetch_nbi", FETCH_NBI, 15},
                  {"shmem_putmem", PUT, 14},
                  {"shmem_getmem", GET, 14},
                  {"shmem_putmem_nbi", PUT_NBI, 14},
                  {"shmem_getmem_nbi", GET_NBI, 14},
                  {"shmem_p", P, 14},
                  {"shmem_g", G, 14},
                  {"shmem_iput", IPUT, 14},
                  {"shmem_iget", IGET, 14},
                  {"shmem_ibput", IBPUT, 16},
                  {"shmem_ibget", IBGET, 16},
                  {"shmem_putmem_signal", SIGNAL, 15},
                  {"shmem_putmem_signal_nbi", SIGNAL_NBI, 15},
                  {"shmem_putmem_signal_nbi_overlap", SIGNAL_OVERLAP, 15},
                  {"shmem_signal_fetch", SIGNAL_FETCH, 15},
                  {"shmem_signal_wait_until", SIGNAL_WAIT, 15},
                  {"shmem_test", TEST, 14},
                  {"shmem_wait_until", WAIT, 14},
                  {"shmem_test_all", TEST_ALL, 15},
                  {"shmem_test_any", TEST_ANY, 15},
                  {"shmem_test_some", TEST_SOME, 15},
                  {"shmem_wait_until_all", WAIT_ALL, 15},
                  {"shmem_wait_until_any", WAIT_ANY, 15},
                  {"shmem_wait_until_some", WAIT_SOME, 15},
                  {"shmem_test_all_vector", TEST_ALL_VECTOR, 15},
                  {"shmem_test_any_vector", TEST_ANY_VECTOR, 15},
                  {"shmem_test_some_vector", TEST_SOME_VECTOR, 15},
                  {"shmem_wait_until_all_vector", WAIT_ALL_VECTOR, 15},
                  {"shmem_wait_until_any_vector", WAIT_ANY_VECTOR, 15},
                  {"shmem_wait_until_some_vector", WAIT_SOME_VECTOR, 15}};

static void fail(const char *message) {
  fprintf(stderr, "PE %d: %s\n", shmem_my_pe(), message);
  shmem_global_exit(EXIT_FAILURE);
}

static size_t product(size_t a, size_t b) {
  if (b && a > SIZE_MAX / b)
    fail("workload allocation size overflow");
  return a * b;
}

static void *scratch(size_t count, size_t width) {
  void *p = malloc(product(count, width));
  if (!p)
    fail("workload local allocation failed");
  return p;
}

/* Zero is reserved for untouched destinations and stride gaps. */
static unsigned char payload(int pe, size_t slot, size_t offset, uint64_t epoch) {
  uint64_t x = offset * UINT64_C(0x9e3779b97f4a7c15);
  x ^= (uint64_t)slot * UINT64_C(0xbf58476d1ce4e5b9);
  x ^= (uint64_t)pe * UINT64_C(0x94d049bb133111eb);
  /* Mix high address bits before reducing to a byte. Spread the base-255
     digits of the round across the payload, changing even one-byte puts. */
  static const uint64_t place[] = {1, 255, 65025, 16581375, 4228250625};
  uint64_t digit = epoch / place[offset % 5];
  return 1 + ((x ^ (x >> 32)) % 255 + epoch + digit) % 255;
}

static void fill_payload(unsigned long *source, size_t slots, size_t span,
                         int pe, uint64_t epoch) {
  for (size_t slot = 0; slot < slots; ++slot) {
    unsigned char *p = (unsigned char *)(source + slot * span);
    for (size_t k = 0; k < span * sizeof(*source); ++k)
      p[k] = payload(pe, slot, k, epoch);
  }
}

static unsigned long scalar_payload(int pe, size_t slot, uint64_t round) {
  unsigned long value;
  unsigned char *data = (unsigned char *)&value;
  for (size_t k = 0; k < sizeof(value); ++k)
    data[k] = payload(pe, slot, k, round);
  return value;
}

static int target(const options *opts, int origin, int slot, int npes) {
  if (!strcmp(opts->target, "self"))
    return origin;
  if (!strcmp(opts->target, "contended"))
    return 0;
  if (!strcmp(opts->target, "peer"))
    return (origin + 1) % npes;
  /* Stable across runtimes and independent of libc rand(). Includes self. */
  uint32_t x = (uint32_t)origin * UINT32_C(747796405) + (uint32_t)slot + 1;
  x = (x ^ (x >> 16)) * UINT32_C(2246822519);
  return (int)((x ^ (x >> 13)) % (uint32_t)npes);
}

static void complete(shmem_ctx_t ctx, int explicit_contexts) {
  if (explicit_contexts)
    shmem_ctx_quiet(ctx);
  else
    shmem_quiet();
}

#ifdef USE_15
static bool poll_notification(const uint64_t *signals, int slot, uint64_t expected,
                              double start, double *stop) {
  uint64_t value = shmem_signal_fetch(signals + slot);
  *stop = mysecond();
  if (*stop - start >= 5.0) {
    fprintf(stderr, "PE %d: notification timeout after 5 s: slot=%d "
                    "expected=%llu observed=%llu\n", shmem_my_pe(), slot,
            (unsigned long long)expected, (unsigned long long)value);
    shmem_global_exit(EXIT_FAILURE);
  }
  if (value > expected)
    fail("notification advanced beyond current sample");
  return value == expected;
}
#endif

#define ISSUE(name, ...)                                                       \
  (opts->contexts ? shmem_ctx_##name(ctx, __VA_ARGS__)                         \
                  : shmem_##name(__VA_ARGS__))

/* Ordinary atomic latency calls have already matched the legacy table. */
bool run_workload(options *opts) {
  bool mode = !strcmp(opts->benchtype, "issue") ||
              !strcmp(opts->benchtype, "quiet") ||
              !strcmp(opts->benchtype, "window");
  bool atomic = !strncmp(opts->bench, "shmem_atomic_", 13);
  if (!mode && !(atomic && !strcmp(opts->benchtype, "latency")))
    return false;
  if (opts->min_msg_size <= 0 || opts->max_msg_size < opts->min_msg_size ||
      opts->max_msg_size > INT_MAX / 2)
    fail("Invalid message size range");
  if (opts->stride <= 0)
    fail("stride must be positive");
  size_t selected;
  for (selected = 0; selected < sizeof(operations) / sizeof(operations[0]);
       ++selected)
    if (!strcmp(opts->bench, operations[selected].name))
      break;
  if (selected == sizeof(operations) / sizeof(operations[0]))
    fail("unsupported checked workload");
  int version = 14;
#ifdef USE_15
  version = 15;
#endif
#ifdef USE_16
  version = 16;
#endif
  if (operations[selected].version > version)
    fail("workload unsupported by selected USE_SHMEM_VERSION");
  enum operation op = operations[selected].op;
#ifdef NO_SHMEM_SIGNAL_WAIT_UNTIL
  if (op == SIGNAL_WAIT)
    fail(
        "unsupported workload: shmem_signal_wait_until disabled in this build");
#endif
  int me = shmem_my_pe(), npes = shmem_n_pes();
  bool contended = !strcmp(opts->target, "contended");
  bool counter = op == ADD || op == INC || op == FETCH_ADD || op == CSWAP;
  bool fetch = op == FETCH || op == FETCH_NBI;
  bool reset_atomic = atomic && !counter;
  bool overlap = op == SIGNAL_OVERLAP;
  bool observation = op >= SIGNAL_FETCH;
  bool signal_observation = op == SIGNAL_FETCH || op == SIGNAL_WAIT;
  const uint64_t ready_signal = (UINT64_C(1) << 32) | 7;
  bool strided = op >= IPUT && op <= IBGET;
  bool scalar = atomic || op == P || op == G || signal_observation ||
                op == TEST || op == WAIT;
  size_t scalar_bytes = signal_observation ? sizeof(uint64_t) : sizeof(unsigned long);
  bool get = op == GET || op == GET_NBI || op == G || op == IGET || op == IBGET;
  bool fetched = fetch || op == FETCH_ADD || op == SWAP || op == CSWAP || op == G;
  bool waiting = op == WAIT || op == SIGNAL_WAIT || op == WAIT_ALL ||
                 op == WAIT_ANY || op == WAIT_SOME || op >= WAIT_ALL_VECTOR;
  bool any = op == TEST_ANY || op == WAIT_ANY || op == TEST_ANY_VECTOR ||
             op == WAIT_ANY_VECTOR;
  bool some = op == TEST_SOME || op == WAIT_SOME || op == TEST_SOME_VECTOR ||
              op == WAIT_SOME_VECTOR;
  bool issue = !strcmp(opts->benchtype, "issue");
  bool quiet_each =
      !strcmp(opts->benchtype, "quiet") || !strcmp(opts->benchtype, "latency");
  if (!observation && strcmp(opts->target, "self") && npes < 2)
    fail("peer/random workloads require at least two PEs");
  if (contended && op != ADD)
    fail("contended target supports only shmem_atomic_add");
  if (observation && opts->target_explicit && strcmp(opts->target, "self"))
    fail("local observations only accept --target self");
  if (overlap && (npes != 2 || strcmp(opts->target, "peer")))
    fail("signal overlap requires exactly two PEs and --target peer");
  if (opts->compute_us && !overlap)
    fail("--compute-us requires shmem_putmem_signal_nbi_overlap");
  if (waiting && !opts->ready)
    fail("wait workloads require --ready 1");
  if (strided && opts->stride < opts->block_size)
    fail("stride must be at least block-size (nonoverlapping blocks)");
  if (opts->block_size != 1 && op != IBPUT && op != IBGET)
    fail("--block-size other than 1 requires ibput or ibget");
  if (opts->mask && op < TEST_ALL)
    fail("--mask requires an array observation");
  if (!opts->ready && op < TEST)
    fail("--ready requires a test workload");
  if (opts->contexts && observation)
    fail("local observations do not accept explicit contexts");
  uint64_t rounds = (uint64_t)opts->warmups + (uint64_t)opts->ntimes;
  if (rounds > ULONG_MAX)
    fail("atomic operand would overflow");
  if (contended &&
      rounds > ULONG_MAX / (unsigned long)npes / (unsigned long)opts->window)
    fail("shared atomic counter would overflow");

  shmem_ctx_t *contexts = NULL;
  if (opts->contexts) {
    contexts = scratch(opts->contexts, sizeof(*contexts));
    double *creation = checked_symmetric_alloc(sizeof(*creation));
    shmem_barrier_all();
    double start = mysecond();
    for (int i = 0; i < opts->contexts; ++i)
      if (shmem_ctx_create(0, contexts + i))
        fail("context creation failed");
    *creation = mysecond() - start;
    shmem_barrier_all();
    if (!me) {
      for (int pe = 0; pe < npes; ++pe) {
        double seconds;
        shmem_getmem(&seconds, creation, sizeof(seconds), pe);
        if (!isfinite(seconds) || seconds <= 0)
          fail("invalid context creation time");
        printf("CONTEXTS pe=%d count=%d create_total_us=%.9g "
               "create_each_us=%.9g\n",
               pe, opts->contexts, seconds * 1e6,
               seconds * 1e6 / opts->contexts);
      }
    }
    shmem_barrier_all();
    shmem_free(creation);
  }

  for (size_t bytes = scalar ? scalar_bytes : (size_t)opts->min_msg_size;
       bytes <= (scalar ? scalar_bytes : (size_t)opts->max_msg_size);) {
    size_t elements = bytes / sizeof(unsigned long);
    bool typed = strided || op >= TEST_ALL;
    if (typed && (!elements || bytes % sizeof(unsigned long)))
      fail("typed workloads require byte sizes divisible by sizeof(unsigned "
           "long)");
    if (strided && elements % (size_t)opts->block_size)
      fail("payload element count must be divisible by block-size");
    size_t blocks = strided ? elements / (size_t)opts->block_size : 0;
    size_t span = (bytes + sizeof(unsigned long) - 1) / sizeof(unsigned long);
    if (strided) {
      size_t offset = product(blocks - 1, (size_t)opts->stride);
      if (offset > SIZE_MAX - (size_t)opts->block_size)
        fail("strided workload span overflow");
      span = offset + (size_t)opts->block_size;
    }
    size_t window = opts->window;
    size_t slots = contended ? 1 : product(observation ? 1 : (size_t)npes, window);
    size_t first_slot = observation || contended ? 0 : (size_t)me * window;
    size_t words = product(slots, span);
    size_t allocation = product(words, sizeof(unsigned long));
    bool rma = op >= PUT && op <= SIGNAL_OVERLAP;
    bool signal = op >= SIGNAL && op <= SIGNAL_WAIT;
    unsigned long *source = rma || op >= TEST ? checked_symmetric_alloc(allocation) : NULL;
    unsigned long *dest = !observation && op != G ? checked_symmetric_alloc(allocation) : NULL;
    unsigned long *returns = fetched ? checked_symmetric_alloc(product(window, sizeof(*returns))) : NULL;
    uint64_t *signals = signal ? checked_symmetric_alloc(product(slots, sizeof(*signals))) : NULL;
    uint64_t *signal_results = signal_observation ? scratch(window, sizeof(*signal_results)) : NULL;
    size_t timing_bytes = (overlap ? 4 : 1) * sizeof(double);
    double *elapsed = checked_symmetric_alloc(timing_bytes);
    size_t *indices = some ? scratch(words, sizeof(*indices)) : NULL;
    size_t *observed = any || some || op == TEST || op == TEST_ALL || op == TEST_ALL_VECTOR
                           ? scratch(window, sizeof(*observed)) : NULL;
    int *peers = observation ? NULL : scratch(window, sizeof(*peers));
    int *status = op >= TEST_ALL ? scratch(span, sizeof(*status)) : NULL;
    unsigned long *values = op >= TEST_ALL_VECTOR ? scratch(span, sizeof(*values)) : NULL;
    size_t excluded = op >= TEST_ALL ? (uint64_t)span * opts->mask / 100 : 0;
    size_t eligible = span - excluded;
    if (waiting && (any || some) && !eligible)
      fail("wait any/some requires a nonempty eligible set");
    if (op >= TEST) {
      bool all = op == TEST_ALL || op == TEST_ALL_VECTOR ||
                 op == WAIT_ALL || op == WAIT_ALL_VECTOR;
      for (size_t j = 0; j < span; ++j) {
        unsigned long value = values ? 7 + 2 * j : 7;
        if (values) values[j] = value + !opts->ready;
        for (size_t slot = 0; slot < window; ++slot)
          source[slot * span + j] = all && j < excluded ? 0 : value;
      }
    }
    if (counter || (rma && dest))
      memset(dest, 0, allocation);
    for (size_t j = 0; signals && j < slots; ++j)
      signals[j] = signal_observation ? ready_signal : 0;
    for (size_t j = 0; status && j < span; ++j)
      status[j] = j < excluded;
    for (int j = 0; peers && j < opts->window; ++j)
      peers[j] = target(opts, me, j, npes);
    memset(elapsed, 0, timing_bytes);
    for (uint64_t round = 0; round < rounds; ++round) {
      /* Keep low bits 101 so each bitwise operation changes the operand. */
      unsigned long input = reset_atomic ? ((unsigned long)round << 3) | 5 : round;
      if (reset_atomic) {
        for (size_t slot = 0; slot < slots; ++slot)
          dest[slot] = fetch ? scalar_payload(me, slot, round) : input;
        if (returns)
          memset(returns, 0, window * sizeof(*returns));
      }
      if (rma && (!overlap || !me))
        fill_payload(source, overlap ? window : slots, span, me, round);
      if (indices)
        memset(indices, 0xff, words * sizeof(*indices));
      /* Publish fresh inputs and finish checking counters before any PE
         starts updating the next window. */
      if (atomic || rma || !round || round == (uint64_t)opts->warmups)
        shmem_barrier_all();
      shmem_ctx_t ctx = opts->contexts
                            ? contexts[round % (uint64_t)opts->contexts]
                            : SHMEM_CTX_DEFAULT;
      double start = mysecond();
#ifdef USE_15
      if (overlap && me == 1) {
        volatile uint64_t work = round + 1;
        double deadline = start + opts->compute_us * 1e-6;
        while (mysecond() < deadline)
          for (int k = 0; k < 256; ++k)
            work = work * UINT64_C(6364136223846793005) + 1;
        double compute_end = mysecond();
        double stop = compute_end;
        int first_pending = opts->window;
        for (int j = 0; j < opts->window; ++j)
          if (!poll_notification(signals, j, round + 1, compute_end, &stop) &&
              first_pending == opts->window)
            first_pending = j;
        for (int j = first_pending; j < opts->window; ++j)
          while (!poll_notification(signals, j, round + 1, compute_end, &stop))
            ;
        if (round >= (uint64_t)opts->warmups) {
          elapsed[0] += stop - start;
          elapsed[1] += compute_end - start;
          elapsed[2] += stop - compute_end;
          elapsed[3] += first_pending == opts->window;
        }
        /* Check visibility before any barrier can supply completion. */
        for (int j = 0; j < opts->window; ++j) {
          unsigned char *data = (unsigned char *)(dest + (size_t)j * span);
          for (size_t k = 0; k < bytes; ++k)
            if (data[k] != payload(0, j, k, round))
              fail("notification payload check failed");
        }
        continue;
      }
#endif
      for (int j = 0; j < opts->window; ++j) {
        size_t slot = contended ? 0 : first_slot + j;
        unsigned long *s = source ? source + slot * span : NULL;
        unsigned long *d = dest ? dest + slot * span : NULL;
        unsigned long *r = returns ? returns + j : NULL;
#ifdef USE_15
        size_t *ix = indices ? indices + (size_t)j * span : NULL;
#endif
        int pe = peers ? peers[j] : me;
        unsigned long compare = opts->ready ? 7 : 8;
        switch (op) {
        case ADD:
          ISSUE(ulong_atomic_add, d, 1, pe);
          break;
        case INC:
          ISSUE(ulong_atomic_inc, d, pe);
          break;
        case SET:
          ISSUE(ulong_atomic_set, d, input + 1, pe);
          break;
        case FETCH:
          *r = ISSUE(ulong_atomic_fetch, d, pe);
          break;
        case FETCH_ADD:
          *r = ISSUE(ulong_atomic_fetch_add, d, 1, pe);
          break;
        case SWAP:
          *r = ISSUE(ulong_atomic_swap, d, input + 1, pe);
          break;
        case CSWAP:
          *r = ISSUE(ulong_atomic_compare_swap, d, round, round + 1, pe);
          break;
        case AND:
          ISSUE(ulong_atomic_and, d, ~4UL, pe);
          break;
        case OR:
          ISSUE(ulong_atomic_or, d, 2, pe);
          break;
        case XOR:
          ISSUE(ulong_atomic_xor, d, 7, pe);
          break;
        case PUT:
          ISSUE(putmem, d, s, bytes, pe);
          break;
        case GET:
          ISSUE(getmem, d, s, bytes, pe);
          break;
        case PUT_NBI:
          ISSUE(putmem_nbi, d, s, bytes, pe);
          break;
        case GET_NBI:
          ISSUE(getmem_nbi, d, s, bytes, pe);
          break;
        case P:
          ISSUE(ulong_p, d, *s, pe);
          break;
        case G:
          *r = ISSUE(ulong_g, s, pe);
          break;
        case IPUT:
          ISSUE(ulong_iput, d, s, opts->stride, opts->stride, elements, pe);
          break;
        case IGET:
          ISSUE(ulong_iget, d, s, opts->stride, opts->stride, elements, pe);
          break;
        case TEST:
          observed[j] = shmem_ulong_test(s, SHMEM_CMP_EQ, compare);
          break;
        case WAIT:
          shmem_ulong_wait_until(s, SHMEM_CMP_EQ, compare);
          break;
#ifdef USE_15
        case FETCH_NBI:
          ISSUE(ulong_atomic_fetch_nbi, r, d, pe);
          break;
        case SIGNAL:
          ISSUE(putmem_signal, d, s, bytes, signals + slot, 1, SHMEM_SIGNAL_ADD,
                pe);
          break;
        case SIGNAL_NBI:
        case SIGNAL_OVERLAP:
          ISSUE(putmem_signal_nbi, d, s, bytes, signals + slot, 1,
                SHMEM_SIGNAL_ADD, pe);
          break;
        case SIGNAL_FETCH:
          signal_results[j] = shmem_signal_fetch(signals + slot);
          break;
#ifndef NO_SHMEM_SIGNAL_WAIT_UNTIL
        case SIGNAL_WAIT:
          signal_results[j] = shmem_signal_wait_until(signals + slot, SHMEM_CMP_EQ,
                                                      ready_signal);
          break;
#endif
        case TEST_ALL:
          observed[j] =
              shmem_ulong_test_all(s, elements, status, SHMEM_CMP_EQ, compare);
          break;
        case TEST_ANY:
          observed[j] =
              shmem_ulong_test_any(s, elements, status, SHMEM_CMP_EQ, compare);
          break;
        case TEST_SOME:
          observed[j] = shmem_ulong_test_some(s, elements, ix, status,
                                              SHMEM_CMP_EQ, compare);
          break;
        case WAIT_ALL:
          shmem_ulong_wait_until_all(s, elements, status, SHMEM_CMP_EQ,
                                     compare);
          break;
        case WAIT_ANY:
          observed[j] = shmem_ulong_wait_until_any(s, elements, status,
                                                   SHMEM_CMP_EQ, compare);
          break;
        case WAIT_SOME:
          observed[j] = shmem_ulong_wait_until_some(s, elements, ix, status,
                                                    SHMEM_CMP_EQ, compare);
          break;
        case TEST_ALL_VECTOR:
          observed[j] = shmem_ulong_test_all_vector(s, elements, status,
                                                    SHMEM_CMP_EQ, values);
          break;
        case TEST_ANY_VECTOR:
          observed[j] = shmem_ulong_test_any_vector(s, elements, status,
                                                    SHMEM_CMP_EQ, values);
          break;
        case TEST_SOME_VECTOR:
          observed[j] = shmem_ulong_test_some_vector(s, elements, ix, status,
                                                     SHMEM_CMP_EQ, values);
          break;
        case WAIT_ALL_VECTOR:
          shmem_ulong_wait_until_all_vector(s, elements, status, SHMEM_CMP_EQ,
                                            values);
          break;
        case WAIT_ANY_VECTOR:
          observed[j] = shmem_ulong_wait_until_any_vector(s, elements, status,
                                                          SHMEM_CMP_EQ, values);
          break;
        case WAIT_SOME_VECTOR:
          observed[j] = shmem_ulong_wait_until_some_vector(
              s, elements, ix, status, SHMEM_CMP_EQ, values);
          break;
#endif
#ifdef USE_16
        case IBPUT:
          ISSUE(ulong_ibput, d, s, opts->stride, opts->stride, opts->block_size,
                blocks, pe);
          break;
        case IBGET:
          ISSUE(ulong_ibget, d, s, opts->stride, opts->stride, opts->block_size,
                blocks, pe);
          break;
#endif
        default:
          fail("workload not compiled");
        }
        if (quiet_each)
          complete(ctx, opts->contexts);
      }
      if (!issue && !quiet_each)
        complete(ctx, opts->contexts);
      double duration = mysecond() - start;
      if (issue)
        complete(ctx, opts->contexts);
      if (round >= (uint64_t)opts->warmups)
        *elapsed += duration;
      if (overlap)
        continue;
      /* All issuers must drain their contexts before targets check or reset. */
      if (rma || atomic)
        shmem_barrier_all();
      if (atomic) {
        unsigned long result = counter ? round + 1 : input;
        if (op == SET || op == SWAP) result = input + 1;
        if (op == AND) result = input & ~4UL;
        if (op == OR) result = input | 2;
        if (op == XOR) result = input ^ 7;
        for (size_t slot = 0; slot < slots; ++slot) {
          unsigned long expected = counter ? 0 : input;
          if (fetch)
            expected = scalar_payload(me, slot, round);
          else if (contended)
            expected = me == 0 ? result * npes * window : 0;
          else if (target(opts, slot / window, slot % window, npes) == me)
            expected = result;
          if (dest[slot] != expected)
            fail("atomic operand check failed");
        }
      }
      if (rma && dest) {
        for (size_t slot = 0; slot < slots; ++slot) {
          int origin = slot / window;
          int j = slot % window;
          bool updated = get ? origin == me : target(opts, origin, j, npes) == me;
          int source_pe = get ? peers[j] : origin;
          unsigned char *d = (unsigned char *)(dest + slot * span);
          for (size_t k = 0; k < span * sizeof(*dest); ++k) {
            bool active = strided ? (k / sizeof(*dest)) % opts->stride <
                                        (size_t)opts->block_size : k < bytes;
            unsigned char expected = updated && active ? payload(source_pe, slot, k, round) : 0;
            if (d[k] != expected)
              fail("RMA payload check failed");
          }
#ifdef USE_15
          if (signals && shmem_signal_fetch(signals + slot) != (updated ? round + 1 : 0))
            fail("signal count check failed");
#endif
        }
        continue;
      }
      for (int j = 0; j < opts->window; ++j) {
        if (op == G || fetch) {
          size_t slot = (size_t)me * window + j;
          if (returns[j] != scalar_payload(peers[j], slot, round))
            fail(fetch ? "fetched operand check failed" : "scalar get payload check failed");
        } else if (fetched && returns[j] != input)
          fail("fetched operand check failed");
        if (signal_observation && signal_results[j] != ready_signal)
          fail("signal result check failed");
        if (op == TEST && observed[j] != (size_t)opts->ready)
          fail("scalar test result check failed");
        if (op == TEST_ALL || op == TEST_ALL_VECTOR) {
          if (observed[j] != (size_t)(opts->ready || !eligible))
            fail("test_all result check failed");
        }
        if (any && ((opts->ready && eligible)
                        ? (observed[j] < excluded || observed[j] >= span)
                        : observed[j] != SIZE_MAX))
          fail("any result check failed");
        if (some) {
          size_t count = observed[j];
          /* A wait can return after one match. Tests see a stable set. */
          if (waiting ? (!count || count > eligible)
                      : count != (opts->ready ? eligible : 0))
            fail("some count check failed");
          for (size_t k = 0; k < count; ++k) {
            size_t index = indices[(size_t)j * span + k];
            if (index < excluded || index >= span)
              fail("some index check failed");
            if (status[index])
              fail("duplicate some index");
            status[index] = 1;
          }
          memset(status + excluded, 0, eligible * sizeof(*status));
        }
      }
    }
#ifdef USE_15
    if (overlap) {
      shmem_barrier_all();
      for (size_t slot = 0; slot < slots; ++slot) {
        bool updated = me == 1 && slot < window;
        unsigned char *d = (unsigned char *)(dest + slot * span);
        for (size_t k = updated ? bytes : 0; k < span * sizeof(*dest); ++k)
          if (d[k])
            fail("unexpected notification payload");
        if (shmem_signal_fetch(signals + slot) != (updated ? rounds : 0))
          fail("signal count check failed");
      }
    }
#endif
    /* No PE may print a successful row until every participant validates. */
    if (!isfinite(elapsed[0]) || elapsed[0] <= 0)
      fail("invalid or zero elapsed time");
    if (overlap && me == 1)
      for (int k = 1; k < 4; ++k)
        if (!isfinite(elapsed[k]) || elapsed[k] < 0)
          fail("invalid overlap timing");
    shmem_barrier_all();
    if (!me) {
      for (int pe = 0; pe < npes; ++pe) {
        double timing[4];
        shmem_getmem(timing, elapsed, timing_bytes, pe);
        double seconds = timing[0];
        if (overlap && pe == 1) {
          printf("NOTIFY_RESULT bench=%s bytes=%zu pe=1 window=%d ntimes=%d "
                 "warmup=%d "
                 "contexts=%d requested_compute_us=%d compute_us=%.9g "
                 "poll_us=%.9g "
                 "total_us=%.9g first_poll_ready_windows=%.0f check=pass\n",
                 opts->bench, bytes, opts->window, opts->ntimes, opts->warmups,
                 opts->contexts, opts->compute_us,
                 timing[1] * 1e6 / opts->ntimes, timing[2] * 1e6 / opts->ntimes,
                 seconds * 1e6 / opts->ntimes, timing[3]);
          continue;
        }
        double count = (double)opts->ntimes * opts->window;
        printf("RESULT bench=%s bytes=%zu pe=%d target=%s mode=%s window=%d "
               "ntimes=%d warmup=%d contexts=%d stride=%d block=%d ready=%d "
               "mask=%d "
               "us=%.9g ops_per_s=%.9g MiB_per_s=%.9g check=pass\n",
               opts->bench, bytes, pe, observation ? "local" : opts->target,
               !strcmp(opts->benchtype, "latency") ? "quiet" : opts->benchtype,
               opts->window, opts->ntimes, opts->warmups, opts->contexts,
               opts->stride, opts->block_size, opts->ready, opts->mask,
               seconds * 1e6 / count, count / seconds,
               observation ? 0.0 : count * bytes / seconds / 1048576.0);
      }
      flush_result(bytes);
    }
    shmem_barrier_all();
    shmem_free(elapsed);
    if (signals) shmem_free(signals);
    if (returns) shmem_free(returns);
    if (dest) shmem_free(dest);
    if (source) shmem_free(source);
    free(signal_results);
    free(values);
    free(status);
    free(peers);
    free(observed);
    free(indices);
    if (scalar || bytes > (size_t)opts->max_msg_size / 2)
      break;
    bytes *= 2;
  }
  for (int i = 0; i < opts->contexts; ++i)
    shmem_ctx_destroy(contexts[i]);
  free(contexts);
  return true;
}
