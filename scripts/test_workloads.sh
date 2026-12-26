#!/bin/bash
set -eu

disabled=0
if [ "${1:-}" = --no-signal-wait ]; then
  disabled=1
  shift
fi
if [ "$#" -lt 3 ] || [[ ! $1 =~ ^(14|15|16)$ ]]; then
  echo "Usage: $0 [--no-signal-wait] 14|15|16 BENCHMARK LAUNCHER [ARGS...]" >&2
  echo "Launcher must start exactly two PEs with a timeout." >&2
  exit 1
fi
version=$1
benchmark=$2
shift 2
launcher=("$@")
word_bytes=$(( $(getconf LONG_BIT) / 8 ))

run() {
  echo "CHECK $*"
  local args=(--ntimes 2 --warmup 1 --window 3 --min 32 --max 32 "$@")
  local i routine mode window ntimes bytes compute_us=0 target=peer mask=0 ready=1
  local contexts=0 stride=10 block=1 warmup
  for ((i=0; i<${#args[@]}; i+=2)); do
    case ${args[i]} in
      --bench) routine=${args[i+1]} ;;
      --benchtype) mode=${args[i+1]} ;;
      --window) window=${args[i+1]} ;;
      --ntimes) ntimes=${args[i+1]} ;;
      --warmup) warmup=${args[i+1]} ;;
      --contexts) contexts=${args[i+1]} ;;
      --stride) stride=${args[i+1]} ;;
      --block-size) block=${args[i+1]} ;;
      --compute-us) compute_us=${args[i+1]} ;;
      --target) target=${args[i+1]} ;;
      --mask) mask=${args[i+1]} ;;
      --ready) ready=${args[i+1]} ;;
      --min) bytes=${args[i+1]} ;;
    esac
  done
  if [ "$mode" = latency ]; then mode=quiet; fi
  case $routine in
    shmem_signal_fetch|shmem_signal_wait_until) bytes=8 ;;
    shmem_atomic_*|shmem_p|shmem_g|shmem_test|shmem_wait_until) bytes=$word_bytes ;;
  esac
  if ! output=$("${launcher[@]}" "$benchmark" "${args[@]}" 2>&1); then
    echo "$output" >&2
    exit 1
  fi
  case $routine in
    shmem_test*|shmem_wait_until*|shmem_signal_*) target=local ;;
  esac
  awk -v bench="$routine" -v mode="$mode" -v window="$window" \
      -v warmup="$warmup" -v contexts="$contexts" -v stride="$stride" -v block="$block" \
      -v ntimes="$ntimes" -v bytes="$bytes" -v target="$target" -v mask="$mask" -v ready="$ready" \
      -v compute_us="$compute_us" '
    function check_numbers(names, fields, i) {
      split(names, fields)
      for (i in fields)
        if (f[fields[i]] !~ /^[0-9]+([.][0-9]+)?([eE][-+]?[0-9]+)?$/) exit 1
    }
    /^(NOTIFY_)?RESULT / {
      print
      delete f
      for (i=2; i<=NF; i++) {
        split($i, a, "=")
        f[a[1]]=a[2]
      }
      check_numbers("warmup contexts")
      if (f["warmup"] != warmup || f["contexts"] != contexts ||
          f["bench"] != bench || f["window"] != window || f["ntimes"] != ntimes ||
          f["bytes"] != bytes || $NF != "check=pass" || f["pe"] !~ /^[01]$/ ||
          ++seen[f["pe"]] != 1) exit 1
    }
    /^NOTIFY_RESULT / {
      if (bench != "shmem_putmem_signal_nbi_overlap" || f["pe"] != 1) exit 1
      check_numbers("compute_us poll_us total_us first_poll_ready_windows requested_compute_us")
      if (f["requested_compute_us"] != compute_us || f["compute_us"]+0 < compute_us-0.001 ||
          f["total_us"]+0 <= 0 || f["first_poll_ready_windows"]+0 > ntimes) exit 1
      ratio = (f["compute_us"] + f["poll_us"]) / f["total_us"]
      if (ratio < 1-1.01e-8 || ratio > 1+1.01e-8) exit 1
    }
    /^RESULT / {
      if (f["mode"] != mode || (bench == "shmem_putmem_signal_nbi_overlap" && f["pe"] == 1)) exit 1
      check_numbers("us ops_per_s MiB_per_s mask ready stride block")
      if (f["stride"] != stride || f["block"] != block) exit 1
      if (f["target"] != target || f["mask"] != mask || f["ready"] != ready) exit 1
      if (f["us"]+0 <= 0 || f["ops_per_s"]+0 <= 0) exit 1
      # Each %.9g field can round by 5e-9 relative to the exact value.
      rate = f["us"] * f["ops_per_s"] / 1e6
      volume = f["MiB_per_s"] * 1048576 / (bytes * f["ops_per_s"])
      if (rate < 1-1.01e-8 || rate > 1+1.01e-8) exit 1
      if (target == "local" ? f["MiB_per_s"]+0 != 0 : (volume < 1-1.01e-8 || volume > 1+1.01e-8)) exit 1
    }
    END { if (!seen[0] || !seen[1]) exit 1 }
  ' <<<"$output"
}

reject() {
  local diagnostic=$1
  shift
  echo "REJECT $*"
  status=0
  output=$("${launcher[@]}" "$benchmark" --ntimes 2 --warmup 0 "$@" 2>&1) || status=$?
  if [ "$status" != 1 ] || ! grep -Fq -- "$diagnostic" <<<"$output"; then
    echo "Expected exit 1 and '$diagnostic', got $status: $output" >&2
    exit 1
  fi
  if echo "$output" | grep -Eq '^(RESULT|NOTIFY_RESULT|Avg Time per |Message Size)'; then
    echo "Rejected input printed successful rows: $output" >&2
    exit 1
  fi
}

for mode in issue quiet window; do
  run --bench shmem_atomic_add --benchtype "$mode" --target contended
  if [ "$version" -ge 15 ]; then
    run --bench shmem_putmem_signal_nbi_overlap --benchtype "$mode" --compute-us 0
  fi
done
run --bench shmem_atomic_add --benchtype window --target contended --contexts 8 --ntimes 9
if [ "$version" -ge 15 ]; then
  run --bench shmem_putmem_signal_nbi_overlap --benchtype window --compute-us 1000
  run --bench shmem_putmem_signal_nbi_overlap --benchtype window --compute-us 1000 --contexts 8 --ntimes 9
else
  reject 'unsupported by selected' --bench shmem_putmem_signal_nbi_overlap --benchtype window
fi
reject 'contended target' --bench shmem_atomic_fetch_add --benchtype window --target contended
reject '--compute-us requires' --bench shmem_atomic_add --compute-us 1
if [ "$version" -ge 15 ]; then
  reject 'signal overlap requires' --bench shmem_putmem_signal_nbi_overlap --target self
fi
reject 'Invalid --compute-us' --bench shmem_putmem_signal_nbi_overlap --compute-us -1

for contexts in 0 1 8 32; do
  run --bench shmem_atomic_add --benchtype window --contexts "$contexts" --ntimes 33
  if [ "$contexts" != 0 ]; then
    echo "$output" | grep '^CONTEXTS '
    for pe in 0 1; do
      test "$(echo "$output" | grep -c "^CONTEXTS pe=$pe count=$contexts ")" = 1
    done
  fi
done
run --bench shmem_atomic_fetch_add --benchtype issue --contexts 8 --ntimes 9
run --bench shmem_putmem_nbi --benchtype quiet --contexts 8 --ntimes 9
run --bench shmem_getmem_nbi --benchtype window --contexts 8 --ntimes 9
if [ "$version" -ge 15 ]; then
  run --bench shmem_putmem_signal_nbi --benchtype window --contexts 8 --ntimes 9
fi
reject 'local observations' --bench shmem_test --benchtype issue --contexts 1
reject 'Benchmark or benchtype not found' --bench shmem_getmem --contexts 1
reject 'Invalid --contexts' --bench shmem_atomic_add --contexts -1
reject 'Invalid --contexts' --bench shmem_atomic_add --contexts 3x

output=$("${launcher[@]}" "$benchmark" --bench shmem_atomic_add \
  --min invalid --max 0 --ntimes 2 --warmup 0)
grep -q '^Avg Time per Operation (us):' <<<"$output"
run --bench shmem_atomic_add --benchtype latency --window 1

for mode in issue quiet window; do
  for bench in shmem_atomic_add shmem_atomic_fetch_add shmem_putmem_nbi shmem_getmem_nbi; do
    run --bench "$bench" --benchtype "$mode"
  done
done
for target in self random; do
  run --bench shmem_atomic_add --benchtype window --target "$target"
done
for op in inc set fetch swap compare_swap and or xor; do
  run --bench "shmem_atomic_$op" --benchtype latency
done
for bench in shmem_p shmem_g shmem_test shmem_wait_until shmem_iput shmem_iget; do
  run --bench "$bench" --benchtype quiet --stride 3
done
run --bench shmem_test --benchtype issue --ready 0 --target self
reject 'local observations only accept' --bench shmem_test --target peer
reject 'local observations only accept' --bench shmem_wait_until --target random
run --bench shmem_iput --benchtype window --stride 252

if [ "$version" -ge 15 ]; then
  for bench in shmem_atomic_fetch_nbi shmem_putmem_signal shmem_putmem_signal_nbi \
      shmem_signal_fetch shmem_signal_wait_until; do
    if [ "$bench" = shmem_signal_wait_until ] &&
       [ "$disabled" = 1 ]; then
      reject 'disabled in this build' --bench "$bench" --benchtype window
    else
      run --bench "$bench" --benchtype window
    fi
  done
  for family in test wait_until; do
    for kind in all any some all_vector any_vector some_vector; do
      run --bench "shmem_${family}_$kind" --benchtype issue --mask 50
    done
  done
  run --bench shmem_test_any --benchtype issue --ready 0
  run --bench shmem_test_some_vector --benchtype issue --ready 0 --mask 50
  run --bench shmem_test_any --benchtype issue --mask 100
  reject 'typed workloads require' --bench shmem_test_all --benchtype issue --min 1 --max 1
  run --bench shmem_test_all --benchtype issue --ready 0 --mask 100
  # Three fully masked calls can finish within one 100 ns clock tick.
  run --bench shmem_test_some --benchtype issue --mask 100 --window 32
else
  reject 'unsupported by selected' --bench shmem_atomic_fetch_nbi --benchtype window
  reject 'Benchmark or benchtype not found' --bench shmem_alltoallmem
  reject 'unsupported by selected' --bench shmem_test_all --benchtype issue
fi
if [ "$version" -ge 16 ]; then
  run --bench shmem_ibput --benchtype window --min 48 --max 48 --stride 3 --block-size 2
  run --bench shmem_ibget --benchtype window --min 48 --max 48 --stride 3 --block-size 2
else
  reject 'unsupported by selected' --bench shmem_ibput --benchtype window
fi
reject 'unsupported checked workload' --bench missing
reject '--block-size other than 1' --bench shmem_putmem --benchtype window --block-size 2
reject 'Benchmark or benchtype not found' --bench shmem_atomic_add --benchtype bw
reject 'unsupported checked workload' --bench shmem_barrier_all --benchtype window
reject 'wait workloads require' --bench shmem_wait_until --ready 0
reject 'Invalid message size range' --bench shmem_putmem_nbi --benchtype window --min 0
reject 'stride must be positive' --bench shmem_iput --benchtype quiet --stride 0
reject 'Invalid --ready' --bench shmem_test --benchtype issue --ready 2
reject 'Invalid --mask' --bench shmem_test_all --benchtype issue --mask 101
reject 'Invalid --window' --bench shmem_atomic_add --window 0
reject 'Invalid --window' --bench shmem_atomic_add --window 3x
reject 'Invalid --target' --bench shmem_atomic_add --target elsewhere
reject 'Invalid message size range' --bench shmem_getmem --min 32 --max 8
reject 'Invalid message size range' --bench shmem_getmem --max 2147483647
for bench in shmem_iput shmem_iget; do
  reject 'strided size overflow' --bench "$bench" --min 8 --max 16 --stride 1073741825
done
if [ "$version" -ge 15 ]; then
  output=$("${launcher[@]}" "$benchmark" --bench shmem_alltoallsmem \
    --min 8 --max 8 --stride 268435457 --ntimes 2 --warmup 0)
  grep -Eq '^ *8 +[0-9]' <<<"$output"
  reject 'strided size overflow' --bench shmem_alltoallsmem --min 107374183 --max 107374183
fi
echo "Workload controls passed (OpenSHMEM $version)."
