#!/bin/sh
# The kit gate. `make check` runs it from the kit directory after the build.
set -eu
fail=0
count=0
# kit LIST FILE prints --kit when FILE is a line of LIST. A row whose text uses a
# kit name or a Nat or word literal is a kit row (orbit-lang S3); the others run
# in guest mode.
kit() {
  if [ -f "$1" ] && rg -q -x -F "$2" "$1"; then echo --kit; fi
}
for prog in examples/*.lang; do
  out=$(build/langc $(kit examples/kit.txt "${prog#examples/}") check "$prog" 2>&1) || true
  count=$((count + 1))
  if [ "$out" != "ok" ]; then
    echo "FAIL $prog: $out"
    fail=$((fail + 1))
  fi
done
echo "examples: $count checked, $fail failed"

tmp=$(mktemp -d "${TMPDIR:-/tmp}/langc-gate.XXXXXXXX")
fixture_pid=""
gate_cleanup() {
  if [ -n "$fixture_pid" ]; then
    kill "$fixture_pid" 2>/dev/null || true
    wait "$fixture_pid" 2>/dev/null || true
    fixture_pid=""
  fi
  rm -rf "$tmp"
}
trap gate_cleanup EXIT
awk 'BEGIN { printf "def deep : Nat := " } { } END {
  for (i = 0; i < 1100; i++) printf "("; printf "1"; for (i = 0; i < 1100; i++) printf ")"; print "" }' </dev/null >"$tmp/deep.lang"

# refusals DIR LABEL: each line of DIR/expect.txt is `FILE CODE`. `langc check`
# must exit 1 and print `langc: CODE: ...` on stderr.
refusals() {
  checked=0
  while read -r file code; do
    path="$1/$file"
    [ "$file" = "deep.lang" ] && path="$tmp/deep.lang"
    status=0
    build/langc $(kit "$1/kit.txt" "$file") check "$path" 2>"$tmp/err" >/dev/null || status=$?
    first=$(head -n 1 "$tmp/err")
    checked=$((checked + 1))
    case "$status:$first" in
      "1:langc: $code: "*) ;;
      *) echo "FAIL $file: want exit 1 and $code, got exit $status: $first"; fail=$((fail + 1)) ;;
    esac
  done <"$1/expect.txt"
  echo "$2 refusals: $checked checked"
}
refusals test/parse parse
refusals test/check check

# A REFUSE_KIT row refuses a kit item in guest mode only: `langc --kit check`
# must print ok.
kit_only=0
while read -r file code; do
  [ "$code" = "REFUSE_KIT" ] || continue
  status=0
  out=$(build/langc --kit check "test/check/$file" 2>&1) || status=$?
  kit_only=$((kit_only + 1))
  if [ "$status:$out" != "0:ok" ]; then
    echo "FAIL $file: want ok under --kit, got exit $status: $out"
    fail=$((fail + 1))
  fi
done <test/check/expect.txt
echo "kit-only refusals: $kit_only checked"

# A refl refusal shows both normal forms.
build/langc $(kit test/check/kit.txt bad-refl.lang) check test/check/bad-refl.lang 2>"$tmp/err" >/dev/null || true
if ! rg -q -F 'the path at i1 is some 1201, but the type needs some 1200' "$tmp/err"; then
  echo "FAIL bad-refl.lang: the message does not show both normal forms"
  fail=$((fail + 1))
fi

# A REFUSE_TIME refusal names the op-count form.
build/langc $(kit test/check/kit.txt time-block.lang) check test/check/time-block.lang 2>"$tmp/err" >/dev/null || true
if rg -q -F 'count operations: a position is `len r` (an OpPos) and a deadline is a count of later operations' "$tmp/err"; then
  echo "time hint: 1 checked"
else
  echo "FAIL time-block.lang: the message does not name the op-count form"
  fail=$((fail + 1))
fi

# Each line of test/eval/expect.txt is `FILE NAME [ARGS] => OUTPUT`. `langc eval`
# must exit 0 and print OUTPUT.
evals=0
while IFS= read -r line; do
  want=${line#* => }
  set -- ${line%% => *}
  file=$1
  name=$2
  shift 2
  status=0
  got=$(build/langc $(kit examples/kit.txt "$file.lang") eval "examples/$file.lang" "$name" "$@" 2>"$tmp/err") || status=$?
  first=$(head -n 1 "$tmp/err")
  evals=$((evals + 1))
  case "$status|$got|$first" in
    "0|$want|"*) ;;
    *) echo "FAIL eval $file $name: want $want, got exit $status: $got $first"; fail=$((fail + 1)) ;;
  esac
done <test/eval/expect.txt
echo "evals: $evals checked"

# eval_refused STATUS CODE NAME [ARGS]: `langc --kit eval examples/entries.lang
# NAME ARGS` must exit STATUS and print `langc: CODE: NAME: ...` on stderr.
eval_refused() {
  want_status=$1
  code=$2
  shift 2
  status=0
  build/langc --kit eval examples/entries.lang "$@" 2>"$tmp/err" >/dev/null || status=$?
  case "$status:$(head -n 1 "$tmp/err")" in
    "$want_status:langc: $code: $1: "*) ;;
    *) echo "FAIL eval $*: want exit $want_status and $code, got exit $status"; fail=$((fail + 1)) ;;
  esac
}
eval_refused 2 EVAL_ARGS addPrice 1
eval_refused 2 EVAL_ARGS addPrice x 1
eval_refused 2 EVAL_ARGS addPrice 18446744073709551616 1
eval_refused 2 EVAL_ARGS pick 2 x 9
eval_refused 1 EVAL_ENTRY nope

# S4 guest eval vector files (test/eval/b*.lang): each `def t_* : Bool` runs in
# guest mode and must print 1.
b_files=0
b_vecs=0
for bfile in test/eval/b*.lang; do
  [ -f "$bfile" ] || continue
  b_files=$((b_files + 1))
  status=0
  out=$(build/langc check "$bfile" 2>&1) || status=$?
  if [ "$status:$out" != "0:ok" ]; then
    echo "FAIL $bfile: check exit $status: $out"
    fail=$((fail + 1))
    continue
  fi
  for vname in $(rg -o '^def (t_[A-Za-z0-9_]+)\b' -r '$1' "$bfile"); do
    status=0
    got=$(build/langc eval "$bfile" "$vname" 2>"$tmp/err") || status=$?
    first=$(head -n 1 "$tmp/err")
    b_vecs=$((b_vecs + 1))
    case "$status|$got|$first" in
      "0|1|"*) ;;
      *) echo "FAIL $bfile $vname: want 1, got exit $status: $got $first"; fail=$((fail + 1)) ;;
    esac
  done
done
# S4 U2 entry ABI checks for Int, Bool and Text (with args, Option and EVAL_ARGS).
b_abi=0
abi_eq() {
  ab_file=$1; ab_name=$2; ab_want=$3; shift 3
  status=0
  got=$(build/langc eval "$ab_file" "$ab_name" "$@" 2>"$tmp/err") || status=$?
  b_abi=$((b_abi + 1))
  if [ "$status:$got" != "0:$ab_want" ]; then
    echo "FAIL abi $ab_file $ab_name $*: want $ab_want, got exit $status: $got $(head -n 1 "$tmp/err")"
    fail=$((fail + 1))
  fi
}
abi_eq test/eval/b1-int.lang entryAdd 18446744073709551616 18446744073709551615 1
abi_eq test/eval/b1-int.lang entryAdd -42 -17 -25
abi_eq test/eval/b1-int.lang entryPos none -5
abi_eq test/eval/b1-int.lang entryPos 9 9
abi_eq test/eval/b1-bool.lang entryFlip 0 true
abi_eq test/eval/b1-bool.lang entryFlip 1 false
abi_eq test/eval/b1-bool.lang entryFlip 0 1
abi_eq test/eval/b1-bool.lang entryGreet yes true
abi_eq test/eval/b1-bool.lang entryGreet no 0
abi_eq test/eval/b1-bool.lang entryEcho "hello world" "hello world"
status=0
build/langc eval test/eval/b1-int.lang entryAdd notanint 1 2>"$tmp/err" >/dev/null || status=$?
b_abi=$((b_abi + 1))
case "$status:$(head -n 1 "$tmp/err")" in
  "2:langc: EVAL_ARGS: entryAdd: "*) ;;
  *) echo "FAIL abi bad Int arg: exit $status $(head -n 1 "$tmp/err")"; fail=$((fail + 1)) ;;
esac
status=0
build/langc eval test/eval/b1-bool.lang entryFlip 2 2>"$tmp/err" >/dev/null || status=$?
b_abi=$((b_abi + 1))
case "$status:$(head -n 1 "$tmp/err")" in
  "2:langc: EVAL_ARGS: entryFlip: "*) ;;
  *) echo "FAIL abi bad Bool arg: exit $status $(head -n 1 "$tmp/err")"; fail=$((fail + 1)) ;;
esac
# Flipped vectors: string.lang, guest Nat, and guest Map files now check ok in guest mode.
for flipf in test/parse/string.lang test/check/kit-type-nat.lang test/check/kit-literal-nat.lang test/check/kit-literal-nat-infer.lang test/check/kit-type-map.lang test/check/kit-map-op.lang; do
  status=0
  out=$(build/langc check "$flipf" 2>&1) || status=$?
  if [ "$status:$out" != "0:ok" ]; then
    echo "FAIL flipped $flipf: want ok, got exit $status: $out"
    fail=$((fail + 1))
  fi
done
echo "b-group evals: $b_files files, $b_vecs vectors, $b_abi abi checked"

# S6 U5 native eval grid: compare `langc eval` and `langc --engine native eval`
# on the 110 eval rows, the 23 U5 refusal definitions, and all b-group vectors.
# Rows listed in test/native/refuse.txt must exit 1 with that code. Every other
# row must match stdout and exit (class compare on EVAL_FUEL and EVAL_DEPTH).
ne_checked=0
ne_parity=0
ne_kan=0
ne_defer=0
ne_mismatches=0
ne_mod_seq=0
ne_alarm=""
ne_asep=$(printf '\037')
: >"$tmp/ne_ref_seen.txt"
: >"$tmp/ne_seen_mods.txt"
: >"$tmp/ne_mods.txt"

ne_err_code() {
  ne_line=$(head -n 1 "$1")
  case "$ne_line" in
    "langc: "*)
      ne_rest=${ne_line#langc: }
      echo "${ne_rest%%:*}"
      ;;
    *)
      echo ""
      ;;
  esac
}

ne_check_row() {
  ne_grp=$1
  ne_kmode=$2
  ne_file=$3
  ne_name=$4
  shift 4

  ne_es=0
  if [ "$ne_kmode" = "kit" ]; then
    if [ -n "$ne_alarm" ]; then
      perl -e 'alarm shift; exec @ARGV' "$ne_alarm" build/langc --kit eval "$ne_file" "$ne_name" "$@" >"$tmp/ne_e.out" 2>"$tmp/ne_e.err" || ne_es=$?
    else
      build/langc --kit eval "$ne_file" "$ne_name" "$@" >"$tmp/ne_e.out" 2>"$tmp/ne_e.err" || ne_es=$?
    fi
  else
    if [ -n "$ne_alarm" ]; then
      perl -e 'alarm shift; exec @ARGV' "$ne_alarm" build/langc eval "$ne_file" "$ne_name" "$@" >"$tmp/ne_e.out" 2>"$tmp/ne_e.err" || ne_es=$?
    else
      build/langc eval "$ne_file" "$ne_name" "$@" >"$tmp/ne_e.out" 2>"$tmp/ne_e.err" || ne_es=$?
    fi
  fi

  ne_ns=0
  if [ "$ne_kmode" = "kit" ]; then
    if [ -n "$ne_alarm" ]; then
      perl -e 'alarm shift; exec @ARGV' "$ne_alarm" build/langc --kit --engine native eval "$ne_file" "$ne_name" "$@" >"$tmp/ne_n.out" 2>"$tmp/ne_n.err" || ne_ns=$?
    else
      build/langc --kit --engine native eval "$ne_file" "$ne_name" "$@" >"$tmp/ne_n.out" 2>"$tmp/ne_n.err" || ne_ns=$?
    fi
  else
    if [ -n "$ne_alarm" ]; then
      perl -e 'alarm shift; exec @ARGV' "$ne_alarm" build/langc --engine native eval "$ne_file" "$ne_name" "$@" >"$tmp/ne_n.out" 2>"$tmp/ne_n.err" || ne_ns=$?
    else
      build/langc --engine native eval "$ne_file" "$ne_name" "$@" >"$tmp/ne_n.out" 2>"$tmp/ne_n.err" || ne_ns=$?
    fi
  fi

  ne_ec=$(ne_err_code "$tmp/ne_e.err")
  ne_nc=$(ne_err_code "$tmp/ne_n.err")
  ne_g_checked=$((ne_g_checked + 1))
  ne_checked=$((ne_checked + 1))

  ne_want_ref=$(awk -v g="$ne_grp" -v f="$ne_file" -v n="$ne_name" '$1 == g && $2 == f && $3 == n { print $4; exit }' test/native/refuse.txt)
  if [ -n "$ne_want_ref" ]; then
    if [ "$ne_ns" -eq 1 ] && [ "$ne_nc" = "$ne_want_ref" ]; then
      if [ "$ne_want_ref" = "NATIVE_REFUSE_KAN" ]; then
        ne_g_kan=$((ne_g_kan + 1))
        ne_kan=$((ne_kan + 1))
      # S6 U6: no row in test/native/refuse.txt and no path in src/ gives
      # NATIVE_REFUSE_DEFER now (46 rows, all NATIVE_REFUSE_KAN). This branch
      # and the DEFER test below stay, so that a new DEFER row is counted.
      elif [ "$ne_want_ref" = "NATIVE_REFUSE_DEFER" ]; then
        ne_g_defer=$((ne_g_defer + 1))
        ne_defer=$((ne_defer + 1))
      else
        echo "FAIL native eval $ne_grp $ne_file $ne_name: bad refuse.txt code $ne_want_ref"
        ne_g_mismatches=$((ne_g_mismatches + 1))
        ne_mismatches=$((ne_mismatches + 1))
        fail=$((fail + 1))
        return
      fi
      echo "$ne_grp $ne_file $ne_name $ne_want_ref" >>"$tmp/ne_ref_seen.txt"
    else
      echo "FAIL native eval $ne_grp $ne_file $ne_name: want exit 1 and $ne_want_ref, got exit $ne_ns: $(head -n 1 "$tmp/ne_n.err")"
      ne_g_mismatches=$((ne_g_mismatches + 1))
      ne_mismatches=$((ne_mismatches + 1))
      fail=$((fail + 1))
    fi
    return
  fi

  if [ "$ne_nc" = "NATIVE_REFUSE_KAN" ] || [ "$ne_nc" = "NATIVE_REFUSE_DEFER" ]; then
    echo "FAIL native eval $ne_grp $ne_file $ne_name: unlisted refusal $ne_nc (exit $ne_ns): $(head -n 1 "$tmp/ne_n.err")"
    ne_g_mismatches=$((ne_g_mismatches + 1))
    ne_mismatches=$((ne_mismatches + 1))
    fail=$((fail + 1))
    return
  fi

  ne_ok=0
  if [ "$ne_ec" = "EVAL_FUEL" ] || [ "$ne_ec" = "EVAL_DEPTH" ] || [ "$ne_nc" = "EVAL_FUEL" ] || [ "$ne_nc" = "EVAL_DEPTH" ]; then
    if [ "$ne_es" -eq "$ne_ns" ] && [ "$ne_ec" = "$ne_nc" ]; then
      ne_ok=1
    fi
  elif [ "$ne_es" -eq "$ne_ns" ] && cmp -s "$tmp/ne_e.out" "$tmp/ne_n.out"; then
    if [ "$ne_es" -eq 0 ] && [ ! -s "$tmp/ne_e.err" ] && [ ! -s "$tmp/ne_n.err" ]; then
      ne_ok=1
    elif [ "$ne_es" -ne 0 ] && [ "$ne_ec" = "$ne_nc" ]; then
      ne_ok=1
    fi
  fi

  if [ "$ne_ok" -eq 1 ]; then
    ne_g_parity=$((ne_g_parity + 1))
    ne_parity=$((ne_parity + 1))
    ne_mid=$(awk -F '|' -v f="$ne_file" -v n="$ne_name" '$2 == f && $3 == n { print $1; exit }' "$tmp/ne_seen_mods.txt")
    if [ -z "$ne_mid" ]; then
      ne_mod_seq=$((ne_mod_seq + 1))
      ne_mid=$ne_mod_seq
      echo "$ne_mid|$ne_file|$ne_name" >>"$tmp/ne_seen_mods.txt"
      echo "$ne_mid|$ne_kmode|$ne_file|$ne_name" >>"$tmp/ne_mods.txt"
      : >"$tmp/ne_calls_$ne_mid.txt"
    fi
    ne_cid=$(( $(wc -l <"$tmp/ne_calls_$ne_mid.txt" | tr -d ' ') + 1 ))
    cp "$tmp/ne_n.out" "$tmp/ne_want_${ne_mid}_${ne_cid}.out"
    ne_enc=""
    ne_ai=0
    for ne_arg in "$@"; do
      if [ "$ne_ai" -eq 0 ]; then
        ne_enc="$ne_arg"
      else
        ne_enc="${ne_enc}${ne_asep}${ne_arg}"
      fi
      ne_ai=$((ne_ai + 1))
    done
    printf '%s|%s|%s|%s|%s|%s\n' "$ne_cid" "$ne_kmode" "$ne_ns" "$ne_nc" "$#" "$ne_enc" >>"$tmp/ne_calls_$ne_mid.txt"
  else
    echo "FAIL native eval $ne_grp $ne_file $ne_name ($*): eval=($ne_es|$(head -n 1 "$tmp/ne_e.out")|$(head -n 1 "$tmp/ne_e.err")) native=($ne_ns|$(head -n 1 "$tmp/ne_n.out")|$(head -n 1 "$tmp/ne_n.err"))"
    ne_g_mismatches=$((ne_g_mismatches + 1))
    ne_mismatches=$((ne_mismatches + 1))
    fail=$((fail + 1))
  fi
}

# S6 U6 (Q-S6-7 (a)): native is valid for run and is its default engine.
status=0
build/langc --engine native run test/run/env.lang hello >"$tmp/nrun.out" 2>"$tmp/nrun.err" || status=$?
if [ "$status" -ne 0 ] || [ -s "$tmp/nrun.err" ] || ! cmp -s "$tmp/nrun.out" test/run/out/hello.txt; then
  echo "FAIL run --engine native: want exit 0 and test/run/out/hello.txt, got exit $status: $(head -n 1 "$tmp/nrun.err")"
  fail=$((fail + 1))
fi
status=0
build/langc --engine native check examples/entries.lang >/dev/null 2>&1 || status=$?
[ "$status" -eq 2 ] || { echo "FAIL check --engine native exit: want 2, got $status"; fail=$((fail + 1)); }

ne_g_checked=0; ne_g_parity=0; ne_g_kan=0; ne_g_defer=0; ne_g_mismatches=0
while IFS= read -r ne_row; do
  set -- ${ne_row%% => *}
  ne_ef=$1
  ne_en=$2
  shift 2
  if [ -n "$(kit examples/kit.txt "$ne_ef.lang")" ]; then ne_ek=kit; else ne_ek=guest; fi
  ne_check_row eval "$ne_ek" "examples/$ne_ef.lang" "$ne_en" "$@"
done <test/eval/expect.txt
echo "native eval (eval): $ne_g_checked checked, $ne_g_parity parity, $ne_g_kan kan, $ne_g_defer defer, $ne_g_mismatches mismatches"

ne_g_checked=0; ne_g_parity=0; ne_g_kan=0; ne_g_defer=0; ne_g_mismatches=0
ne_check_row u5 kit test/ir/closure.lang bad 3
ne_check_row u5 kit test/ir/kmap.lang got 3
ne_check_row u5 kit test/ir/b1-int.lang bad 3
ne_check_row u5 kit test/ir/b1-entry.lang bad -5
ne_check_row u5 kit test/ir/b2-map.lang bad 3
ne_check_row u5 kit test/ir/b3-text.lang bad 2
ne_check_row u5 kit test/ir/b4-pattern.lang bad 2
ne_check_row u5 kit test/ir/b5-json.lang bad 0
ne_check_row u5 kit test/ir/b10-crypto.lang bad 10
ne_check_row u5 kit test/ir/b10-base64.lang bad 1234
ne_check_row u5 kit test/ir/s5-u4-ops.lang bad 300
ne_check_row u5 kit test/ir/s5-u5-ops.lang bad 0
ne_check_row u5 kit test/ir/s5-u6-ops.lang bad 0
ne_check_row u5 kit test/ir/s5-u8-ops.lang bad 0
ne_check_row u5 kit test/run/time.lang isoIsOkMicros 0 1970-01-01T00:00:00Z
ne_check_row u5 kit test/run/limits.lang burnOn 1
ne_check_row u5 kit test/eval/b6-path.lang t_fspath_bounds
ne_check_row u5 kit test/run/fs.lang natSame 3 3
ne_check_row u5 kit test/eval/b7-cmdspec.lang t_cmdspec_valid
ne_check_row u5 kit test/run/peak/arena.lang burnOn 1
ne_check_row u5 kit test/eval/b11-http.lang t_httpreq_valid
ne_check_row u5 kit test/eval/b11-trust.lang natEqB 3 3
ne_check_row u5 kit test/eval/b11-trust-pem.lang natEqB 3 4
echo "native eval (u5): $ne_g_checked checked, $ne_g_parity parity, $ne_g_kan kan, $ne_g_defer defer, $ne_g_mismatches mismatches"

ne_g_checked=0; ne_g_parity=0; ne_g_kan=0; ne_g_defer=0; ne_g_mismatches=0
for ne_bf in test/eval/b*.lang; do
  [ -f "$ne_bf" ] || continue
  for ne_vn in $(rg -o '^def (t_[A-Za-z0-9_]+)\b' -r '$1' "$ne_bf"); do
    ne_check_row b guest "$ne_bf" "$ne_vn"
  done
done
echo "native eval (b): $ne_g_checked checked, $ne_g_parity parity, $ne_g_kan kan, $ne_g_defer defer, $ne_g_mismatches mismatches"

# S6 U8: b-group abi native parity (12 guest rows, D2).
ne_g_checked=0; ne_g_parity=0; ne_g_kan=0; ne_g_defer=0; ne_g_mismatches=0
ne_check_row abi guest test/eval/b1-int.lang entryAdd 18446744073709551615 1
ne_check_row abi guest test/eval/b1-int.lang entryAdd -17 -25
ne_check_row abi guest test/eval/b1-int.lang entryPos -5
ne_check_row abi guest test/eval/b1-int.lang entryPos 9
ne_check_row abi guest test/eval/b1-bool.lang entryFlip true
ne_check_row abi guest test/eval/b1-bool.lang entryFlip false
ne_check_row abi guest test/eval/b1-bool.lang entryFlip 1
ne_check_row abi guest test/eval/b1-bool.lang entryGreet true
ne_check_row abi guest test/eval/b1-bool.lang entryGreet 0
ne_check_row abi guest test/eval/b1-bool.lang entryEcho "hello world"
ne_check_row abi guest test/eval/b1-int.lang entryAdd notanint 1
ne_check_row abi guest test/eval/b1-bool.lang entryFlip 2
echo "native eval (abi): $ne_g_checked checked, $ne_g_parity parity, $ne_g_kan kan, $ne_g_defer defer, $ne_g_mismatches mismatches"

# S6 U8: spine native parity (10 kit rows at arg 4).
ne_g_checked=0; ne_g_parity=0; ne_g_kan=0; ne_g_defer=0; ne_g_mismatches=0
for ne_sn in foldOnes mapUp bindUp filterUp trapHead trapSum filterTrap bindTrap sizeSum sizeTrap; do
  ne_check_row spine kit test/ir/spine.lang "$ne_sn" 4
done
echo "native eval (spine): $ne_g_checked checked, $ne_g_parity parity, $ne_g_kan kan, $ne_g_defer defer, $ne_g_mismatches mismatches"

# S6 U8 (Q-S6-17, Q-S6-18, Q-S6-19): red-guard rows and bounded burnOn check (D1).
status=0
out=$(build/langc --kit check test/native/red-guards.lang 2>&1) || status=$?
if [ "$status:$out" != "0:ok" ]; then
  echo "FAIL check test/native/red-guards.lang: want ok, got exit $status: $out"
  fail=$((fail + 1))
fi
ne_g_checked=0; ne_g_parity=0; ne_g_kan=0; ne_g_defer=0; ne_g_mismatches=0
ne_check_row u8 kit test/native/red-guards.lang deepFold 2050
if [ "$ne_es" -ne 1 ] || [ "$ne_ns" -ne 1 ] || [ "$ne_ec" != "EVAL_DEPTH" ] || [ "$ne_nc" != "EVAL_DEPTH" ]; then
  echo "FAIL native eval u8 deepFold 2050 want: exit 1 EVAL_DEPTH, got eval=($ne_es|$ne_ec) native=($ne_ns|$ne_nc)"
  fail=$((fail + 1))
fi
ne_check_row u8 kit test/native/red-guards.lang fieldOrder 10
if [ "$ne_es" -ne 0 ] || [ "$ne_ns" -ne 0 ] || [ "$(cat "$tmp/ne_n.out")" != "5" ]; then
  echo "FAIL native eval u8 fieldOrder 10 want: exit 0 stdout 5, got eval=$ne_es native=$ne_ns out=$(head -n 1 "$tmp/ne_n.out")"
  fail=$((fail + 1))
fi
ne_check_row u8 kit test/native/red-guards.lang spin 15000000
if [ "$ne_es" -ne 1 ] || [ "$ne_ns" -ne 1 ] || [ "$ne_ec" != "EVAL_FUEL" ] || [ "$ne_nc" != "EVAL_FUEL" ]; then
  echo "FAIL native eval u8 spin 15000000 want: exit 1 EVAL_FUEL, got eval=($ne_es|$ne_ec) native=($ne_ns|$ne_nc)"
  fail=$((fail + 1))
fi
ne_alarm=20
ne_check_row u8 kit test/run/limits.lang burnOn 18446744073709551615
ne_alarm=""
if [ "$ne_es" -ne 1 ] || [ "$ne_ns" -ne 1 ] || [ "$ne_ns" -eq 142 ] || [ "$ne_ec" != "EVAL_FUEL" ] || [ "$ne_nc" != "EVAL_FUEL" ]; then
  echo "FAIL native eval u8 burnOn max want: exit 1 EVAL_FUEL (no alarm), got eval=($ne_es|$ne_ec) native=($ne_ns|$ne_nc)"
  fail=$((fail + 1))
fi
echo "native eval (u8): $ne_g_checked checked, $ne_g_parity parity, $ne_g_kan kan, $ne_g_defer defer, $ne_g_mismatches mismatches"

echo "native eval: $ne_checked checked, $ne_parity parity, $ne_kan kan, $ne_defer defer, $ne_mismatches mismatches"
[ "$ne_checked" -eq 452 ] || { echo "FAIL native eval count: want 452, got $ne_checked"; fail=$((fail + 1)); }

sort -u "$tmp/ne_ref_seen.txt" >"$tmp/ne_ref_seen.sorted"
sort -u test/native/refuse.txt >"$tmp/ne_ref_expect.sorted"
if ! cmp -s "$tmp/ne_ref_seen.sorted" "$tmp/ne_ref_expect.sorted"; then
  echo "FAIL native eval refuse.txt: stale or unmatched rows"
  fail=$((fail + 1))
fi

# S6 U5 ubtool check on `--engine native ir` for each distinct lowered module.
ne_ub_mods=0
ne_ub_bad=0
while IFS='|' read -r ne_mid ne_kmode ne_file ne_name; do
  ne_cfile="$tmp/ne_mod_$ne_mid.c"
  ne_irc=0
  if [ "$ne_kmode" = "kit" ]; then
    build/langc --kit --engine native ir "$ne_file" "$ne_name" >"$ne_cfile" 2>"$tmp/ne_ir.err" || ne_irc=$?
  else
    build/langc --engine native ir "$ne_file" "$ne_name" >"$ne_cfile" 2>"$tmp/ne_ir.err" || ne_irc=$?
  fi
  ne_ub_mods=$((ne_ub_mods + 1))
  if [ "$ne_irc" -ne 0 ] || [ ! -s "$ne_cfile" ]; then
    echo "FAIL native ir $ne_file $ne_name: exit $ne_irc: $(head -n 1 "$tmp/ne_ir.err")"
    ne_ub_bad=$((ne_ub_bad + 1))
    fail=$((fail + 1))
    continue
  fi
  ne_urc=0
  build/ubtool "$ne_cfile" >"$tmp/ne_ub.out" 2>&1 || ne_urc=$?
  if [ "$ne_urc" -ne 0 ] || [ -s "$tmp/ne_ub.out" ]; then
    echo "FAIL native ub $ne_file $ne_name: exit $ne_urc: $(head -n 1 "$tmp/ne_ub.out")"
    ne_ub_bad=$((ne_ub_bad + 1))
    fail=$((fail + 1))
  fi
done <"$tmp/ne_mods.txt"
echo "native ub: $ne_ub_mods modules, $ne_ub_bad violations"

# S6 U5 UBSan check on each distinct lowered module with test/nativeubsan.c.
ne_ubsan_mods=0
ne_ubsan_reports=0
ne_ub_flags="-std=c99 -fsanitize=undefined,integer -fno-sanitize=unsigned-integer-overflow,unsigned-shift-base -fno-sanitize-recover=all"
mkdir -p "$tmp/ne_ubobj"
ne_ub_objs=""
ne_ub_host_ok=1
for ne_src in src/front/base.c src/front/bigint.c src/front/crypto.c src/front/json.c src/front/script.c src/front/lexer.c src/front/parser.c src/front/front.c src/front/imports.c src/front/pattern_core.c src/front/pattern.c src/front/eval.c src/front/ops.c src/front/check.c src/front/gen_lower.c build/domain.c test/nativeubsan.c; do
  ne_obj="$tmp/ne_ubobj/$(basename "$ne_src" .c).o"
  if ! clang $ne_ub_flags -Isrc -Ivendor/bearssl/inc -c "$ne_src" -o "$ne_obj" 2>"$tmp/ne_ubh.err"; then
    echo "FAIL native ubsan host $ne_src: $(head -n 1 "$tmp/ne_ubh.err")"
    ne_ub_host_ok=0
    ne_ubsan_reports=$((ne_ubsan_reports + 1))
    fail=$((fail + 1))
    break
  fi
  ne_ub_objs="$ne_ub_objs $ne_obj"
done
if [ "$ne_ub_host_ok" -eq 1 ]; then
  while IFS='|' read -r ne_mid ne_kmode ne_file ne_name; do
    ne_cfile="$tmp/ne_mod_$ne_mid.c"
    [ -s "$ne_cfile" ] || continue
    if ! clang $ne_ub_flags "$ne_cfile" $ne_ub_objs build/bearssl-cc/libbearssl.a -o "$tmp/ne_ub.bin" 2>"$tmp/ne_ubc.err"; then
      echo "FAIL native ubsan build $ne_file $ne_name: $(head -n 1 "$tmp/ne_ubc.err")"
      ne_ubsan_reports=$((ne_ubsan_reports + 1))
      fail=$((fail + 1))
      continue
    fi
    ne_ubsan_mods=$((ne_ubsan_mods + 1))
    while IFS='|' read -r ne_cid ne_ck ne_wrc ne_wcode ne_argc ne_cargs; do
      ne_urc=0
      set -f
      if [ "$ne_argc" -eq 0 ]; then
        set --
      else
        ne_old_ifs=$IFS
        IFS=$ne_asep
        set -- $ne_cargs
        IFS=$ne_old_ifs
      fi
      set +f
      if [ "$ne_ck" = "kit" ]; then
        "$tmp/ne_ub.bin" --kit "$ne_file" "$ne_name" "$@" >"$tmp/ne_ub.out" 2>"$tmp/ne_ub.err" || ne_urc=$?
      else
        "$tmp/ne_ub.bin" "$ne_file" "$ne_name" "$@" >"$tmp/ne_ub.out" 2>"$tmp/ne_ub.err" || ne_urc=$?
      fi
      if rg -q 'runtime error|UndefinedBehaviorSanitizer' "$tmp/ne_ub.err"; then
        echo "FAIL native ubsan runtime $ne_file $ne_name ($*): $(head -n 1 "$tmp/ne_ub.err")"
        ne_ubsan_reports=$((ne_ubsan_reports + 1))
        fail=$((fail + 1))
      elif [ "$ne_urc" -eq 0 ] && [ -s "$tmp/ne_ub.err" ]; then
        echo "FAIL native ubsan stderr $ne_file $ne_name ($*): $(head -n 1 "$tmp/ne_ub.err")"
        ne_ubsan_reports=$((ne_ubsan_reports + 1))
        fail=$((fail + 1))
      elif [ "$ne_urc" -ne "$ne_wrc" ] || ! cmp -s "$tmp/ne_ub.out" "$tmp/ne_want_${ne_mid}_${ne_cid}.out"; then
        echo "FAIL native ubsan parity $ne_file $ne_name ($*): want exit $ne_wrc, got exit $ne_urc ($(head -n 1 "$tmp/ne_ub.err"))"
        ne_ubsan_reports=$((ne_ubsan_reports + 1))
        fail=$((fail + 1))
      elif [ "$ne_urc" -ne 0 ] && [ -n "$ne_wcode" ] && [ "$(ne_err_code "$tmp/ne_ub.err")" != "$ne_wcode" ]; then
        echo "FAIL native ubsan code $ne_file $ne_name ($*): want $ne_wcode, got $(head -n 1 "$tmp/ne_ub.err")"
        ne_ubsan_reports=$((ne_ubsan_reports + 1))
        fail=$((fail + 1))
      fi
    done <"$tmp/ne_calls_$ne_mid.txt"
  done <"$tmp/ne_mods.txt"
fi
echo "native ubsan: $ne_ubsan_mods modules, $ne_ubsan_reports reports"

# The target (S6 U3): `langc build examples/functions.lang -o OUT` must exit 0
# and write a native executable whose driver answers stdin calls.
builds=0
status=0
build/langc $(kit examples/kit.txt functions.lang) build examples/functions.lang -o "$tmp/functions.native" 2>"$tmp/err" || status=$?
builds=$((builds + 1))
if [ "$status" -ne 0 ] || ! [ -x "$tmp/functions.native" ]; then
  echo "FAIL build functions: want exit 0 and an executable, got exit $status: $(head -n 1 "$tmp/err")"
  fail=$((fail + 1))
else
  got=$(printf 'id 7\nthree\n' | "$tmp/functions.native" 2>"$tmp/err") || status=$?
  want=$(printf '7\n3')
  if [ "$status" -ne 0 ] || [ "$got" != "$want" ]; then
    echo "FAIL run functions: want 7/3, got exit $status: $got"
    fail=$((fail + 1))
  fi
fi
echo "builds: $builds checked"

# The IR: each example lowers, with one func line for each line of
# `langc abi`. functions.lang must retain at least one entry.
irs=0
for f in examples/*.lang; do
  status=0
  build/langc $(kit examples/kit.txt "${f#examples/}") ir "$f" >"$tmp/ir.txt" 2>"$tmp/ir.err" || status=$?
  irs=$((irs + 1))
  funcs=$(rg -c '^func ' "$tmp/ir.txt" || echo 0)
  entries=$(build/langc $(kit examples/kit.txt "${f#examples/}") abi "$f" | rg -c '.' || echo 0)
  [ "$status" -eq 0 ] && [ "$funcs" -eq "$entries" ] || { echo "FAIL ir $f: exit $status, $funcs funcs for $entries entries: $(head -n 1 "$tmp/ir.err")"; fail=$((fail + 1)); }
  if [ "$f" = examples/functions.lang ] && [ "$funcs" -eq 0 ]; then
    echo "FAIL ir functions: no entries"
    fail=$((fail + 1))
  fi
done
echo "ir: $irs lowered"

# The IR refusals (S3): `langc --kit check` must accept each file, and
# `langc --kit ir` must exit 1 and print `langc: ` and the given text first.
# closure.lang gives a function value at run time (REFUSE_RUNTIME_CLOSURE).
# kmap.lang uses a KMap operation at run time (a refuse() arm of lower.c).
# tree.lang folds a tree that exists only at run time (REFUSE_RUNTIME_TREE).
# spine.lang walks lists that exist only at run time, so its heap use has no
# static bound (S3).
irrefusals=0
ir_refused() {
  case "$1" in
    */*) irp="$1" ;;
    *) irp="test/ir/$1" ;;
  esac
  status=0
  build/langc --kit check "$irp" > /dev/null 2>&1 || status=$?
  [ "$status" -eq 0 ] || { echo "FAIL $1: check exit $status"; fail=$((fail + 1)); }
  status=0
  first=$(build/langc --kit ir "$irp" 2>&1 > /dev/null) || status=$?
  case "$status:$first" in
    "1:langc: $2"*) ;;
    *) echo "FAIL $1: want exit 1 and $2, got exit $status: $first"; fail=$((fail + 1)) ;;
  esac
  irrefusals=$((irrefusals + 1))
}
ir_refused closure.lang "REFUSE_RUNTIME_CLOSURE: bad: "
ir_refused kmap.lang "REFUSE_LOWER: got: the IR back end does not lower an elim, KMap"
ir_refused tree.lang "REFUSE_RUNTIME_TREE: tips: "
ir_refused spine.lang "REFUSE_LOWER: trapHead: heap use has no static bound"
ir_refused lazy.lang "REFUSE_LOWER: lazy: heap use has no static bound"
ir_refused hop.lang "REFUSE_LOWER: hopDepth: a recursive fold over a block of families"
ir_refused wtype-closure.lang "REFUSE_RUNTIME_CLOSURE: bad: a fold over the function-field family WTree"
ir_refused wtype-fold.lang "REFUSE_RUNTIME_CLOSURE: bad: a fold over the function-field family WTree"
ir_refused wtype-ctor.lang "REFUSE_RUNTIME_CLOSURE: bad: a function value must exist at run time"
ir_refused wtype-proj.lang "REFUSE_RUNTIME_CLOSURE: bad: a function value must exist at run time"
ir_refused b1-int.lang "REFUSE_LOWER: bad: the IR back end does not lower an S4 base operation"
ir_refused b1-entry.lang "REFUSE_LOWER: bad: the IR back end does not lower an Int, Bool or Text entry"
ir_refused b2-map.lang "REFUSE_LOWER: bad: the IR back end does not lower an S4 base operation"
ir_refused b3-text.lang "REFUSE_LOWER: bad: the IR back end does not lower an S4 base operation"
ir_refused b4-pattern.lang "REFUSE_LOWER: bad: the IR back end does not lower an S4 base operation"
ir_refused b5-json.lang "REFUSE_LOWER: bad: the IR back end does not lower an S4 base operation"
ir_refused b10-crypto.lang "REFUSE_LOWER: bad: the IR back end does not lower an S4 base operation"
ir_refused b10-base64.lang "REFUSE_LOWER: bad: the IR back end does not lower an S4 base operation"
ir_refused s5-u4-ops.lang "REFUSE_LOWER: bad: the IR back end does not lower an S5 base operation"
ir_refused s5-u4-script.lang "REFUSE_RUNTIME_CLOSURE: bad: a fold over the function-field family Script"
ir_refused test/run/env.lang "REFUSE_RUNTIME_CLOSURE: hello: a function value must exist at run time"
ir_refused test/run/time.lang "REFUSE_LOWER: isoIsOkMicros: the IR back end does not lower an Int, Bool or Text entry"
ir_refused test/run/law.lang "REFUSE_RUNTIME_CLOSURE: lawLeftA: a function value must exist at run time"
ir_refused test/run/limits.lang "REFUSE_LOWER: burnOn: the IR back end does not lower an Int, Bool or Text entry"
ir_refused test/db/s5-u4.lang "REFUSE_RUNTIME_CLOSURE: dbScriptEntry: a function value must exist at run time"
ir_refused s5-u5-ops.lang "REFUSE_LOWER: bad: the IR back end does not lower an S5 base operation"
ir_refused test/db/s5-u5.lang "REFUSE_RUNTIME_CLOSURE: dbFsEntry: a function value must exist at run time"
ir_refused test/eval/b6-path.lang "REFUSE_LOWER: t_fspath_bounds: the IR back end does not lower an Int, Bool or Text entry"
ir_refused test/run/fs.lang "REFUSE_LOWER: natSame: the IR back end does not lower an Int, Bool or Text entry"
ir_refused test/eval/b7-cmdspec.lang "REFUSE_LOWER: t_cmdspec_valid: the IR back end does not lower an Int, Bool or Text entry"
ir_refused test/run/proc.lang "REFUSE_RUNTIME_CLOSURE: procExit3: a function value must exist at run time"
ir_refused s5-u6-ops.lang "REFUSE_LOWER: bad: the IR back end does not lower an S5 base operation"
ir_refused test/db/s5-u6.lang "REFUSE_RUNTIME_CLOSURE: dbProcEntry: a function value must exist at run time"
ir_refused test/db/s5-u7.lang "REFUSE_RUNTIME_CLOSURE: dbStdinEntry: a function value must exist at run time"
ir_refused test/run/stdin.lang "REFUSE_RUNTIME_CLOSURE: readStdinOver: a function value must exist at run time"
ir_refused test/run/signal.lang "REFUSE_RUNTIME_CLOSURE: sigIntHandler: a function value must exist at run time"
ir_refused test/run/peak/empty.lang "REFUSE_RUNTIME_CLOSURE: peakEmpty: a function value must exist at run time"
ir_refused test/run/peak/reserve.lang "REFUSE_RUNTIME_CLOSURE: peakReserve: a function value must exist at run time"
ir_refused test/run/peak/over.lang "REFUSE_RUNTIME_CLOSURE: peakOver: a function value must exist at run time"
ir_refused test/run/peak/full.lang "REFUSE_RUNTIME_CLOSURE: peakFull: a function value must exist at run time"
ir_refused test/run/peak/arena.lang "REFUSE_LOWER: burnOn: the IR back end does not lower an Int, Bool or Text entry"
ir_refused test/eval/b11-http.lang "REFUSE_LOWER: t_httpreq_valid: the IR back end does not lower an Int, Bool or Text entry"
ir_refused test/eval/b11-trust.lang "REFUSE_LOWER: natEqB: the IR back end does not lower an Int, Bool or Text entry"
ir_refused test/eval/b11-trust-pem.lang "REFUSE_LOWER: natEqB: the IR back end does not lower an Int, Bool or Text entry"
ir_refused s5-u8-ops.lang "REFUSE_LOWER: bad: the IR back end does not lower an S5 base operation"
ir_refused test/db/s5-u8.lang "REFUSE_RUNTIME_CLOSURE: dbHttpEntry: a function value must exist at run time"
ir_refused test/run/http.lang "REFUSE_RUNTIME_CLOSURE: httpDnsFail: a function value must exist at run time"
ir_refused test/run/trust.lang "REFUSE_RUNTIME_CLOSURE: trustFileMissing: a function value must exist at run time"
status=0
first=$(build/langc --kit build test/ir/wtype-closure.lang -o "$tmp/wtype-closure.native" 2>&1) || status=$?
case "$status:$first" in
  "1:langc: REFUSE_RUNTIME_CLOSURE: bad: a fold over the function-field family WTree"*) ;;
  *) echo "FAIL build wtype-closure.lang: want exit 1 and REFUSE_RUNTIME_CLOSURE, got exit $status: $first"; fail=$((fail + 1)) ;;
esac
echo "ir refusals: $irrefusals checked"

# The IR lowerings (S3): `langc
# --kit check` must accept each file and `langc --kit ir` must exit 0. The
# IR text of natops.lang and of block.lang (S3) must be
# test/ir/natops.ir and test/ir/block.ir (golden files: a change of the
# lowering changes the text).
irlowered=0
ir_lowered() {
  status=0
  build/langc --kit check "test/ir/$1" > /dev/null 2>&1 || status=$?
  [ "$status" -eq 0 ] || { echo "FAIL $1: check exit $status"; fail=$((fail + 1)); }
  status=0
  build/langc --kit ir "test/ir/$1" >"$tmp/$1.ir" 2>"$tmp/ir.err" || status=$?
  [ "$status" -eq 0 ] || { echo "FAIL $1: want ir exit 0, got exit $status: $(head -n 1 "$tmp/ir.err")"; fail=$((fail + 1)); }
  irlowered=$((irlowered + 1))
}
ir_lowered natops.lang
cmp -s "$tmp/natops.lang.ir" test/ir/natops.ir || { echo "FAIL natops.lang: the IR text is not test/ir/natops.ir"; fail=$((fail + 1)); }
ir_lowered block.lang
cmp -s "$tmp/block.lang.ir" test/ir/block.ir || { echo "FAIL block.lang: the IR text is not test/ir/block.ir"; fail=$((fail + 1)); }
echo "ir lowerings: $irlowered lowered"

# The C99 and native writer (S6 U3): build and UB-scan the 4 build modules
# (natops, block, functions, state-no-history). natops allocates a pair block,
# so its emitted C must declare the static heap array nl_heap. ubmods counts
# both these 4 build files and the 37 grid files below (total 41).
ubmods=0
check_build_c99() {
  cb_flag="$1"
  cb_file="$2"
  cb_tag="$3"
  status=0
  build/langc $cb_flag build "$cb_file" -o "$tmp/build-$cb_tag.native" 2>"$tmp/err" || status=$?
  if [ "$status" -ne 0 ] || ! [ -x "$tmp/build-$cb_tag.native" ]; then
    echo "FAIL build native $cb_tag: want exit 0 and an executable, got exit $status: $(head -n 1 "$tmp/err")"
    fail=$((fail + 1))
  fi
  status=0
  build/langc $cb_flag build "$cb_file" -o "$tmp/build-$cb_tag.c" --c99 2>"$tmp/err" || status=$?
  if [ "$status" -ne 0 ]; then
    echo "FAIL build c99 $cb_tag: want exit 0, got exit $status: $(head -n 1 "$tmp/err")"
    fail=$((fail + 1))
    return
  fi
  ubmods=$((ubmods + 1))
  status=0
  got=$(build/ubtool "$tmp/build-$cb_tag.c" 2>&1) || status=$?
  if [ "$status" -ne 0 ] || [ -n "$got" ]; then
    echo "FAIL ub $cb_tag.c: want exit 0 and no output, got exit $status: $got"
    fail=$((fail + 1))
  fi
}
check_build_c99 "--kit" test/ir/natops.lang natops
check_build_c99 "--kit" test/ir/block.lang block
check_build_c99 "$(kit examples/kit.txt functions.lang)" examples/functions.lang functions
check_build_c99 "$(kit examples/kit.txt state-no-history.lang)" examples/state-no-history.lang state-no-history
if ! rg -q '^static uint64_t nl_heap\[' "$tmp/build-natops.c"; then
  echo "FAIL build-natops.c: missing static nl_heap array"
  fail=$((fail + 1))
fi
# The UB scanner bad rows (S6 U3, Q-S6-8 (a)): each line of
# test/ub/bad/expect.txt is `NAME MESSAGE`. build/ubtool must exit 1 and print
# the one line `ubtool: test/ub/bad/NAME.c: MESSAGE`.
ubbad=0
while read -r name msg; do
  ubbad=$((ubbad + 1))
  status=0
  got=$(build/ubtool "test/ub/bad/$name.c" 2>&1) || status=$?
  [ "$status" -eq 1 ] && [ "$got" = "ubtool: test/ub/bad/$name.c: $msg" ] ||
    { echo "FAIL ub bad $name: want exit 1 and $msg, got exit $status: $got"; fail=$((fail + 1)); }
done <test/ub/bad/expect.txt
echo "ub bad rows: $ubbad checked"
# The kit evals of test/ir/spine.lang at 4. Each line is `NAME VALUE`.
spineevals=0
while read -r name want; do
  got=$(build/langc --kit eval test/ir/spine.lang "$name" 4 2>&1) || got="exit $?: $got"
  spineevals=$((spineevals + 1))
  [ "$got" = "$want" ] || { echo "FAIL spine $name 4: want $want, got $got"; fail=$((fail + 1)); }
done <<'EOF'
foldOnes 8
mapUp 20
bindUp 50
filterUp 3
trapHead 1
trapSum 3
filterTrap 7
bindTrap 1
sizeSum 20
sizeTrap 4
EOF
echo "spine evals: $spineevals checked"

# The native target, UB scan, UBSan column, and in-memory libtcc smoke (S6 U3):
# each grid file emits C99 (checked by build/ubtool), builds a native exe via
# libtcc and a UBSan exe via clang, and runs all test/grid.awk cases against
# `langc eval`. A file in test/ir/ takes --kit.
natives=0
ubsanmods=0
ubsanreports=0
cases=0
mismatches=0
irruns=0
irrun_mismatches=0
start_files=0
: >"$tmp/start_us.txt"
difkit() {
  case "$1" in
    test/ir/*) echo --kit ;;
    *) kit examples/kit.txt "$(basename "$1")" ;;
  esac
}
for f in examples/*.lang test/ir/natops.lang test/ir/block.lang test/ir/proof-trap.lang; do
  grid_base=$(basename "$f" .lang)
  cfile="$tmp/$grid_base.c"
  nbin="$tmp/$grid_base.native"
  ubin="$tmp/$grid_base.ubsan"
  if ! build/langc $(difkit "$f") build "$f" -o "$cfile" --c99 2>"$tmp/c.err"; then
    echo "FAIL c99 emit $f: $(head -n 1 "$tmp/c.err")"
    fail=$((fail + 1))
    continue
  fi
  ubmods=$((ubmods + 1))
  ub_rc=0
  ub_out=$(build/ubtool "$cfile" 2>&1) || ub_rc=$?
  if [ "$ub_rc" -ne 0 ] || [ -n "$ub_out" ]; then
    echo "FAIL ub $f: want exit 0 and no output, got exit $ub_rc: $ub_out"
    fail=$((fail + 1))
    continue
  fi
  if ! build/langc $(difkit "$f") build "$f" -o "$nbin" 2>"$tmp/n.err"; then
    echo "FAIL native build $f: $(head -n 1 "$tmp/n.err")"
    fail=$((fail + 1))
    continue
  fi
  natives=$((natives + 1))
  if ! clang -std=c99 -fsanitize=undefined,integer -fno-sanitize=unsigned-integer-overflow,unsigned-shift-base -fno-sanitize-recover=all "$cfile" -o "$ubin" 2>"$tmp/ub.err"; then
    echo "FAIL ubsan build $f: $(head -n 1 "$tmp/ub.err")"
    fail=$((fail + 1))
    continue
  fi
  ubsanmods=$((ubsanmods + 1))
  if ! build/langc $(difkit "$f") ir "$f" >"$tmp/grid.ir" 2>"$tmp/ir.err"; then
    echo "FAIL differential IR $f: $(head -n 1 "$tmp/ir.err")"
    fail=$((fail + 1))
    continue
  fi
  awk -f test/grid.awk "$tmp/grid.ir" >"$tmp/cases.txt"
  : >"$tmp/want.txt"
  while read -r call; do
    status=0
    want=$(build/langc $(difkit "$f") eval "$f" $call 2>/dev/null) || status=$?
    [ "$status" -eq 0 ] || want="eval-exit-$status"
    echo "$want" >>"$tmp/want.txt"
  done <"$tmp/cases.txt"
  if ! "$nbin" <"$tmp/cases.txt" >"$tmp/got.txt" 2>"$tmp/n.err"; then
    echo "FAIL native run $f: $(head -n 1 "$tmp/n.err")"
    fail=$((fail + 1))
    continue
  fi
  cases=$((cases + $(rg -c '.' "$tmp/cases.txt" || echo 0)))
  paste -d '|' "$tmp/cases.txt" "$tmp/want.txt" "$tmp/got.txt" |
    awk -F '|' '$2 != $3' >"$tmp/bad.txt"
  bad=$(rg -c '.' "$tmp/bad.txt" || echo 0)
  mismatches=$((mismatches + bad))
  [ "$bad" -eq 0 ] || { echo "FAIL differential native $f: $bad mismatches, first $(head -n 1 "$tmp/bad.txt")"; fail=$((fail + 1)); }
  if ! "$ubin" <"$tmp/cases.txt" >"$tmp/got.ubsan" 2>"$tmp/ub.err" || [ -s "$tmp/ub.err" ]; then
    ubsanreports=$((ubsanreports + 1))
    echo "FAIL ubsan run $f: $(head -n 1 "$tmp/ub.err")"
    fail=$((fail + 1))
  elif ! cmp -s "$tmp/want.txt" "$tmp/got.ubsan"; then
    paste -d '|' "$tmp/cases.txt" "$tmp/want.txt" "$tmp/got.ubsan" |
      awk -F '|' '$2 != $3' >"$tmp/bad.ubsan"
    bad_u=$(rg -c '.' "$tmp/bad.ubsan" || echo 0)
    mismatches=$((mismatches + bad_u))
    echo "FAIL differential ubsan $f: $bad_u mismatches, first $(head -n 1 "$tmp/bad.ubsan")"
    fail=$((fail + 1))
  fi
  if [ -s "$tmp/cases.txt" ]; then
    call1=$(head -n 1 "$tmp/cases.txt")
    want1=$(head -n 1 "$tmp/want.txt")
    status=0
    got1=$(build/langc $(difkit "$f") irrun "$f" $call1 2>&1) || status=$?
    irruns=$((irruns + 1))
    if [ "$status" -ne 0 ] || [ "$got1" != "$want1" ]; then
      irrun_mismatches=$((irrun_mismatches + 1))
      echo "FAIL irrun $f ($call1): want $want1, got exit $status: $got1"
      fail=$((fail + 1))
    fi
  fi
  status=0
  tline=$(build/langc $(difkit "$f") irrun "$f" --time 3 2>"$tmp/t.err") || status=$?
  case "$status:$tline" in
    "0:start_us "*)
      echo "${tline#start_us }" >>"$tmp/start_us.txt"
      start_files=$((start_files + 1))
      ;;
    *)
      echo "FAIL irrun --time $f: exit $status, $tline $(head -n 1 "$tmp/t.err")"
      fail=$((fail + 1))
      ;;
  esac
done
# Extra in-memory libtcc smoke entries covering allocation, division and Refused.
for pair in "test/ir/natops.lang|addOr 3 4|7" "test/ir/natops.lang|divBy 10 3|3" "test/ir/natops.lang|pickSecond 7 9|7" "test/ir/natops.lang|flagPick 2 4 9|Refused"; do
  sf=${pair%%|*}
  srest=${pair#*|}
  scall=${srest%%|*}
  swant=${srest#*|}
  status=0
  sgot=$(build/langc --kit irrun "$sf" $scall 2>&1) || status=$?
  irruns=$((irruns + 1))
  if [ "$status" -ne 0 ] || [ "$sgot" != "$swant" ]; then
    irrun_mismatches=$((irrun_mismatches + 1))
    echo "FAIL irrun extra $sf ($scall): want $swant, got exit $status: $sgot"
    fail=$((fail + 1))
  fi
done
start_med=$(sort -n "$tmp/start_us.txt" | awk '{ a[NR] = $1 } END { if (NR == 0) print 0; else if (NR % 2 == 1) print a[(NR + 1) / 2]; else print int((a[NR / 2] + a[NR / 2 + 1]) / 2) }')
echo "native: $natives built"
echo "ub modules: $ubmods checked"
echo "ubsan: $ubsanmods modules, $ubsanreports reports"
echo "differential: $cases cases, $mismatches mismatches"
echo "irrun smoke: $irruns checked, $irrun_mismatches mismatches"
echo "irrun start: $start_files files, median $start_med us"
# T-5 (Q-S2-9 (b), Q-S2-11): a Flag argument of 2 or more is a typed Refused
# result. The entry returns the status 1 and the value 0, and each native
# path prints Refused, as `langc eval` does.
for t5bin in "$tmp/entries.native" "$tmp/entries.ubsan"; do
  status=0
  got=$(printf 'pick 2 4 9\n' | "$t5bin" 2>&1) || status=$?
  [ "$status" -eq 0 ] && [ "$got" = "Refused" ] || { echo "FAIL $t5bin pick 2 4 9: want exit 0 and Refused, got exit $status: $got"; fail=$((fail + 1)); }
done
status=0
got=$(build/langc --kit irrun examples/entries.lang pick 2 4 9 2>&1) || status=$?
[ "$status" -eq 0 ] && [ "$got" = "Refused" ] || { echo "FAIL irrun pick 2 4 9: want exit 0 and Refused, got exit $status: $got"; fail=$((fail + 1)); }
# irrun usage checks: unknown entry, wrong arity, bad u64, bad --time exit 2.
for badcall in "noSuchEntry" "addOr 3" "addOr 3 nope" "--time 0" "--time 32"; do
  status=0
  build/langc --kit irrun test/ir/natops.lang $badcall 2>/dev/null || status=$?
  [ "$status" -eq 2 ] || { echo "FAIL irrun usage ($badcall): want exit 2, got $status"; fail=$((fail + 1)); }
done

status=0
build/langc 2>/dev/null || status=$?
[ "$status" -eq 2 ] || { echo "FAIL usage: want exit 2, got $status"; fail=$((fail + 1)); }
status=0
build/langc --kit 2>/dev/null || status=$?
[ "$status" -eq 2 ] || { echo "FAIL usage --kit: want exit 2, got $status"; fail=$((fail + 1)); }
status=0
build/langc check "$tmp/missing.lang" 2>/dev/null || status=$?
[ "$status" -eq 2 ] || { echo "FAIL missing file: want exit 2, got $status"; fail=$((fail + 1)); }

# S1 SQLite probe: TinyCC builds SQLite 3.54.1 and the schema draft keeps one
# defs row in errand.db; a missing parent directory fails with exit 1.
status=0
got=$(build/probe/sqlite-probe "$tmp/errand.db" 2>&1) || status=$?
case "$status:$got" in
  "0:PROBE OK sqlite 3.54.1 tables 5 defs 1 foreign_keys 0") echo "sqlite: $got" ;;
  *) echo "FAIL sqlite-probe: exit $status, $got"; fail=$((fail + 1)) ;;
esac
status=0
got=$(build/probe/sqlite-probe "$tmp/missing/errand.db" 2>&1) || status=$?
case "$status:$got" in
  "1:PROBE FAIL "*) ;;
  *) echo "FAIL sqlite-probe neg: exit $status, $got"; fail=$((fail + 1)) ;;
esac

# S1 libtcc probe: compile C in memory, bind a host symbol, relocate and call.
status=0
got=$(build/probe/libtcc-probe 2>&1) || status=$?
case "$status:$got" in
  "0:PROBE OK libtcc result 42 control refused") echo "libtcc: $got" ;;
  *) echo "FAIL libtcc-probe: exit $status, $got"; fail=$((fail + 1)) ;;
esac

# S1 hash probe (Q-S1-4 (c)): Poseidon2 over BN254 Fr HorizenLabs KAT.
status=0
got=$(build/probe/hash-probe 2>&1) || status=$?
case "$status:$got" in
  "0:PROBE OK poseidon2-bn254 kat3 0bb61d24daca55eebcb1929a82650f328134334da98ea4f847f760054f4a3033 sponge "*) echo "hash: $got" ;;
  *) echo "FAIL hash-probe: exit $status, $got"; fail=$((fail + 1)) ;;
esac

# S5 U2 TLS probe (Q-S5-1 (a), Q-S5-5 (a), Q-S5-7 (a)): TinyCC builds BearSSL 0.6
# (portable C subset) and runs in-memory and loopback handshakes plus 2 controls;
# flipping 1 byte of the test CA must fail with exit 1.
status=0
got=$(build/probe/tls-probe probe/tls-ca.crt.txt 2>&1) || status=$?
case "$status:$got" in
  "0:PROBE OK tls bearssl-0.6 mem ok loopback ok ctrl-ta 62 ctrl-host 56") echo "tls: $got" ;;
  *) echo "FAIL tls-probe: exit $status, $got"; fail=$((fail + 1)) ;;
esac
awk '{ if (NR == 5) { sub(/ABB6mtbw/, "ABB7mtbw") } print }' probe/tls-ca.crt.txt > "$tmp/bad-ca.crt.txt"
! cmp -s probe/tls-ca.crt.txt "$tmp/bad-ca.crt.txt" || { echo "FAIL tls-probe neg: ca unchanged"; fail=$((fail + 1)); }
status=0
got=$(build/probe/tls-probe "$tmp/bad-ca.crt.txt" 2>&1) || status=$?
case "$status:$got" in
  "1:PROBE FAIL "*) ;;
  *) echo "FAIL tls-probe neg: exit $status, $got"; fail=$((fail + 1)) ;;
esac

# The codebase database of S3 U2: build/dbtool (test/dbtool.c, src/db/).
# Row (1): the Poseidon2 permutation (BN254, width 3) of (0, 1, 2) equals the
# reference vector of
# https://raw.githubusercontent.com/HorizenLabs/poseidon2/main/plain_implementations/src/poseidon2/poseidon2.rs
dbrows=1
got=$(build/dbtool kat 2>&1) || got="exit $?: $got"
[ "$got" = "0bb61d24daca55eebcb1929a82650f328134334da98ea4f847f760054f4a3033
303b6f7c86d043bfcbcc80214f26a30277a15d3f74ca654992defe7ff8d03570
1ed25194542b12eef8617361c3ba7c52e660b145994427cc86296242cf766ec8" ] ||
  { echo "FAIL dbtool kat: got $got"; fail=$((fail + 1)); }
# Rows (2) and (3): build/dbtool hash prints one line for each definition
# (term hash, type hash, name). test/db/renamed.lang is test/db/base.lang with
# other binder names and comments: the same 3 lines. test/db/changed.lang
# changes one symbol of the last definition: lines 1 and 2 and the type hash
# and name of line 3 stay, the term hash of line 3 changes.
dbline() {
  printf '%s\n' "$1" | awk -v want="$2" 'NR <= 2 && want == "head" { print }
    NR == 3 && want == "term" { print $1 } NR == 3 && want == "rest" { print $2, $3 }'
}
hbase=$(build/dbtool hash test/db/base.lang 2>&1) || hbase="exit $?: $hbase"
hrenamed=$(build/dbtool hash test/db/renamed.lang 2>&1) || hrenamed="exit $?: $hrenamed"
hchanged=$(build/dbtool hash test/db/changed.lang 2>&1) || hchanged="exit $?: $hchanged"
dbrows=$((dbrows + 1))
[ "$(printf '%s\n' "$hbase" | rg -c '^[0-9a-f]{64} [0-9a-f]{64} [A-Za-z]+$')" = 3 ] && [ "$hbase" = "$hrenamed" ] ||
  { echo "FAIL dbtool hash renamed: want 3 equal lines, got $hbase / $hrenamed"; fail=$((fail + 1)); }
dbrows=$((dbrows + 1))
[ "$(dbline "$hbase" head)" = "$(dbline "$hchanged" head)" ] &&
  [ "$(dbline "$hbase" rest)" = "$(dbline "$hchanged" rest)" ] &&
  [ -n "$(dbline "$hchanged" term)" ] && [ "$(dbline "$hbase" term)" != "$(dbline "$hchanged" term)" ] ||
  { echo "FAIL dbtool hash changed: want only the term hash of line 3 changed, got $hchanged"; fail=$((fail + 1)); }
# Row (4): db_open sets foreign_keys 1, and an insert of a ref to a missing
# hash fails (ruling Q-S3-2).
dbrows=$((dbrows + 1))
got=$(build/dbtool fk "$tmp/u2.db" 2>&1) || got="exit $?: $got"
[ "$got" = "foreign_keys 1
fk refused" ] || { echo "FAIL dbtool fk: got $got"; fail=$((fail + 1)); }
# Row (5): langc export, then add of the export into a fresh db, gives the
# same sorted hash list and the same names rows (the S3 row test). The
# sqlite3 CLI reads both dbs; no sqlite3 CLI is a FAIL. test/db/base.lang
# gives 6 defs (3 terms, 3 types) and 3 names: 9 lines.
dbrows=$((dbrows + 1))
mkdir -p "$tmp/e5dir"
e5list() {
  sqlite3 "$1" "SELECT hex(hash) FROM defs ORDER BY 1; SELECT namespace, name, hex(hash) FROM names ORDER BY 1, 2" 2>&1
}
{ command -v sqlite3 > /dev/null 2>&1 &&
  build/langc --db "$tmp/e5a.db" add test/db/base.lang > "$tmp/e5.out" 2>&1 &&
  build/langc --db "$tmp/e5a.db" export "$tmp/e5dir" >> "$tmp/e5.out" 2>&1 &&
  build/langc --db "$tmp/e5b.db" add "$tmp/e5dir/program.lang" >> "$tmp/e5.out" 2>&1 &&
  [ "$(e5list "$tmp/e5a.db" | wc -l | tr -d ' ')" = 9 ] &&
  [ "$(e5list "$tmp/e5a.db")" = "$(e5list "$tmp/e5b.db")" ]; } ||
  { echo "FAIL langc export round trip: $(head -4 "$tmp/e5.out" | tr '\n' ' ')"; fail=$((fail + 1)); }
# An output path that aliases the database must leave its bytes intact.
dbrows=$((dbrows + 1))
mkdir -p "$tmp/e5alias"
e5rc=0
{ ln "$tmp/e5a.db" "$tmp/e5alias/program.lang" &&
  cp "$tmp/e5a.db" "$tmp/e5before.db" &&
  { build/langc --db "$tmp/e5a.db" export "$tmp/e5alias" > "$tmp/e5alias.out" 2>&1 || e5rc=$?; } &&
  [ "$e5rc" = 1 ] && cmp -s "$tmp/e5a.db" "$tmp/e5before.db"; } ||
  { echo "FAIL langc export database alias: exit $e5rc"; fail=$((fail + 1)); }
# Rows (6) to (8b): the re-check repoint of ruling Q-S3-6. A changed
# definition gets a new hash, and langc add checks each dependent again with
# the new hash in one transaction. A fault rolls back all of it.
# rcpair ROW FIRST SECOND adds test/db/recheck-FIRST.lang to the fresh db
# $tmp/rcROW.db, then adds test/db/recheck-SECOND.lang. It prints one line:
# "rc N bytes SAME|DIFFER" (N is the exit status of the second add, the bytes
# compare the db before and after the second add), then the stdout of the
# second add.
rcpair() {
  rcpair_db="$tmp/rc$1.db"
  build/langc --db "$rcpair_db" add "test/db/recheck-$2.lang" > /dev/null 2>&1 ||
    { echo "first add exit $?"; return 0; }
  rcpair_before=$(shasum -a 256 "$rcpair_db" | cut -c1-64)
  rcpair_rc=0
  build/langc --db "$rcpair_db" add "test/db/recheck-$3.lang" > "$tmp/rc$1.o" 2> /dev/null || rcpair_rc=$?
  rcpair_after=$(shasum -a 256 "$rcpair_db" | cut -c1-64)
  rcpair_bytes=DIFFER
  [ "$rcpair_before" = "$rcpair_after" ] && rcpair_bytes=SAME
  echo "rc $rcpair_rc bytes $rcpair_bytes $(tr '\n' ' ' < "$tmp/rc$1.o")"
}
# Row (6): recheck-same.lang changes swap. The dependent bitBoth of
# recheck-sup.lang also uses bitId, which is not in the file: the fault
# "re-check: NAME_UNKNOWN", exit 1, and the db bytes do not change.
dbrows=$((dbrows + 1))
got=$(rcpair 6 sup same)
[ "$got" = 'rc 1 bytes SAME {"fault":"add","hash":"","name":"bitBoth","kind":"definition","constraint":"re-check: NAME_UNKNOWN","hint":"unknown name bitId"} ' ] ||
  { echo "FAIL langc re-check unknown name: got $got"; fail=$((fail + 1)); }
# Row (7): recheck-same.lang changes swap of recheck-dep.lang. swap and its
# dependent twice get new hashes ("repointed":2), exit 0. An export, then an
# add of the export into a fresh db, gives the same 3 names rows.
dbrows=$((dbrows + 1))
mkdir -p "$tmp/rc7dir"
rcnames() {
  sqlite3 "$1" "SELECT namespace, name, hex(hash) FROM names ORDER BY 1, 2" 2>&1
}
got=$(rcpair 7 dep same)
{ command -v sqlite3 > /dev/null 2>&1 &&
  [ "$got" = 'rc 0 bytes DIFFER {"defs":2,"types":0,"refs":3,"names":0,"repointed":2} ' ] &&
  build/langc --db "$tmp/rc7.db" export "$tmp/rc7dir" > "$tmp/rc7x.out" 2>&1 &&
  build/langc --db "$tmp/rc7b.db" add "$tmp/rc7dir/program.lang" >> "$tmp/rc7x.out" 2>&1 &&
  [ "$(rcnames "$tmp/rc7.db" | wc -l | tr -d ' ')" = 3 ] &&
  [ "$(rcnames "$tmp/rc7.db")" = "$(rcnames "$tmp/rc7b.db")" ]; } ||
  { echo "FAIL langc re-check repoint: got $got / $(head -4 "$tmp/rc7x.out" 2>&1 | tr '\n' ' ')"; fail=$((fail + 1)); }
# Row (8): recheck-newtype.lang gives swap a new type, and twice of
# recheck-dep.lang uses swap: the fault "new type repoint with dependents",
# exit 1, and the db bytes do not change.
dbrows=$((dbrows + 1))
got=$(rcpair 8 dep newtype)
case "$got" in
  'rc 1 bytes SAME {"fault":"add","hash":"'*'","name":"swap","kind":"type constraint","constraint":"new type repoint with dependents","hint":"include updated dependents in the same add file"} ') ;;
  *) echo "FAIL langc re-check new type: got $got"; fail=$((fail + 1)) ;;
esac
# Row (8b): recheck-ty-break.lang changes Tw of recheck-ty.lang to Unit. The
# dependent tw then has the wrong binder type: the fault "re-check:
# TYPE_MISMATCH", exit 1, and the db bytes do not change.
dbrows=$((dbrows + 1))
got=$(rcpair 8b ty ty-break)
[ "$got" = 'rc 1 bytes SAME {"fault":"add","hash":"","name":"tw","kind":"type constraint","constraint":"re-check: TYPE_MISMATCH","hint":"the binder type Unit differs from the expected type Sum Unit Unit"} ' ] ||
  { echo "FAIL langc re-check type mismatch: got $got"; fail=$((fail + 1)); }
# Row (9): langc rename (S3 U4, rulings Q-S3-11 and Q-S3-12). rename swap
# swapBits moves the name only: the names row of swap goes, a swapBits row
# at the same hash comes, the other names and all defs do not change, and
# one txlog row (verb rename) is added. Then each fault gives one JSON line,
# exit 1, and the db bytes do not change: no name, same name, bad name (a
# reserved name, not an identifier, a keyword) and name taken.
dbrows=$((dbrows + 1))
rnq() {
  sqlite3 "$tmp/rn.db" "$1" 2>&1
}
rnfault() {
  rnout=$(build/langc --db "$tmp/rn.db" rename "$1" "$2" 2>/dev/null) && rnstatus=0 || rnstatus=$?
  cmp -s "$tmp/rn.db" "$tmp/rn.keep" && rnbytes=SAME || rnbytes=DIFFER
  printf 'rc %s %s %s\n' "$rnstatus" "$rnbytes" "$rnout"
}
rnnames="SELECT namespace, name, hex(hash) FROM names WHERE name NOT IN ('swap', 'swapBits') ORDER BY 1, 2"
rndefs="SELECT hex(hash), kind, hex(tree), hex(type_hash) FROM defs ORDER BY 1"
rncounts='{"defs":0,"types":0,"refs":0,"names":1,"repointed":0}'
if command -v sqlite3 > /dev/null 2>&1 &&
  build/langc --db "$tmp/rn.db" add test/db/base.lang > /dev/null 2>&1; then
  rnswap=$(rnq "SELECT hex(hash) FROM names WHERE name = 'swap'")
  rnpick=$(rnq "SELECT lower(hex(hash)) FROM names WHERE name = 'pick'")
  rnn0=$(rnq "$rnnames")
  rnd0=$(rnq "$rndefs")
  rnt0=$(rnq "SELECT count(*) FROM txlog")
  rnmove=$(build/langc --db "$tmp/rn.db" rename swap swapBits 2>&1) && rnrc=0 || rnrc=$?
  rnmove="rc $rnrc $rnmove"
  rnlast=$(rnq "SELECT verb, names, repointed, new_hashes, counts FROM txlog ORDER BY id DESC LIMIT 1")
  { [ "$rnmove" = "rc 0 $rncounts" ] &&
    [ -n "$rnswap" ] &&
    [ "$(rnq "SELECT count(*) FROM names WHERE name = 'swap'")" = 0 ] &&
    [ "$(rnq "SELECT hex(hash) FROM names WHERE name = 'swapBits'")" = "$rnswap" ] &&
    [ "$(rnq "$rnnames")" = "$rnn0" ] &&
    [ "$(rnq "$rndefs")" = "$rnd0" ] &&
    [ "$(rnq "SELECT count(*) FROM txlog")" = "$((rnt0 + 1))" ] &&
    [ "$rnlast" = "rename|[\"swap\",\"swapBits\"]|[]|[]|$rncounts" ]; } ||
    { echo "FAIL langc rename: $rnmove / $rnlast"; fail=$((fail + 1)); }
  cp "$tmp/rn.db" "$tmp/rn.keep"
  rnf='{"fault":"rename","hash":"%s","name":"%s","kind":"definition","constraint":"%s","hint":"%s"}'
  rnbad="use a valid non-reserved identifier"
  want=$(printf "rc 1 SAME $rnf\n" "" nope "no name" "check existing name with langc query name" "$rnpick" pick "same name" "choose a new name distinct from the old name" "$rnpick" Bool "bad name" "$rnbad" "$rnpick" 9x "bad name" "$rnbad" "$rnpick" def "bad name" "$rnbad" "$rnpick" swapBits "name taken" "choose an unused name or rename the existing target first")
  got=$(rnfault nope x; rnfault pick pick; rnfault pick Bool; rnfault pick 9x; rnfault pick def; rnfault pick swapBits)
  [ -n "$rnpick" ] && [ "$got" = "$want" ] ||
    { echo "FAIL langc rename faults: got $got"; fail=$((fail + 1)); }
else
  echo "FAIL langc rename: no sqlite3 CLI or the add of base.lang failed"
  fail=$((fail + 1))
fi
# Row (10): langc query (S3 U4, design u4-design `## query`, ruling Q-S3-8
# (a)). On a fresh db of base.lang, the hashes in each line are the ones the
# sqlite3 CLI reads: name swap, hash swap (also in upper case), refs swap
# (Bit), dependents Bit (pick, swap), dependents swap (no line, exit 0),
# history swap. The faults no name, bad hash and no def give one JSON line
# and exit 1, a bad form gives exit 2, and the db bytes do not change. A
# missing db gives exit 2 and no file. After rename swap s2, history swap
# gives the add row and the rename row.
dbrows=$((dbrows + 1))
qyq() {
  sqlite3 "$tmp/qy.db" "$1" 2>&1
}
qyrun() {
  qyout=$(build/langc --db "$tmp/qy.db" query "$1" "$2" 2>/dev/null) && qystatus=0 || qystatus=$?
  printf 'rc %s %s\n' "$qystatus" "$qyout"
}
if command -v sqlite3 > /dev/null 2>&1 &&
  build/langc --db "$tmp/qy.db" add test/db/base.lang > /dev/null 2>&1; then
  cp "$tmp/qy.db" "$tmp/qy.keep"
  qyswap=$(qyq "SELECT lower(hex(hash)) FROM names WHERE name = 'swap'")
  qybit=$(qyq "SELECT lower(hex(hash)) FROM names WHERE name = 'Bit'")
  qypick=$(qyq "SELECT lower(hex(hash)) FROM names WHERE name = 'pick'")
  qytype=$(qyq "SELECT lower(hex(type_hash)) FROM defs WHERE lower(hex(hash)) = '$qyswap'")
  qyup=$(printf '%s' "$qyswap" | tr 'a-f' 'A-F')
  qyzero=0000000000000000000000000000000000000000000000000000000000000000
  qyadd='{"id":1,"verb":"add","names":["Bit","swap","pick"],"counts":{"defs":3,"types":3,"refs":2,"names":3,"repointed":0}}'
  qyren='{"id":2,"verb":"rename","names":["swap","s2"],"counts":{"defs":0,"types":0,"refs":0,"names":1,"repointed":0}}'
  qyf='{"fault":"query","hash":"%s","name":"%s","kind":"definition","constraint":"%s","hint":"%s"}'
  qydef="{\"hash\":\"$qyswap\",\"kind\":\"term\",\"type\":\"$qytype\",\"names\":[\"swap\"]}"
  want=$(printf '%s\n' \
    "rc 0 {\"name\":\"swap\",\"hash\":\"$qyswap\",\"kind\":\"term\"}" \
    "rc 0 $qydef" \
    "rc 0 $qydef" \
    "rc 0 {\"name\":\"Bit\",\"hash\":\"$qybit\"}" \
    "rc 0 {\"name\":\"pick\",\"hash\":\"$qypick\"}" \
    "{\"name\":\"swap\",\"hash\":\"$qyswap\"}" \
    "rc 0 " \
    "rc 0 $qyadd" \
    "rc 1 $(printf "$qyf" "" nope "no name" "check available names in the database")" \
    "rc 1 $(printf "$qyf" "" "" "bad hash" "pass a 64-character hex hash")" \
    "rc 1 $(printf "$qyf" "$qyzero" "" "no def" "verify the hash exists in defs")" \
    "rc 2 ")
  got=$(qyrun name swap; qyrun hash "$qyswap"; qyrun hash "$qyup"; qyrun refs "$qyswap"; qyrun dependents "$qybit"; qyrun dependents "$qyswap"; qyrun history swap; qyrun name nope; qyrun hash zz; qyrun hash "$qyzero"; qyrun bogus x)
  qybytes=SAME
  cmp -s "$tmp/qy.db" "$tmp/qy.keep" || qybytes=DIFFER
  build/langc --db "$tmp/qy-missing.db" query name swap > /dev/null 2>&1 && qymiss=0 || qymiss=$?
  [ -e "$tmp/qy-missing.db" ] && qymade=MADE || qymade=none
  build/langc --db "$tmp/qy.db" rename swap s2 > /dev/null 2>&1 && qyrn=0 || qyrn=$?
  qyhist=$(qyrun history swap)
  { [ -n "$qyswap" ] && [ -n "$qybit" ] && [ -n "$qypick" ] && [ -n "$qytype" ] &&
    [ "$got" = "$want" ] && [ "$qybytes" = SAME ] &&
    [ "$qymiss" = 2 ] && [ "$qymade" = none ] && [ "$qyrn" = 0 ] &&
    [ "$qyhist" = "$(printf 'rc 0 %s\n%s' "$qyadd" "$qyren")" ]; } ||
    { echo "FAIL langc query: got $got / bytes $qybytes / missing rc $qymiss $qymade / rename rc $qyrn / $qyhist"; fail=$((fail + 1)); }
else
  echo "FAIL langc query: no sqlite3 CLI or the add of base.lang failed"
  fail=$((fail + 1))
fi

# Row (11): the busy fault (S3 U4, ruling Q-S3-9 (a)). build/dbtool hold
# keeps the RESERVED lock of a fresh db of base.lang for 3000 ms. The open
# of langc rename passes (it only reads), the BEGIN IMMEDIATE of rename waits
# DB_BUSY_MS, then rename gives the busy fault line and exit 1. The hold
# prints held and released and exits 0, and the names do not change.
dbrows=$((dbrows + 1))
bzq() {
  sqlite3 "$tmp/bz.db" "SELECT namespace, name, hex(hash) FROM names ORDER BY 1, 2" 2>&1
}
if command -v sqlite3 > /dev/null 2>&1 &&
  build/langc --db "$tmp/bz.db" add test/db/base.lang > /dev/null 2>&1; then
  bznames=$(bzq)
  build/dbtool hold "$tmp/bz.db" 3000 > "$tmp/bz.out" 2>&1 &
  bzpid=$!
  bzwait=0
  while [ "$bzwait" -lt 5 ] && ! rg -q -x -F held "$tmp/bz.out"; do
    sleep 1
    bzwait=$((bzwait + 1))
  done
  bzgot=$(build/langc --db "$tmp/bz.db" rename swap s2 2>/dev/null) && bzrc=0 || bzrc=$?
  wait "$bzpid" && bzhold=0 || bzhold=$?
  bzlog=$(tr '\n' ' ' < "$tmp/bz.out")
  bzafter=$(bzq)
  bzwant='{"fault":"rename","hash":"","name":"","kind":"db","constraint":"busy","hint":"retry after active writer commits"}'
  bzsame=DIFFER
  [ "$bzafter" = "$bznames" ] && bzsame=SAME
  { [ -n "$bznames" ] && [ "$bzrc" = 1 ] && [ "$bzgot" = "$bzwant" ] &&
    [ "$bzhold" = 0 ] && [ "$bzlog" = "held released " ] && [ "$bzsame" = SAME ]; } ||
    { echo "FAIL langc rename busy: got rc $bzrc $bzgot / hold rc $bzhold $bzlog/ names $bzsame"; fail=$((fail + 1)); }
else
  echo "FAIL langc rename busy: no sqlite3 CLI or the add of base.lang failed"
  fail=$((fail + 1))
fi
# Row (12): the encoding version 1 pin (tree bytes + p2_hash, S3 U5, ruling
# Q-S3-14 (a)). build/dbtool hash test/db/base.lang equals the 3 pinned lines.
dbrows=$((dbrows + 1))
got=$(build/dbtool hash test/db/base.lang 2>&1) || got="exit $?: $got"
[ "$got" = "15fd6b386ca39170418280f0937e2180a2549f9572a6a23ef9c77b103861e741 18ee9e976c5edee79de5b4225007121bf1f8f13e64c0ad58d1e4ec2ae2686073 Bit
0b6d7d73b23018e6af960c849d25346685612ecfde335d5c757a2a39d62b7bad 2b517b76cf2b7f65323e88e49a8cf24f1d24e2a995df73edfb2bfa0d0e36d015 swap
0f327b5992235278489d26121640b03a19e7520c9f39efda5850f8b1db21e0bb 201ba382395799f3f7d668ebc5b138da02a506f6f062516f345e6185ef6d7f1c pick" ] ||
  { echo "FAIL dbtool hash pin: got $got"; fail=$((fail + 1)); }
# Row (13): ROLLBACK on a refused verb (S3 U5, kill row of m6a). dbtool tx
# runs one refused store_rename and one accepted store_rename on the same
# connection. Without ROLLBACK the second BEGIN IMMEDIATE fails.
dbrows=$((dbrows + 1))
if build/langc --db "$tmp/tx.db" add test/db/base.lang > /dev/null 2>&1; then
  got=$(build/dbtool tx "$tmp/tx.db" 2>&1) || got="exit $?: $got"
  [ "$got" = '{"fault":"rename","hash":"","name":"nosuch","kind":"definition","constraint":"no name","hint":"check existing name with langc query name"}
tx refused rc 1
{"defs":0,"types":0,"refs":0,"names":1,"repointed":0}
tx after rc 0' ] ||
    { echo "FAIL dbtool tx: got $got"; fail=$((fail + 1)); }
else
  echo "FAIL dbtool tx: the add of base.lang failed"
  fail=$((fail + 1))
fi
# Row (14): export dependency order when ASCII name order reverses a term
# dependency (S3 U5, kill row of m7). alpha sorts before zeta and uses zeta.
# order.lang gives 3 defs (2 terms, 1 shared type) and 2 names: 5 lines.
dbrows=$((dbrows + 1))
mkdir -p "$tmp/o14dir"
{ command -v sqlite3 > /dev/null 2>&1 &&
  build/langc --db "$tmp/o14a.db" add test/db/order.lang > "$tmp/o14.out" 2>&1 &&
  build/langc --db "$tmp/o14a.db" export "$tmp/o14dir" >> "$tmp/o14.out" 2>&1 &&
  build/langc --db "$tmp/o14b.db" add "$tmp/o14dir/program.lang" >> "$tmp/o14.out" 2>&1 &&
  [ "$(e5list "$tmp/o14a.db" | wc -l | tr -d ' ')" = 5 ] &&
  [ "$(e5list "$tmp/o14a.db")" = "$(e5list "$tmp/o14b.db")" ]; } ||
  { echo "FAIL langc export order: $(head -4 "$tmp/o14.out" | tr '\n' ' ')"; fail=$((fail + 1)); }
# Row (15): export dependency order when the dependency is only in the type
# (S4 U2, Q-S4-6 ex_next fix). alpha sorts before zty; store_hash_def quotes
# types (unfolding globals), so this row writes a valid EX_DEF(zty) type tree
# into t15a.db to exercise ex_next on defs[j].type without moving S3 pins.
dbrows=$((dbrows + 1))
mkdir -p "$tmp/t15dir"
{ command -v sqlite3 > /dev/null 2>&1 &&
  build/langc --db "$tmp/t15orig.db" add test/db/type-order.lang > "$tmp/t15.out" 2>&1 &&
  cp "$tmp/t15orig.db" "$tmp/t15a.db" &&
  t15z=$(sqlite3 "$tmp/t15a.db" "SELECT hex(hash) FROM names WHERE name = 'zty'") &&
  [ "${#t15z}" = 64 ] &&
  sqlite3 "$tmp/t15a.db" "INSERT INTO defs (hash, kind, tree, type_hash) VALUES (zeroblob(32), 'type', X'02${t15z}', NULL); UPDATE defs SET type_hash = zeroblob(32) WHERE hash = (SELECT hash FROM names WHERE name = 'alpha');" >> "$tmp/t15.out" 2>&1 &&
  build/langc --db "$tmp/t15a.db" export "$tmp/t15dir" >> "$tmp/t15.out" 2>&1 &&
  build/langc --db "$tmp/t15b.db" add "$tmp/t15dir/program.lang" >> "$tmp/t15.out" 2>&1 &&
  t15o=$(e5list "$tmp/t15orig.db") && t15b=$(e5list "$tmp/t15b.db") &&
  [ "$(printf '%s\n' "$t15o" | wc -l | tr -d ' ')" = 6 ] &&
  [ "$t15o" = "$t15b" ]; } ||
  { echo "FAIL langc export type order: $(head -4 "$tmp/t15.out" | tr '\n' ' ')"; fail=$((fail + 1)); }
# Row (16): guest WTree and MiniScript with fold, elim, Path and refl (S3 U2,
# Q-S3-2 (a)). Roundtrip export -> add preserves sorted defs hashes and names
# rows; binder rename keeps all 9 hash lines; a 1-symbol change in msTag
# changes only the term hash of msTag.
dbrows=$((dbrows + 1))
mkdir -p "$tmp/w16dir"
w16line() {
  printf '%s\n' "$1" | awk -v want="$2" 'NR <= 8 && want == "head" { print }
    NR == 9 && want == "term" { print $1 } NR == 9 && want == "rest" { print $2, $3 }'
}
awk 'BEGIN { print "-- binder rename copy" }
  { gsub(/\(r : Size\) => szS r/, "(z : Size) => szS z"); gsub(/choice/, "branch"); print }' \
  test/db/wtype-roundtrip.lang > "$tmp/w16-ren.lang"
awk '{ if ($0 ~ /msAsk \(Sum Unit Unit\) \(fun \(choice/) sub(/inl unit/, "inr unit"); print }' \
  test/db/wtype-roundtrip.lang > "$tmp/w16-chg.lang"
hwbase=$(build/dbtool hash test/db/wtype-roundtrip.lang 2>&1) || hwbase="exit $?: $hwbase"
hwren=$(build/dbtool hash "$tmp/w16-ren.lang" 2>&1) || hwren="exit $?: $hwren"
hwchg=$(build/dbtool hash "$tmp/w16-chg.lang" 2>&1) || hwchg="exit $?: $hwchg"
{ command -v sqlite3 > /dev/null 2>&1 &&
  [ "$(printf '%s\n' "$hwbase" | rg -c '^[0-9a-f]{64} [0-9a-f]{64} [A-Za-z0-9]+$')" = 9 ] &&
  [ "$hwbase" = "$hwren" ] &&
  [ "$(w16line "$hwbase" head)" = "$(w16line "$hwchg" head)" ] &&
  [ "$(w16line "$hwbase" rest)" = "$(w16line "$hwchg" rest)" ] &&
  [ -n "$(w16line "$hwchg" term)" ] && [ "$(w16line "$hwbase" term)" != "$(w16line "$hwchg" term)" ] &&
  build/langc --db "$tmp/w16a.db" add test/db/wtype-roundtrip.lang > "$tmp/w16.out" 2>&1 &&
  build/langc --db "$tmp/w16a.db" export "$tmp/w16dir" >> "$tmp/w16.out" 2>&1 &&
  build/langc --db "$tmp/w16b.db" add "$tmp/w16dir/program.lang" >> "$tmp/w16.out" 2>&1 &&
  [ "$(e5list "$tmp/w16a.db" | wc -l | tr -d ' ')" = 27 ] &&
  [ "$(e5list "$tmp/w16a.db")" = "$(e5list "$tmp/w16b.db")" ]; } ||
  { echo "FAIL wtype roundtrip: $(head -4 "$tmp/w16.out" 2>&1 | tr '\n' ' ')"; fail=$((fail + 1)); }
# Row (17): kit AddFits, MulFits, NonZero, natAdd, natMul, natDiv and Fin (S3
# U2, Q-S3-2 (a)). dbtool hash --kit and langc --kit add -> export -> add
# roundtrip preserve exact hashes.
dbrows=$((dbrows + 1))
mkdir -p "$tmp/f17dir"
hf17a=$(build/dbtool hash --kit test/db/s2-fits-kit.lang 2>&1) || hf17a="exit $?: $hf17a"
{ command -v sqlite3 > /dev/null 2>&1 &&
  [ "$(printf '%s\n' "$hf17a" | rg -c '^[0-9a-f]{64} [0-9a-f]{64} [A-Za-z0-9]+$')" = 9 ] &&
  build/langc --kit --db "$tmp/f17a.db" add test/db/s2-fits-kit.lang > "$tmp/f17.out" 2>&1 &&
  build/langc --db "$tmp/f17a.db" export "$tmp/f17dir" >> "$tmp/f17.out" 2>&1 &&
  build/langc --kit --db "$tmp/f17b.db" add "$tmp/f17dir/program.lang" >> "$tmp/f17.out" 2>&1 &&
  hf17b=$(build/dbtool hash --kit "$tmp/f17dir/program.lang" 2>&1) &&
  [ "$(printf '%s\n' "$hf17a" | sort)" = "$(printf '%s\n' "$hf17b" | sort)" ] &&
  [ "$(e5list "$tmp/f17a.db")" = "$(e5list "$tmp/f17b.db")" ]; } ||
  { echo "FAIL s2 fits kit roundtrip: $(head -4 "$tmp/f17.out" 2>&1 | tr '\n' ' ')"; fail=$((fail + 1)); }
# Row (18): TREE_OP_ELIM distinguishes elim across families (S3 U2, Q-S3-2 (a),
# kill row for m10). elimSize, elimWTree and elimSum share the same bare body
# and must yield pairwise distinct canonical tree bytes, and roundtrip cleanly.
dbrows=$((dbrows + 1))
mkdir -p "$tmp/e18dir"
e18tree() {
  sqlite3 "$tmp/e18a.db" "SELECT hex(d.tree) FROM defs d JOIN names n ON d.hash = n.hash WHERE n.name = '$1'" 2>&1
}
{ command -v sqlite3 > /dev/null 2>&1 &&
  build/langc --db "$tmp/e18a.db" add test/db/elim-distinct.lang > "$tmp/e18.out" 2>&1 &&
  e18sz=$(e18tree elimSize) && e18wt=$(e18tree elimWTree) && e18sm=$(e18tree elimSum) && e18un=$(e18tree elimUnit) &&
  [ -n "$e18sz" ] && [ -n "$e18wt" ] && [ -n "$e18sm" ] && [ -n "$e18un" ] &&
  [ "$e18sz" != "$e18wt" ] && [ "$e18sz" != "$e18sm" ] && [ "$e18wt" != "$e18sm" ] &&
  build/langc --db "$tmp/e18a.db" export "$tmp/e18dir" >> "$tmp/e18.out" 2>&1 &&
  build/langc --db "$tmp/e18b.db" add "$tmp/e18dir/program.lang" >> "$tmp/e18.out" 2>&1 &&
  [ "$(e5list "$tmp/e18a.db")" = "$(e5list "$tmp/e18b.db")" ]; } ||
  { echo "FAIL elim distinct: $(head -4 "$tmp/e18.out" 2>&1 | tr '\n' ' ')"; fail=$((fail + 1)); }
# Row (19): foldNat vs foldList distinct canonical tree bytes (S3 U2, Q-S3-2
# (a), kill row for m11; updated S6 U7, Q-S6-16 (a)). foldN and foldL share
# the same bare body and must yield distinct canonical tree bytes; export
# renders both as fold and round-trips with identical hashes.
dbrows=$((dbrows + 1))
mkdir -p "$tmp/f19dir"
f19tree() {
  sqlite3 "$tmp/f19.db" "SELECT hex(d.tree) FROM defs d JOIN names n ON d.hash = n.hash WHERE n.name = '$1'" 2>&1
}
f19exrc=0
{ command -v sqlite3 > /dev/null 2>&1 &&
  hf19=$(build/dbtool hash --kit test/db/fold-distinct-kit.lang 2>&1) &&
  [ "$(printf '%s\n' "$hf19" | rg -c '^[0-9a-f]{64} [0-9a-f]{64} [A-Za-z0-9]+$')" = 2 ] &&
  build/langc --kit --db "$tmp/f19.db" add test/db/fold-distinct-kit.lang > "$tmp/f19.out" 2>&1 &&
  f19n=$(f19tree foldN) && f19l=$(f19tree foldL) &&
  [ -n "$f19n" ] && [ -n "$f19l" ] && [ "$f19n" != "$f19l" ] &&
  { build/langc --db "$tmp/f19.db" export "$tmp/f19dir" > "$tmp/f19ex.out" 2>&1 || f19exrc=$?; } &&
  [ "$f19exrc" = 0 ] &&
  hf19b=$(build/dbtool hash "$tmp/f19dir/program.lang" 2>&1) &&
  [ "$(printf '%s\n' "$hf19" | sort)" = "$(printf '%s\n' "$hf19b" | sort)" ]; } ||
  { echo "FAIL fold distinct kit: rc $f19exrc $(head -4 "$tmp/f19.out" "$tmp/f19ex.out" 2>&1 | tr '\n' ' ')"; fail=$((fail + 1)); }
# Row (20): query callers (S3 U3, Q-S3-3 (a)). Direct 1-hop callers vs
# transitive dependents on a 3-def chain a -> b -> c; works by name and by
# 64-hex hash; empty callers gives 0 lines exit 0; missing name or hash gives
# exit 1 with a 6-field fault.
dbrows=$((dbrows + 1))
cat > "$tmp/c20.lang" <<'EOF'
def a : Unit := unit
def b : Unit -> Unit := fun (u : Unit) => a
def c : Unit -> Unit := fun (u : Unit) => b u
EOF
c20zero="0000000000000000000000000000000000000000000000000000000000000000"
c20f='{"fault":"query","hash":"%s","name":"%s","kind":"definition","constraint":"%s","hint":"%s"}'
if command -v sqlite3 > /dev/null 2>&1 &&
  build/langc --db "$tmp/c20.db" add "$tmp/c20.lang" > "$tmp/c20.out" 2>&1; then
  c20a=$(sqlite3 "$tmp/c20.db" "SELECT lower(hex(hash)) FROM names WHERE name = 'a'")
  c20b=$(sqlite3 "$tmp/c20.db" "SELECT lower(hex(hash)) FROM names WHERE name = 'b'")
  c20c=$(sqlite3 "$tmp/c20.db" "SELECT lower(hex(hash)) FROM names WHERE name = 'c'")
  c20cn=$(build/langc --db "$tmp/c20.db" query callers a 2>&1) && c20cnrc=0 || c20cnrc=$?
  c20ch=$(build/langc --db "$tmp/c20.db" query callers "$c20a" 2>&1) && c20chrc=0 || c20chrc=$?
  c20dp=$(build/langc --db "$tmp/c20.db" query dependents "$c20a" 2>&1) && c20dprc=0 || c20dprc=$?
  c20em=$(build/langc --db "$tmp/c20.db" query callers c 2>&1) && c20emrc=0 || c20emrc=$?
  c20mn=$(build/langc --db "$tmp/c20.db" query callers nope 2>/dev/null) && c20mnrc=0 || c20mnrc=$?
  c20mh=$(build/langc --db "$tmp/c20.db" query callers "$c20zero" 2>/dev/null) && c20mhrc=0 || c20mhrc=$?
  c20want_b=$(printf '{"name":"b","hash":"%s"}' "$c20b")
  c20want_bc=$(printf '{"name":"b","hash":"%s"}\n{"name":"c","hash":"%s"}' "$c20b" "$c20c")
  c20want_mn=$(printf "$c20f" "" nope "no name" "check available names in the database")
  c20want_mh=$(printf "$c20f" "$c20zero" "" "no def" "verify the hash exists in defs")
  { [ -n "$c20a" ] && [ -n "$c20b" ] && [ -n "$c20c" ] &&
    [ "$c20cnrc" = 0 ] && [ "$c20cn" = "$c20want_b" ] &&
    [ "$c20chrc" = 0 ] && [ "$c20ch" = "$c20want_b" ] &&
    [ "$c20dprc" = 0 ] && [ "$c20dp" = "$c20want_bc" ] &&
    [ "$c20emrc" = 0 ] && [ -z "$c20em" ] &&
    [ "$c20mnrc" = 1 ] && [ "$c20mn" = "$c20want_mn" ] &&
    [ "$c20mhrc" = 1 ] && [ "$c20mh" = "$c20want_mh" ]; } ||
    { echo "FAIL query callers: cn=$c20cnrc/$c20cn ch=$c20chrc dp=$c20dprc em=$c20emrc mn=$c20mnrc/$c20mn mh=$c20mhrc/$c20mh"; fail=$((fail + 1)); }
else
  echo "FAIL query callers: no sqlite3 CLI or add failed"
  fail=$((fail + 1))
fi
# Row (21): query type (S3 U3, Q-S3-3 (a)). Works by name and 64-hex hash on
# base.lang term swap and on its kind = 'type' hash; checks exact JSON fields.
dbrows=$((dbrows + 1))
if command -v sqlite3 > /dev/null 2>&1 &&
  build/langc --db "$tmp/t21.db" add test/db/base.lang > "$tmp/t21.out" 2>&1; then
  t21sw=$(sqlite3 "$tmp/t21.db" "SELECT lower(hex(hash)) FROM names WHERE name = 'swap'")
  t21ty=$(sqlite3 "$tmp/t21.db" "SELECT lower(hex(type_hash)) FROM defs WHERE hash = unhex('$t21sw')")
  t21n=$(build/langc --db "$tmp/t21.db" query type swap 2>&1) && t21nrc=0 || t21nrc=$?
  t21h=$(build/langc --db "$tmp/t21.db" query type "$t21sw" 2>&1) && t21hrc=0 || t21hrc=$?
  t21k=$(build/langc --db "$tmp/t21.db" query type "$t21ty" 2>&1) && t21krc=0 || t21krc=$?
  t21want_sw=$(printf '{"hash":"%s","type_hash":"%s","type":"Sum Unit Unit -> Sum Unit Unit","names":["swap"]}' "$t21sw" "$t21ty")
  t21want_ty=$(printf '{"hash":"%s","type_hash":"%s","type":"Sum Unit Unit -> Sum Unit Unit","names":[]}' "$t21ty" "$t21ty")
  { [ -n "$t21sw" ] && [ -n "$t21ty" ] &&
    [ "$t21nrc" = 0 ] && [ "$t21n" = "$t21want_sw" ] &&
    [ "$t21hrc" = 0 ] && [ "$t21h" = "$t21want_sw" ] &&
    [ "$t21krc" = 0 ] && [ "$t21k" = "$t21want_ty" ]; } ||
    { echo "FAIL query type: n=$t21nrc/$t21n h=$t21hrc/$t21h k=$t21krc/$t21k"; fail=$((fail + 1)); }
else
  echo "FAIL query type: no sqlite3 CLI or add failed"
  fail=$((fail + 1))
fi
# Row (22): query find-by-signature (S3 U3, Q-S3-3 (a)). Guest mode on
# base.lang (DB Type alias Bit -> Bit and core form, Bit -> Bit -> Bit, Unit
# empty, bad signatures with 6-field fault), kit mode on s2-fits-kit.lang,
# and EXPLAIN QUERY PLAN confirming USING INDEX defs_type.
dbrows=$((dbrows + 1))
s22f='{"fault":"query","hash":"","name":"","kind":"type constraint","constraint":"bad signature: %s","hint":"%s"}'
if command -v sqlite3 > /dev/null 2>&1 &&
  build/langc --db "$tmp/s22.db" add test/db/base.lang > "$tmp/s22.out" 2>&1 &&
  build/langc --kit --db "$tmp/s22kit.db" add test/db/s2-fits-kit.lang >> "$tmp/s22.out" 2>&1; then
  s22sw=$(sqlite3 "$tmp/s22.db" "SELECT lower(hex(hash)) FROM names WHERE name = 'swap'")
  s22pk=$(sqlite3 "$tmp/s22.db" "SELECT lower(hex(hash)) FROM names WHERE name = 'pick'")
  s22ao=$(sqlite3 "$tmp/s22kit.db" "SELECT lower(hex(hash)) FROM names WHERE name = 'addOr'")
  s22do=$(sqlite3 "$tmp/s22kit.db" "SELECT lower(hex(hash)) FROM names WHERE name = 'divOr'")
  s22mo=$(sqlite3 "$tmp/s22kit.db" "SELECT lower(hex(hash)) FROM names WHERE name = 'mulOr'")
  s22g1=$(build/langc --db "$tmp/s22.db" query find-by-signature 'Bit -> Bit' 2>&1) && s22g1rc=0 || s22g1rc=$?
  s22g2=$(build/langc --db "$tmp/s22.db" query find-by-signature 'Sum Unit Unit -> Sum Unit Unit' 2>&1) && s22g2rc=0 || s22g2rc=$?
  s22g3=$(build/langc --db "$tmp/s22.db" query find-by-signature 'Bit -> Bit -> Bit' 2>&1) && s22g3rc=0 || s22g3rc=$?
  s22em=$(build/langc --db "$tmp/s22.db" query find-by-signature 'Unit' 2>&1) && s22emrc=0 || s22emrc=$?
  s22b1=$(build/langc --db "$tmp/s22.db" query find-by-signature 'Bit ->' 2>/dev/null) && s22b1rc=0 || s22b1rc=$?
  s22b2=$(build/langc --db "$tmp/s22.db" query find-by-signature 'NotAType' 2>/dev/null) && s22b2rc=0 || s22b2rc=$?
  s22b3=$(build/langc --db "$tmp/s22.db" query find-by-signature 'Unit := unit' 2>/dev/null) && s22b3rc=0 || s22b3rc=$?
  s22k1=$(build/langc --kit --db "$tmp/s22kit.db" query find-by-signature 'Nat -> Nat -> Nat' 2>&1) && s22k1rc=0 || s22k1rc=$?
  s22plan=$(sqlite3 "$tmp/s22kit.db" "EXPLAIN QUERY PLAN SELECT n.name, d.hash FROM defs d CROSS JOIN names n ON n.hash = d.hash AND n.namespace = 'program' WHERE d.type_hash = unhex('$c20zero') AND d.kind = 'term' ORDER BY n.name, d.hash" 2>&1)
  s22want_sw=$(printf '{"name":"swap","hash":"%s"}' "$s22sw")
  s22want_pk=$(printf '{"name":"pick","hash":"%s"}' "$s22pk")
  s22want_k1=$(printf '{"name":"addOr","hash":"%s"}\n{"name":"divOr","hash":"%s"}\n{"name":"mulOr","hash":"%s"}' "$s22ao" "$s22do" "$s22mo")
  s22want_b1=$(printf "$s22f" "PARSE_EXPECT" "signature:1:7: expected a term, found end of input")
  s22want_b2=$(printf "$s22f" "NAME_UNKNOWN" "unknown name NotAType")
  s22want_b3=$(printf "$s22f" "PARSE_EXPECT" "signature:1:6: expected end of type expression, found ':='")
  { [ -n "$s22sw" ] && [ -n "$s22pk" ] && [ -n "$s22ao" ] && [ -n "$s22do" ] && [ -n "$s22mo" ] &&
    [ "$s22g1rc" = 0 ] && [ "$s22g1" = "$s22want_sw" ] &&
    [ "$s22g2rc" = 0 ] && [ "$s22g2" = "$s22want_sw" ] &&
    [ "$s22g3rc" = 0 ] && [ "$s22g3" = "$s22want_pk" ] &&
    [ "$s22emrc" = 0 ] && [ -z "$s22em" ] &&
    [ "$s22b1rc" = 1 ] && [ "$s22b1" = "$s22want_b1" ] &&
    [ "$s22b2rc" = 1 ] && [ "$s22b2" = "$s22want_b2" ] &&
    [ "$s22b3rc" = 1 ] && [ "$s22b3" = "$s22want_b3" ] &&
    [ "$s22k1rc" = 0 ] && [ "$s22k1" = "$s22want_k1" ] &&
    printf '%s\n' "$s22plan" | rg -q 'USING INDEX defs_type'; } ||
    { echo "FAIL query find-by-signature: g1=$s22g1rc g2=$s22g2rc g3=$s22g3rc em=$s22emrc b1=$s22b1rc/$s22b1 b2=$s22b2rc/$s22b2 b3=$s22b3rc/$s22b3 k1=$s22k1rc plan=$s22plan"; fail=$((fail + 1)); }
else
  echo "FAIL query find-by-signature: no sqlite3 CLI or add failed"
  fail=$((fail + 1))
fi
# Row (23): 6-field JSON faults on add parse/check failures (S3 U3, Q-S3-4 (a)).
# Checks type constraint (TYPE_INFER and PARSE_EXPECT), definition
# (NAME_UNKNOWN) and contract (REFUSE_PARTIAL and REFUSE_TRAP) kinds, exit 1,
# and DB bytes untouched (and no new DB created when absent).
dbrows=$((dbrows + 1))
printf 'def badTy : Unit := inl unit\n' > "$tmp/a23-ty.lang"
printf 'def badName : Unit := nope\n' > "$tmp/a23-nm.lang"
printf 'def badParse : Unit :=\n' > "$tmp/a23-ps.lang"
a23f='{"fault":"add","hash":"","name":"%s","kind":"%s","constraint":"%s","hint":"%s"}'
if build/langc --db "$tmp/a23.db" add test/db/base.lang > "$tmp/a23.out" 2>&1; then
  cp "$tmp/a23.db" "$tmp/a23.keep"
  a23ty=$(build/langc --db "$tmp/a23.db" add "$tmp/a23-ty.lang" 2>/dev/null) && a23tyrc=0 || a23tyrc=$?
  a23ps=$(build/langc --db "$tmp/a23-none.db" add "$tmp/a23-ps.lang" 2>/dev/null) && a23psrc=0 || a23psrc=$?
  a23nm=$(build/langc --db "$tmp/a23.db" add "$tmp/a23-nm.lang" 2>/dev/null) && a23nmrc=0 || a23nmrc=$?
  a23pt=$(build/langc --kit --db "$tmp/a23.db" add test/check/partial-name.lang 2>/dev/null) && a23ptrc=0 || a23ptrc=$?
  a23tr=$(build/langc --kit --db "$tmp/a23.db" add test/check/trap-add-over.lang 2>/dev/null) && a23trrc=0 || a23trrc=$?
  a23want_ty=$(printf "$a23f" badTy "type constraint" TYPE_INFER "inl needs a declared type Sum A B here")
  a23want_ps=$(printf "$a23f" badParse "type constraint" PARSE_EXPECT "$tmp/a23-ps.lang:2:1: expected a term, found end of input")
  a23want_nm=$(printf "$a23f" badName definition NAME_UNKNOWN "unknown name nope")
  a23want_pt=$(printf "$a23f" f contract REFUSE_PARTIAL "pred is a partial name: use natSub x 1, which gives 0 at 0")
  a23want_tr=$(printf "$a23f" a contract REFUSE_TRAP "fits is not a value of AddFits 18446744073709551615 1: the sum is above 18446744073709551615: use addFits a b, which gives an Option")
  { [ "$a23tyrc" = 1 ] && [ "$a23ty" = "$a23want_ty" ] &&
    [ "$a23psrc" = 1 ] && [ "$a23ps" = "$a23want_ps" ] &&
    [ "$a23nmrc" = 1 ] && [ "$a23nm" = "$a23want_nm" ] &&
    [ "$a23ptrc" = 1 ] && [ "$a23pt" = "$a23want_pt" ] &&
    [ "$a23trrc" = 1 ] && [ "$a23tr" = "$a23want_tr" ] &&
    cmp -s "$tmp/a23.db" "$tmp/a23.keep" &&
    [ ! -e "$tmp/a23-none.db" ]; } ||
    { echo "FAIL add check faults: ty=$a23tyrc/$a23ty ps=$a23psrc/$a23ps nm=$a23nmrc/$a23nm pt=$a23ptrc/$a23pt tr=$a23trrc/$a23tr"; fail=$((fail + 1)); }
else
  echo "FAIL add check faults: base add failed"
  fail=$((fail + 1))
fi
# Row (24): O(1) rename with an unexportable sibling def in the DB and
# injection refusal (S3 U3, Q-S3-5 (a); updated S6 U7, Q-S6-16 (a)). foldN
# renames to foldNatRenamed even though carrierPure (EX_OP_CARRIER) cannot be
# exported; injection text is refused with bad name and DB bytes stay
# unchanged. A name of 255 bytes is accepted and a name of 256 bytes is
# refused with bad name (S3 U5, RENAME_NAME_MAX = 255; also kills m16).
# The fault line keeps at most 199 bytes of the long name (STORE_TEXT_BYTES = 200).
dbrows=$((dbrows + 1))
r24f='{"fault":"rename","hash":"%s","name":"%s","kind":"definition","constraint":"bad name","hint":"use a valid non-reserved identifier"}'
cat > "$tmp/r24-unexp.lang" <<'EOF'
def carrierPure : Nat -> Option Nat := fun (n : Nat) => pure n
EOF
mkdir -p "$tmp/r24ex"
r24exrc=0
if command -v sqlite3 > /dev/null 2>&1 &&
  build/langc --kit --db "$tmp/r24.db" add test/db/fold-distinct-kit.lang > "$tmp/r24.out" 2>&1 &&
  build/langc --kit --db "$tmp/r24.db" add "$tmp/r24-unexp.lang" >> "$tmp/r24.out" 2>&1; then
  build/langc --db "$tmp/r24.db" export "$tmp/r24ex" > "$tmp/r24ex.out" 2>&1 || r24exrc=$?
  r24fn=$(sqlite3 "$tmp/r24.db" "SELECT lower(hex(hash)) FROM names WHERE name = 'foldN'")
  r24fl=$(sqlite3 "$tmp/r24.db" "SELECT lower(hex(hash)) FROM names WHERE name = 'foldL'")
  r24ok=$(build/langc --kit --db "$tmp/r24.db" rename foldN foldNatRenamed 2>&1) && r24okrc=0 || r24okrc=$?
  r24max=$(awk 'BEGIN { for (i = 0; i < 255; i++) printf "x" }')
  r24maxout=$(build/langc --kit --db "$tmp/r24.db" rename foldNatRenamed "$r24max" 2>&1) && r24maxrc=0 || r24maxrc=$?
  cp "$tmp/r24.db" "$tmp/r24.keep"
  r24inj=$(printf 'x : Unit := unit\ndef y')
  r24bad=$(build/langc --kit --db "$tmp/r24.db" rename foldL "$r24inj" 2>/dev/null) && r24badrc=0 || r24badrc=$?
  r24want_bad=$(printf "$r24f" "$r24fl" 'x : Unit := unit\u000adef y')
  r24over=$(awk 'BEGIN { for (i = 0; i < 256; i++) printf "y" }')
  r24cap=$(awk 'BEGIN { for (i = 0; i < 199; i++) printf "y" }')
  r24lng=$(build/langc --kit --db "$tmp/r24.db" rename foldL "$r24over" 2>/dev/null) && r24lngrc=0 || r24lngrc=$?
  r24want_lng=$(printf "$r24f" "$r24fl" "$r24cap")
  { [ "$r24exrc" = 1 ] && [ -n "$r24fn" ] && [ -n "$r24fl" ] &&
    [ "$r24okrc" = 0 ] && [ "$r24ok" = '{"defs":0,"types":0,"refs":0,"names":1,"repointed":0}' ] &&
    [ "$r24maxrc" = 0 ] && [ "$r24maxout" = '{"defs":0,"types":0,"refs":0,"names":1,"repointed":0}' ] &&
    [ "$(sqlite3 "$tmp/r24.db" "SELECT count(*) FROM names WHERE name = 'foldN'")" = 0 ] &&
    [ "$(sqlite3 "$tmp/r24.db" "SELECT count(*) FROM names WHERE name = 'foldNatRenamed'")" = 0 ] &&
    [ "$(sqlite3 "$tmp/r24.db" "SELECT lower(hex(hash)) FROM names WHERE name = '$r24max'")" = "$r24fn" ] &&
    [ "$(sqlite3 "$tmp/r24.db" "SELECT lower(hex(hash)) FROM names WHERE name = 'foldL'")" = "$r24fl" ] &&
    [ "$r24badrc" = 1 ] && [ "$r24bad" = "$r24want_bad" ] &&
    [ "$r24lngrc" = 1 ] && [ "$r24lng" = "$r24want_lng" ] &&
    cmp -s "$tmp/r24.db" "$tmp/r24.keep"; } ||
    { echo "FAIL o1 rename: ex=$r24exrc ok=$r24okrc/$r24ok max=$r24maxrc bad=$r24badrc/$r24bad long=$r24lngrc"; fail=$((fail + 1)); }
else
  echo "FAIL o1 rename: no sqlite3 CLI or add failed"
  fail=$((fail + 1))
fi
# Row (25): S4 U2 literal DB tags (0x13 Int, 0x14 Text, 0x15 Bytes),
# canonical normal form (-0 == 0, Nat 0 != Int 0, Text "" != Bytes b""),
# and export -> add roundtrip preserving all hashes and names.
dbrows=$((dbrows + 1))
mkdir -p "$tmp/s25dir"
s25tree() {
  sqlite3 "$tmp/s25a.db" "SELECT hex(d.tree) FROM defs d JOIN names n ON d.hash = n.hash WHERE n.name = '$1'" 2>&1
}
{ command -v sqlite3 > /dev/null 2>&1 &&
  build/langc --db "$tmp/s25a.db" add test/db/s4-literals.lang > "$tmp/s25.out" 2>&1 &&
  s25nz=$(s25tree natZero) && s25iz=$(s25tree intZero) && s25inz=$(s25tree intNegZero) &&
  s25te=$(s25tree textEmpty) && s25be=$(s25tree bytesEmpty) &&
  [ "$s25nz" = "040000000000000000" ] &&
  [ "$s25iz" = "130000" ] &&
  [ "$s25inz" = "130000" ] &&
  [ "$s25te" = "1400" ] &&
  [ "$s25be" = "1500" ] &&
  build/langc --db "$tmp/s25a.db" export "$tmp/s25dir" >> "$tmp/s25.out" 2>&1 &&
  build/langc --db "$tmp/s25b.db" add "$tmp/s25dir/program.lang" >> "$tmp/s25.out" 2>&1 &&
  [ "$(e5list "$tmp/s25a.db")" = "$(e5list "$tmp/s25b.db")" ]; } ||
  { echo "FAIL s4 literals db roundtrip: $(head -4 "$tmp/s25.out" 2>&1 | tr '\n' ' ')"; fail=$((fail + 1)); }
# Row (26): S4 U3 B2 collections DB roundtrip (List, ordered Map, Option, Result).
dbrows=$((dbrows + 1))
mkdir -p "$tmp/s26dir"
{ command -v sqlite3 > /dev/null 2>&1 &&
  build/langc --db "$tmp/s26a.db" add test/db/s4-b2.lang > "$tmp/s26.out" 2>&1 &&
  build/langc --db "$tmp/s26a.db" export "$tmp/s26dir" >> "$tmp/s26.out" 2>&1 &&
  build/langc --db "$tmp/s26b.db" add "$tmp/s26dir/program.lang" >> "$tmp/s26.out" 2>&1 &&
  [ "$(e5list "$tmp/s26a.db")" = "$(e5list "$tmp/s26b.db")" ]; } ||
  { echo "FAIL s4 b2 db roundtrip: $(head -4 "$tmp/s26.out" 2>&1 | tr '\n' ' ')"; fail=$((fail + 1)); }
# Row (27): S4 U4 B1 Bytes ops and B3 Text ops DB roundtrip.
dbrows=$((dbrows + 1))
mkdir -p "$tmp/s27dir"
{ command -v sqlite3 > /dev/null 2>&1 &&
  build/langc --db "$tmp/s27a.db" add test/db/s4-b3.lang > "$tmp/s27.out" 2>&1 &&
  build/langc --db "$tmp/s27a.db" export "$tmp/s27dir" >> "$tmp/s27.out" 2>&1 &&
  build/langc --db "$tmp/s27b.db" add "$tmp/s27dir/program.lang" >> "$tmp/s27.out" 2>&1 &&
  [ "$(e5list "$tmp/s27a.db")" = "$(e5list "$tmp/s27b.db")" ]; } ||
  { echo "FAIL s4 b3 db roundtrip: $(head -4 "$tmp/s27.out" 2>&1 | tr '\n' ' ')"; fail=$((fail + 1)); }
# Row (28): S4 U5b B4 Pattern ops, Found and Piece DB roundtrip.
dbrows=$((dbrows + 1))
mkdir -p "$tmp/s28dir"
{ command -v sqlite3 > /dev/null 2>&1 &&
  build/langc --db "$tmp/s28a.db" add test/db/s4-b4.lang > "$tmp/s28.out" 2>&1 &&
  build/langc --db "$tmp/s28a.db" export "$tmp/s28dir" >> "$tmp/s28.out" 2>&1 &&
  build/langc --db "$tmp/s28b.db" add "$tmp/s28dir/program.lang" >> "$tmp/s28.out" 2>&1 &&
  [ "$(e5list "$tmp/s28a.db")" = "$(e5list "$tmp/s28b.db")" ]; } ||
  { echo "FAIL s4 b4 db roundtrip: $(head -4 "$tmp/s28.out" 2>&1 | tr '\n' ' ')"; fail=$((fail + 1)); }
# Row (29): S4 U6 B10 Sha256Digest, hex and base64 DB roundtrip.
dbrows=$((dbrows + 1))
mkdir -p "$tmp/s29dir"
{ command -v sqlite3 > /dev/null 2>&1 &&
  build/langc --db "$tmp/s29a.db" add test/db/s4-b10.lang > "$tmp/s29.out" 2>&1 &&
  build/langc --db "$tmp/s29a.db" export "$tmp/s29dir" >> "$tmp/s29.out" 2>&1 &&
  build/langc --db "$tmp/s29b.db" add "$tmp/s29dir/program.lang" >> "$tmp/s29.out" 2>&1 &&
  [ "$(e5list "$tmp/s29a.db")" = "$(e5list "$tmp/s29b.db")" ]; } ||
  { echo "FAIL s4 b10 db roundtrip: $(head -4 "$tmp/s29.out" 2>&1 | tr '\n' ' ')"; fail=$((fail + 1)); }
# Row (30): S4 U6 B5 Json, JsonErr and jsonParse DB roundtrip.
dbrows=$((dbrows + 1))
mkdir -p "$tmp/s30dir"
{ command -v sqlite3 > /dev/null 2>&1 &&
  build/langc --db "$tmp/s30a.db" add test/db/s4-b5.lang > "$tmp/s30.out" 2>&1 &&
  build/langc --db "$tmp/s30a.db" export "$tmp/s30dir" >> "$tmp/s30.out" 2>&1 &&
  build/langc --db "$tmp/s30b.db" add "$tmp/s30dir/program.lang" >> "$tmp/s30.out" 2>&1 &&
  [ "$(e5list "$tmp/s30a.db")" = "$(e5list "$tmp/s30b.db")" ]; } ||
  { echo "FAIL s4 b5 db roundtrip: $(head -4 "$tmp/s30.out" 2>&1 | tr '\n' ' ')"; fail=$((fail + 1)); }
# Row (31): S5 U4 Script carriers, pure ops, sums, commands and Entry DB roundtrip.
dbrows=$((dbrows + 1))
mkdir -p "$tmp/s31dir"
{ command -v sqlite3 > /dev/null 2>&1 &&
  build/langc --db "$tmp/s31a.db" add test/db/s5-u4.lang > "$tmp/s31.out" 2>&1 &&
  build/langc --db "$tmp/s31a.db" export "$tmp/s31dir" >> "$tmp/s31.out" 2>&1 &&
  build/langc --db "$tmp/s31b.db" add "$tmp/s31dir/program.lang" >> "$tmp/s31.out" 2>&1 &&
  [ "$(e5list "$tmp/s31a.db")" = "$(e5list "$tmp/s31b.db")" ]; } ||
  { echo "FAIL s5 u4 db roundtrip: $(head -4 "$tmp/s31.out" 2>&1 | tr '\n' ' ')"; fail=$((fail + 1)); }
# Row (32): S5 U5 B6 pure ops, FsStat, FsKind, decoders and B6 commands DB roundtrip.
dbrows=$((dbrows + 1))
mkdir -p "$tmp/s32dir"
{ command -v sqlite3 > /dev/null 2>&1 &&
  build/langc --db "$tmp/s32a.db" add test/db/s5-u5.lang > "$tmp/s32.out" 2>&1 &&
  build/langc --db "$tmp/s32a.db" export "$tmp/s32dir" >> "$tmp/s32.out" 2>&1 &&
  build/langc --db "$tmp/s32b.db" add "$tmp/s32dir/program.lang" >> "$tmp/s32.out" 2>&1 &&
  [ "$(e5list "$tmp/s32a.db")" = "$(e5list "$tmp/s32b.db")" ]; } ||
  { echo "FAIL s5 u5 db roundtrip: $(head -4 "$tmp/s32.out" 2>&1 | tr '\n' ' ')"; fail=$((fail + 1)); }
# Row (33): S5 U6 B7 CmdSpec, pure ops, ProcResult, decoder and B7 commands DB roundtrip.
dbrows=$((dbrows + 1))
mkdir -p "$tmp/s33dir"
{ command -v sqlite3 > /dev/null 2>&1 &&
  build/langc --db "$tmp/s33a.db" add test/db/s5-u6.lang > "$tmp/s33.out" 2>&1 &&
  build/langc --db "$tmp/s33a.db" export "$tmp/s33dir" >> "$tmp/s33.out" 2>&1 &&
  build/langc --db "$tmp/s33b.db" add "$tmp/s33dir/program.lang" >> "$tmp/s33.out" 2>&1 &&
  [ "$(e5list "$tmp/s33a.db")" = "$(e5list "$tmp/s33b.db")" ]; } ||
  { echo "FAIL s5 u6 db roundtrip: $(head -4 "$tmp/s33.out" 2>&1 | tr '\n' ' ')"; fail=$((fail + 1)); }
# Row (34): S5 U7 readStdin command and respStdin decoder DB roundtrip.
dbrows=$((dbrows + 1))
mkdir -p "$tmp/s34dir"
{ command -v sqlite3 > /dev/null 2>&1 &&
  build/langc --db "$tmp/s34a.db" add test/db/s5-u7.lang > "$tmp/s34.out" 2>&1 &&
  build/langc --db "$tmp/s34a.db" export "$tmp/s34dir" >> "$tmp/s34.out" 2>&1 &&
  build/langc --db "$tmp/s34b.db" add "$tmp/s34dir/program.lang" >> "$tmp/s34.out" 2>&1 &&
  [ "$(e5list "$tmp/s34a.db")" = "$(e5list "$tmp/s34b.db")" ]; } ||
  { echo "FAIL s5 u7 db roundtrip: $(head -4 "$tmp/s34.out" 2>&1 | tr '\n' ' ')"; fail=$((fail + 1)); }
# Row (35): S5 U8 B11 HttpReq, HttpResp, TrustAnchors, pure ops, HttpErr, TrustErr, decoders and B11 commands DB roundtrip.
dbrows=$((dbrows + 1))
mkdir -p "$tmp/s35dir"
{ command -v sqlite3 > /dev/null 2>&1 &&
  build/langc --db "$tmp/s35a.db" add test/db/s5-u8.lang > "$tmp/s35.out" 2>&1 &&
  build/langc --db "$tmp/s35a.db" export "$tmp/s35dir" >> "$tmp/s35.out" 2>&1 &&
  build/langc --db "$tmp/s35b.db" add "$tmp/s35dir/program.lang" >> "$tmp/s35.out" 2>&1 &&
  [ "$(e5list "$tmp/s35a.db")" = "$(e5list "$tmp/s35b.db")" ]; } ||
  { echo "FAIL s5 u8 db roundtrip: $(head -4 "$tmp/s35.out" 2>&1 | tr '\n' ' ')"; fail=$((fail + 1)); }
echo "db rows: $dbrows checked"

# S5 run vectors (design sections 3.2, 3.3, 5.5, 7.1 to 7.4).
# Check entry lines printed by `langc check` (final peak constants verified in U7; arena raised to 2 GiB 2026-12-23).
run_check_files=0
for rfile in test/run/*.lang test/run/peak/*.lang; do
  status=0
  build/langc check "$rfile" >"$tmp/rcheck.out" 2>"$tmp/rcheck.err" || status=$?
  run_check_files=$((run_check_files + 1))
  if [ "$status" -ne 0 ] || [ "$(tail -n 1 "$tmp/rcheck.out")" != "ok" ]; then
    echo "FAIL run check $rfile: exit $status $(head -n 1 "$tmp/rcheck.err")"
    fail=$((fail + 1))
  else
    r_bad=$(awk '$0 != "ok" && $0 !~ /^entry [A-Za-z0-9_]+ budget=[0-9]+ cleanup=[0-9]+ peak=[0-9]+$/ && $0 !~ /^serve [A-Za-z0-9_]+ budget=[0-9]+ cleanup=[0-9]+ statecap=[0-9]+ peak=[0-9]+$/ { print; exit 1 }' "$tmp/rcheck.out" || true)
    if [ -n "$r_bad" ]; then
      echo "FAIL run check $rfile: bad entry line: $r_bad"
      fail=$((fail + 1))
    fi
  fi
done
# Verify cleanup cap (500 -> 256) and entry line format on test/run/env.lang.
build/langc check test/run/env.lang >"$tmp/envcheck.out" 2>/dev/null || true
if ! rg -q '^entry hello budget=0 cleanup=0 peak=2182820994$' "$tmp/envcheck.out" ||
   ! rg -q '^entry stderrClosed budget=0 cleanup=256 peak=2182820994$' "$tmp/envcheck.out"; then
  echo "FAIL run check entry lines on test/run/env.lang"
  fail=$((fail + 1))
fi
# S7 U3 (Q-S7-3 (a), Q-S7-11 (a)): verify serve check lines, cleanup cap
# (300 -> 256), frameLines and frameChunks, boundary budgets, and source-order
# interleaving with entry lines on test/check/serve-lines.lang.
status=0
build/langc check test/check/serve-lines.lang >"$tmp/servecheck.out" 2>"$tmp/servecheck.err" || status=$?
serve_want=$(cat <<'EOF'
entry firstEntry budget=128 cleanup=0 peak=2182821122
serve lineServe budget=4096 cleanup=8 statecap=512 peak=2182825090
entry midEntry budget=0 cleanup=256 peak=2182820994
serve chunkServe budget=64 cleanup=256 statecap=32 peak=2182821058
serve minServe budget=2 cleanup=0 statecap=0 peak=2182820996
serve maxServe budget=1073741824 cleanup=256 statecap=0 peak=3256562818
ok
EOF
)
if [ "$status" -ne 0 ] ||
   ! rg -q '^serve lineServe budget=4096 cleanup=8 statecap=512 peak=2182825090$' "$tmp/servecheck.out" ||
   ! rg -q '^serve chunkServe budget=64 cleanup=256 statecap=32 peak=2182821058$' "$tmp/servecheck.out" ||
   [ "$(cat "$tmp/servecheck.out")" != "$serve_want" ]; then
  echo "FAIL check serve lines on test/check/serve-lines.lang (exit $status): $(tr '\n' '|' <"$tmp/servecheck.out") $(head -n 1 "$tmp/servecheck.err")"
  fail=$((fail + 1))
fi

# Verify langc run start refusals give exit 126 (usage, IO, check refusal).
status=0
build/langc run test/run/env.lang >/dev/null 2>&1 || status=$?
[ "$status" -eq 126 ] || { echo "FAIL run usage exit: want 126, got $status"; fail=$((fail + 1)); }
status=0
build/langc run test/run/no-such-file.lang foo >/dev/null 2>&1 || status=$?
[ "$status" -eq 126 ] || { echo "FAIL run IO exit: want 126, got $status"; fail=$((fail + 1)); }
status=0
build/langc run test/check/entry-budget-over.lang tooBig >/dev/null 2>&1 || status=$?
[ "$status" -eq 126 ] || { echo "FAIL run check refusal exit: want 126, got $status"; fail=$((fail + 1)); }
# Verify the hidden --engine eval flag (S6 U4, Q-S6-7 (a)) keeps run output and exit byte equal,
# and an unknown engine is a usage fault: exit 126 for run, exit 2 for check.
status=0
build/langc run test/run/env.lang argvEcho one -two --three </dev/null >"$tmp/engine-default" 2>&1 || status=$?
estatus=0
build/langc --engine eval run test/run/env.lang argvEcho one -two --three </dev/null >"$tmp/engine-eval" 2>&1 || estatus=$?
if [ "$status" -ne "$estatus" ] || ! cmp -s "$tmp/engine-default" "$tmp/engine-eval"; then echo "FAIL run --engine eval: output or exit differs ($status vs $estatus)"; fail=$((fail + 1)); fi
status=0
build/langc --engine nope run test/run/env.lang argvEcho </dev/null >/dev/null 2>&1 || status=$?
[ "$status" -eq 126 ] || { echo "FAIL run --engine nope exit: want 126, got $status"; fail=$((fail + 1)); }
status=0
build/langc --engine nope check test/run/env.lang >/dev/null 2>&1 || status=$?
[ "$status" -eq 2 ] || { echo "FAIL check --engine nope exit: want 2, got $status"; fail=$((fail + 1)); }

# Verify every expected stdout file in test/run/out/ has a row in test/run/expect.tsv,
# and every non-none arm row in test/run/arms.tsv matches test/run/expect.tsv.
for rout in test/run/out/*.txt; do
  rbase=$(basename "$rout" .txt)
  if ! awk -F '\t' -v v="$rbase" '$0 !~ /^#/ && NF >= 1 && $1 == v { found=1 } END { exit !found }' test/run/expect.tsv; then
    echo "FAIL run expect.tsv: missing row for test/run/out/$rbase.txt"
    fail=$((fail + 1))
  fi
done
# Arm-table gate row (S5 U9, design section 7.1): reads the 8 sums and Capped
# count from domain/domain.lang, runner codes from src/run/codes.h, and verifies
# test/run/arms.tsv against test/run/expect.tsv and test/run/out/.
awk '
BEGIN {
  sums["FsErr"] = 1; sums["StdioErr"] = 1; sums["ProcResult"] = 1
  sums["HttpErr"] = 1; sums["TrustErr"] = 1; sums["Iso8601Err"] = 1
  sums["Interrupt"] = 1; sums["Capped"] = 1
  cap_want = 0; cap_got = 0; seen_script = 0; code_count = 0
  req_arm_count = 0; arm_rows = 0; errs = 0
}
function bad(msg) {
  print "FAIL arm table: " msg
  errs++
}
FILENAME == ARGV[1] {
  if ($1 == "family" && ($2 in sums)) {
    sum = $2
    seen_sum[sum] = 1
    if (index($0, ":=") == 0) {
      bad("family line for " sum " has no :=")
      next
    }
    rhs = $0
    sub(/^[^=]*:= */, "", rhs)
    n = split(rhs, parts, / *\| */)
    for (i = 1; i <= n; i++) {
      tok = parts[i]
      sub(/^[ \t]+/, "", tok)
      sub(/[ \t].*$/, "", tok)
      if (tok !~ /^[A-Za-z][A-Za-z0-9_]*$/) {
        bad("bad constructor token [" tok "] in family " sum)
        continue
      }
      valid_arm[sum, tok] = 1
      if (sum != "Capped") {
        req_arm[sum, tok] = 1
        req_arm_count++
      }
    }
  } else if ($1 == "family" && $2 == "Script") {
    seen_script = 1
    s = $0
    while (match(s, /(^|[^A-Za-z0-9_])Capped([^A-Za-z0-9_]|$)/)) {
      cap_want++
      s = substr(s, RSTART + RLENGTH - 1)
    }
  }
  next
}
FILENAME == ARGV[2] {
  if ($0 ~ /^RUN_CODE\(/) {
    c = $0
    sub(/^RUN_CODE\(/, "", c)
    sub(/,.*$/, "", c)
    gsub(/[ \t]/, "", c)
    if (c !~ /^RUN_[A-Z0-9_]+$/) {
      bad("bad RUN_CODE name [" c "] in src/run/codes.h")
    } else {
      valid_code[c] = 1
      req_code[c] = 1
      code_count++
    }
  }
  next
}
FILENAME == ARGV[3] {
  if ($0 == "" || $0 ~ /^#/) next
  nf = split($0, f, "\t")
  if (nf != 10) next
  exp_file[f[1]] = f[2]
  exp_bin[f[1]] = f[3]
  exp_fault[f[1]] = f[4]
  exp_err[f[1]] = f[9]
  next
}
FILENAME == ARGV[4] {
  if ($0 == "" || $0 ~ /^#/) next
  nf = split($0, a, "\t")
  if (nf != 8) {
    bad("arms.tsv line " FNR " has " nf " columns (want 8)")
    next
  }
  for (i = 1; i <= 8; i++) {
    if (a[i] == "") {
      bad("arms.tsv line " FNR " has empty column " i)
      next
    }
  }
  a_sum = a[1]; a_arm = a[2]; a_cmd = a[3]; a_unit = a[4]
  a_file = a[5]; a_vec = a[6]; a_fix = a[7]; a_spec = a[8]
  arm_rows++
  key = a_sum SUBSEP a_arm SUBSEP a_cmd
  if (key in seen_key) {
    bad("duplicate key " a_sum "/" a_arm "/" a_cmd)
  } else {
    seen_key[key] = 1
  }
  if (a_sum == "RunCode") {
    if (!(a_arm in valid_code)) {
      bad("unknown runner code " a_arm)
    } else {
      got_code[a_arm]++
    }
  } else if (a_sum in sums) {
    if (!((a_sum SUBSEP a_arm) in valid_arm)) {
      bad("unknown arm " a_sum "/" a_arm)
    } else if (a_sum == "Capped") {
      if (a_arm == "capOver") cap_got++
    } else {
      got_arm[a_sum, a_arm]++
    }
  } else {
    bad("unknown sum " a_sum)
  }
  if (a_fix == "none") {
    if (!(a_sum == "RunCode" && a_arm == "RUN_INTERNAL")) {
      bad("disallowed none fixture for " a_sum "/" a_arm)
    }
  } else if (a_fix == "real" || a_fix == "fault" || a_fix == "pure") {
    if (!(a_vec in exp_file) || exp_file[a_vec] != a_file) {
      bad("missing expect.tsv row for " a_sum "/" a_arm " (" a_vec " in " a_file ")")
    } else {
      if (a_fix == "fault") {
        if (a_spec == "-" || exp_bin[a_vec] != "langc-fault" || exp_fault[a_vec] != a_spec) {
          bad("expect.tsv bin/fault mismatch for " a_sum "/" a_arm " (" a_vec "): want langc-fault/" a_spec ", got " exp_bin[a_vec] "/" exp_fault[a_vec])
        }
      } else {
        if (a_spec != "-" || exp_bin[a_vec] != "langc" || exp_fault[a_vec] != "-") {
          bad("expect.tsv bin/fault mismatch for " a_sum "/" a_arm " (" a_vec "): want langc/-, got " exp_bin[a_vec] "/" exp_fault[a_vec])
        }
      }
      if (a_sum == "RunCode" && exp_err[a_vec] != a_arm) {
        bad("expect.tsv err mismatch for RunCode/" a_arm " (" a_vec "): got " exp_err[a_vec])
      }
    }
    if (a_sum != "RunCode") {
      outpath = "test/run/out/" a_vec ".txt"
      found_line = 0
      while ((rc = (getline oline < outpath)) > 0) {
        if (oline == a_arm) found_line = 1
      }
      close(outpath)
      if (rc < 0 || !found_line) {
        bad(outpath " lacks arm line " a_arm)
      }
    }
  } else {
    bad("unknown fixture " a_fix " for " a_sum "/" a_arm)
  }
}
END {
  for (s in sums) {
    if (!(s in seen_sum)) bad("missing family " s " in domain/domain.lang")
  }
  if (!seen_script) bad("missing family Script in domain/domain.lang")
  if (cap_want <= 0) bad("no Capped commands found in family Script")
  if (code_count <= 0) bad("no RUN_CODE entries found in src/run/codes.h")
  for (k in req_arm) {
    if (!(k in got_arm)) {
      split(k, p, SUBSEP)
      bad("missing row for " p[1] "/" p[2])
    }
  }
  if (cap_got != cap_want) {
    bad("Capped capOver row count: want " cap_want ", got " cap_got)
  }
  for (c in req_code) {
    if (!(c in got_code)) {
      bad("missing RunCode row for " c)
    }
  }
  print "arm table: " arm_rows " checked (" req_arm_count " arms, " cap_got " capOver, " code_count " codes)"
  exit (errs > 0 ? 1 : 0)
}
' domain/domain.lang src/run/codes.h test/run/expect.tsv test/run/arms.tsv >"$tmp/armtable.out" || true
cat "$tmp/armtable.out"
arm_fails=$(rg -c '^FAIL arm table:' "$tmp/armtable.out" || echo 0)
fail=$((fail + arm_fails))
if ! rg -q '^arm table:' "$tmp/armtable.out"; then
  echo "FAIL arm table: checker did not finish"
  fail=$((fail + 1))
fi

# Verify monad law pairs have identical expected stdout files.
for rpair in "lawLeftA:lawLeftB" "lawRightA:lawRightB" "lawAssocA:lawAssocB" "lawMapA:lawMapB"; do
  ra=${rpair%%:*}
  rb=${rpair#*:}
  if ! cmp -s "test/run/out/$ra.txt" "test/run/out/$rb.txt"; then
    echo "FAIL run law pair: $ra and $rb expected outputs differ"
    fail=$((fail + 1))
  fi
done

fixture_ok=0
fixture_plain=""
fixture_tls=""
if [ -x build/test/http-fixture ]; then
  build/test/http-fixture >"$tmp/fixture.ports" 2>"$tmp/fixture.err" &
  fixture_pid=$!
  fixture_wait=0
  while [ ! -s "$tmp/fixture.ports" ] && [ "$fixture_wait" -lt 50 ]; do
    kill -0 "$fixture_pid" 2>/dev/null || break
    sleep 0.1
    fixture_wait=$((fixture_wait + 1))
  done
  if [ -s "$tmp/fixture.ports" ] && read -r fixture_plain fixture_tls <"$tmp/fixture.ports"; then
    case "$fixture_plain:$fixture_tls" in
      *[!0-9:]*|:|*:) ;;
      *)
        if [ -n "$fixture_plain" ] && [ -n "$fixture_tls" ]; then
          fixture_ok=1
        fi
        ;;
    esac
  fi
  if [ "$fixture_ok" -ne 1 ]; then
    echo "FAIL run http-fixture: did not print ports within 5s ($(head -n 1 "$tmp/fixture.err" 2>/dev/null || true))"
    fail=$((fail + 1))
  fi
else
  echo "FAIL run http-fixture: build/test/http-fixture is missing"
  fail=$((fail + 1))
fi

run_vecs=0
run_peaks=0
# S6 U6 (Q-S6-7 (a), Q-S6-12 (a)): each vector runs on the default engine
# (native) and on --engine eval. Stdout, stderr (without the time -l lines)
# and exit must be byte equal; when either engine gives EVAL_FUEL or
# EVAL_DEPTH, the codes and the exits must be equal. test/run/limits.lang
# runStuck is the one eval-only row: native refuses it (126 NATIVE_REFUSE_KAN).
run_both=0
run_engine_mismatches=0
run_kan=0
run_built_ok=0
run_built_refuse=0
run_built_mismatches=0
run_built_peaks=0
# S6 U8 (Q-S6-8 (a)): strict UBSan runtime archives for standalone run vectors.
# Reuse the 9 RT_FRONT objects from $tmp/ne_ubobj; omit shim.o from the clean
# archive because shim.c has no symbols without ERRAND_FAULT_SHIM (D5).
run_c99_ub_ok=0
run_ubsan_ok=0
run_ubsan_reports=0
run_ubsan_mismatches=0
run_ub_flags="${ne_ub_flags:--std=c99 -fsanitize=undefined,integer -fno-sanitize=unsigned-integer-overflow,unsigned-shift-base -fno-sanitize-recover=all}"
run_ub_ready=1
mkdir -p "$tmp/run_ubobj/clean" "$tmp/run_ubobj/fault"
run_ub_front_objs=""
for r_fsrc in src/front/base.c src/front/bigint.c src/front/crypto.c src/front/json.c src/front/script.c src/front/pattern_core.c src/front/pattern.c src/front/ops.c src/front/eval.c; do
  r_fobj="$tmp/ne_ubobj/$(basename "$r_fsrc" .c).o"
  if [ ! -f "$r_fobj" ]; then
    mkdir -p "$tmp/ne_ubobj"
    if ! clang $run_ub_flags -O0 -Isrc -Ivendor/bearssl/inc -c "$r_fsrc" -o "$r_fobj" 2>"$tmp/run_ub_rt.err"; then
      echo "FAIL run ubsan rt $r_fsrc: $(head -n 1 "$tmp/run_ub_rt.err")"
      run_ub_ready=0
      fail=$((fail + 1))
      break
    fi
  fi
  run_ub_front_objs="$run_ub_front_objs $r_fobj"
done
if [ "$run_ub_ready" -eq 1 ]; then
  if ! clang $run_ub_flags -O0 -Isrc -Ivendor/bearssl/inc -c src/run/rt_main.c -o "$tmp/run_ubobj/rt_main.o" 2>"$tmp/run_ub_rt.err"; then
    echo "FAIL run ubsan rt src/run/rt_main.c: $(head -n 1 "$tmp/run_ub_rt.err")"
    run_ub_ready=0
    fail=$((fail + 1))
  fi
fi
run_ub_clean_objs=""
run_ub_fault_objs=""
if [ "$run_ub_ready" -eq 1 ]; then
  for r_rsrc in src/run/run.c src/run/world.c src/run/state_copy.c src/run/shim.c src/run/cmd_env.c src/run/cmd_fs.c src/run/cmd_proc.c src/run/cmd_http.c; do
    r_rbase=$(basename "$r_rsrc" .c)
    if [ "$r_rbase" != "shim" ]; then
      r_cobj="$tmp/run_ubobj/clean/$r_rbase.o"
      if ! clang $run_ub_flags -O0 -Isrc -Ivendor/bearssl/inc -c "$r_rsrc" -o "$r_cobj" 2>"$tmp/run_ub_rt.err"; then
        echo "FAIL run ubsan rt clean $r_rsrc: $(head -n 1 "$tmp/run_ub_rt.err")"
        run_ub_ready=0
        fail=$((fail + 1))
        break
      fi
      run_ub_clean_objs="$run_ub_clean_objs $r_cobj"
    fi
    r_fobj="$tmp/run_ubobj/fault/$r_rbase.o"
    if ! clang $run_ub_flags -O0 -DERRAND_FAULT_SHIM=1 -Isrc -Ivendor/bearssl/inc -c "$r_rsrc" -o "$r_fobj" 2>"$tmp/run_ub_rt.err"; then
      echo "FAIL run ubsan rt fault $r_rsrc: $(head -n 1 "$tmp/run_ub_rt.err")"
      run_ub_ready=0
      fail=$((fail + 1))
      break
    fi
    run_ub_fault_objs="$run_ub_fault_objs $r_fobj"
  done
fi
if [ "$run_ub_ready" -eq 1 ]; then
  rm -f "$tmp/run_ubobj/librt-ubsan.a" "$tmp/run_ubobj/librt-fault-ubsan.a"
  if ! ar rcs "$tmp/run_ubobj/librt-ubsan.a" "$tmp/run_ubobj/rt_main.o" $run_ub_clean_objs $run_ub_front_objs 2>"$tmp/run_ub_rt.err" ||
     ! ar rcs "$tmp/run_ubobj/librt-fault-ubsan.a" "$tmp/run_ubobj/rt_main.o" $run_ub_fault_objs $run_ub_front_objs 2>>"$tmp/run_ub_rt.err"; then
    echo "FAIL run ubsan ar: $(head -n 1 "$tmp/run_ub_rt.err")"
    run_ub_ready=0
    fail=$((fail + 1))
  elif [ -s "$tmp/run_ub_rt.err" ]; then
    echo "FAIL run ubsan ar warning: $(head -n 1 "$tmp/run_ub_rt.err")"
    run_ub_ready=0
    fail=$((fail + 1))
  fi
fi
while IFS='	' read -r r_vec r_file r_bin r_fault r_env r_stdio r_args r_exit r_err r_flags; do
  case "$r_vec" in ''|'#'*) continue ;; esac
  run_vecs=$((run_vecs + 1))
  r_want="test/run/out/$r_vec.txt"
  if [ ! -f "$r_want" ]; then
    echo "FAIL run $r_vec: missing $r_want"
    fail=$((fail + 1))
    continue
  fi
  r_is_net=0
  r_is_peak=0
  r_time=""
  case ",$r_flags," in
    *,net,*) r_is_net=1 ;;
  esac
  case ",$r_flags," in
    *,peak,*) r_is_peak=1; r_time="/usr/bin/time -l" ;;
  esac
  if [ "$r_is_net" -eq 1 ] && [ "$fixture_ok" -ne 1 ]; then
    echo "FAIL run $r_vec: http-fixture did not start"
    fail=$((fail + 1))
    continue
  fi
  if [ "$r_args" != "-" ]; then
    while :; do
      case "$r_args" in
        *'{PLAIN}'*) r_args=${r_args%%'{PLAIN}'*}${fixture_plain}${r_args#*'{PLAIN}'} ;;
        *'{TLS}'*) r_args=${r_args%%'{TLS}'*}${fixture_tls}${r_args#*'{TLS}'} ;;
        *) break ;;
      esac
    done
  fi
  r_kan=0
  case "$r_file:$r_vec" in
    test/run/limits.lang:runStuck) r_kan=1; run_kan=$((run_kan + 1)) ;;
  esac
  for r_eng in native eval; do
  r_eflag=""
  r_wexit=$r_exit
  r_werr=$r_err
  if [ "$r_eng" = "eval" ]; then
    r_eflag="--engine eval"
  elif [ "$r_kan" -eq 1 ]; then
    r_wexit=126
    r_werr=NATIVE_REFUSE_KAN
  fi
  r_tmp="$PWD/build/run-tmp-$r_vec"
  rm -rf "$r_tmp"
  mkdir -p "$r_tmp"
  r_status=0
  (
    export TMPDIR="$r_tmp"
    if [ "$r_fault" != "-" ]; then
      export ERRAND_FAULT="$r_fault"
    else
      unset ERRAND_FAULT
    fi
    if [ "$r_env" != "-" ]; then
      r_old_ifs="$IFS"
      IFS=';'
      for r_ev in $r_env; do
        case "$r_ev" in
          !*) unset "${r_ev#!}" ;;
          *=*) export "$r_ev" ;;
        esac
      done
      IFS="$r_old_ifs"
    fi
    set -f
    if [ "$r_args" = "-" ]; then
      set --
    else
      set -- $r_args
    fi
    set +f
    case "$r_stdio" in
      -) exec $r_time "build/$r_bin" $r_eflag run "$r_file" "$r_vec" "$@" >"$tmp/run.out" 2>"$tmp/run.err" ;;
      err=closed) : >"$tmp/run.err"; exec $r_time "build/$r_bin" $r_eflag run "$r_file" "$r_vec" "$@" >"$tmp/run.out" 2>&- ;;
      out=closed) : >"$tmp/run.out"; exec $r_time "build/$r_bin" $r_eflag run "$r_file" "$r_vec" "$@" 1>&- 2>"$tmp/run.err" ;;
      in=closed) exec $r_time "build/$r_bin" $r_eflag run "$r_file" "$r_vec" "$@" <&- >"$tmp/run.out" 2>"$tmp/run.err" ;;
      in=*) exec $r_time "build/$r_bin" $r_eflag run "$r_file" "$r_vec" "$@" <"${r_stdio#in=}" >"$tmp/run.out" 2>"$tmp/run.err" ;;
      *) echo "FAIL run $r_vec: bad stdio spec $r_stdio" >&2; exit 99 ;;
    esac
  ) || r_status=$?
  if [ "$r_status" -ne "$r_wexit" ]; then
    echo "FAIL run $r_vec ($r_eng): want exit $r_wexit, got $r_status ($(head -n 1 "$tmp/run.err"))"
    fail=$((fail + 1))
  elif ! cmp -s "$tmp/run.out" "$r_want"; then
    echo "FAIL run $r_vec ($r_eng): stdout mismatch against $r_want"
    fail=$((fail + 1))
  elif [ "$r_werr" != "-" ] && ! rg -q "^langc: $r_werr:" "$tmp/run.err"; then
    echo "FAIL run $r_vec ($r_eng): want stderr langc: $r_werr:, got $(head -n 1 "$tmp/run.err")"
    fail=$((fail + 1))
  fi
  cp "$tmp/run.out" "$tmp/run.$r_eng.out"
  awk '/^ *[0-9.]+ real / { exit } { print }' "$tmp/run.err" >"$tmp/run.$r_eng.err"
  if [ "$r_eng" = "native" ]; then r_nst=$r_status; else r_est=$r_status; fi
  if [ "$r_is_peak" -eq 1 ]; then
    run_peaks=$((run_peaks + 1))
    r_rss=$(awk '/maximum resident set size/ && $1 ~ /^[0-9]+$/ { print $1; exit }' "$tmp/run.err")
    r_peak=$(build/langc check "$r_file" 2>/dev/null | awk -v v="$r_vec" '($1 == "entry" || $1 == "serve") && $2 == v { for (i = 3; i <= NF; i++) if ($i ~ /^peak=[0-9]+$/) { sub(/^peak=/, "", $i); print $i; exit } }')
    if [ -z "$r_rss" ] || [ -z "$r_peak" ]; then
      echo "FAIL run $r_vec: peak check missing rss=[$r_rss] peak=[$r_peak]"
      fail=$((fail + 1))
    elif [ "$r_rss" -gt "$r_peak" ]; then
      echo "FAIL run $r_vec: peak RSS $r_rss exceeds bound $r_peak"
      fail=$((fail + 1))
    fi
  fi
  case ",$r_flags," in
    *,leaves,*) ;;
    *)
      if [ -n "$(ls -A "$r_tmp")" ]; then
        echo "FAIL run $r_vec: left files in TMPDIR"
        fail=$((fail + 1))
      fi
      ;;
  esac
  rm -rf "$r_tmp"
  done
  if [ "$r_kan" -eq 0 ]; then
    run_both=$((run_both + 1))
    r_nc=$(awk '/^langc: [A-Z_0-9]+:/ { sub(/^langc: /, ""); sub(/:.*/, ""); print; exit }' "$tmp/run.native.err")
    r_ec=$(awk '/^langc: [A-Z_0-9]+:/ { sub(/^langc: /, ""); sub(/:.*/, ""); print; exit }' "$tmp/run.eval.err")
    r_same=0
    case "$r_nc:$r_ec" in
      EVAL_FUEL:*|EVAL_DEPTH:*|*:EVAL_FUEL|*:EVAL_DEPTH)
        if [ "$r_nst" -eq "$r_est" ] && [ "$r_nc" = "$r_ec" ]; then r_same=1; fi ;;
      *)
        if [ "$r_nst" -eq "$r_est" ] && cmp -s "$tmp/run.native.out" "$tmp/run.eval.out" && cmp -s "$tmp/run.native.err" "$tmp/run.eval.err"; then r_same=1; fi ;;
    esac
    if [ "$r_same" -ne 1 ]; then
      run_engine_mismatches=$((run_engine_mismatches + 1))
      echo "FAIL run engines $r_vec: native=($r_nst|$(head -n 1 "$tmp/run.native.err")) eval=($r_est|$(head -n 1 "$tmp/run.eval.err"))"
      fail=$((fail + 1))
    fi
  fi
  # S6 U7 (Q-S6-13 (a), Q-S6-14 (a)): built standalone exe passes the run vector.
  rm -f "$tmp/run-exe"
  if [ "$r_file:$r_vec" = "test/run/limits.lang:runStuck" ]; then
    r_bstatus=0
    build/langc build "$r_file" "$r_vec" -o "$tmp/run-exe" >"$tmp/run.bout" 2>"$tmp/run.berr" || r_bstatus=$?
    if [ "$r_bstatus" -ne 1 ] || ! rg -q '^langc: NATIVE_REFUSE_KAN:' "$tmp/run.berr" || [ -e "$tmp/run-exe" ]; then
      echo "FAIL run built $r_vec: want exit 1 NATIVE_REFUSE_KAN and no output, got $r_bstatus ($(head -n 1 "$tmp/run.berr"))"
      fail=$((fail + 1))
    else
      run_built_refuse=$((run_built_refuse + 1))
    fi
  elif [ "$r_file:$r_vec" = "test/run/env.lang:runNoEntry" ]; then
    r_bstatus=0
    build/langc build "$r_file" "$r_vec" -o "$tmp/run-exe" >"$tmp/run.bout" 2>"$tmp/run.berr" || r_bstatus=$?
    if [ "$r_bstatus" -ne 1 ] || ! rg -q '^langc: RUN_ENTRY:' "$tmp/run.berr" || [ -e "$tmp/run-exe" ]; then
      echo "FAIL run built $r_vec: want exit 1 RUN_ENTRY and no output, got $r_bstatus ($(head -n 1 "$tmp/run.berr"))"
      fail=$((fail + 1))
    else
      run_built_refuse=$((run_built_refuse + 1))
    fi
  else
    r_bstatus=0
    "build/$r_bin" build "$r_file" "$r_vec" -o "$tmp/run-exe" >"$tmp/run.bout" 2>"$tmp/run.berr" || r_bstatus=$?
    if [ "$r_bstatus" -ne 0 ] || [ ! -x "$tmp/run-exe" ]; then
      echo "FAIL run built $r_vec: build failed exit $r_bstatus ($(head -n 1 "$tmp/run.berr"))"
      fail=$((fail + 1))
    else
      r_tmp="$PWD/build/run-tmp-$r_vec"
      rm -rf "$r_tmp"
      mkdir -p "$r_tmp"
      r_status=0
      (
        export TMPDIR="$r_tmp"
        if [ "$r_fault" != "-" ]; then
          export ERRAND_FAULT="$r_fault"
        else
          unset ERRAND_FAULT
        fi
        if [ "$r_env" != "-" ]; then
          r_old_ifs="$IFS"
          IFS=';'
          for r_ev in $r_env; do
            case "$r_ev" in
              !*) unset "${r_ev#!}" ;;
              *=*) export "$r_ev" ;;
            esac
          done
          IFS="$r_old_ifs"
        fi
        set -f
        if [ "$r_args" = "-" ]; then
          set --
        else
          set -- $r_args
        fi
        set +f
        case "$r_stdio" in
          -) exec $r_time "$tmp/run-exe" "$@" >"$tmp/run.out" 2>"$tmp/run.err" ;;
          err=closed) : >"$tmp/run.err"; exec $r_time "$tmp/run-exe" "$@" >"$tmp/run.out" 2>&- ;;
          out=closed) : >"$tmp/run.out"; exec $r_time "$tmp/run-exe" "$@" 1>&- 2>"$tmp/run.err" ;;
          in=closed) exec $r_time "$tmp/run-exe" "$@" <&- >"$tmp/run.out" 2>"$tmp/run.err" ;;
          in=*) exec $r_time "$tmp/run-exe" "$@" <"${r_stdio#in=}" >"$tmp/run.out" 2>"$tmp/run.err" ;;
          *) echo "FAIL run built $r_vec: bad stdio spec $r_stdio" >&2; exit 99 ;;
        esac
      ) || r_status=$?
      r_bok=1
      awk '/^ *[0-9.]+ real / { exit } { print }' "$tmp/run.err" >"$tmp/run.built.err"
      if [ "$r_status" -ne "$r_exit" ]; then
        echo "FAIL run built $r_vec: want exit $r_exit, got $r_status ($(head -n 1 "$tmp/run.built.err"))"
        fail=$((fail + 1))
        r_bok=0
      elif ! cmp -s "$tmp/run.out" "$r_want"; then
        echo "FAIL run built $r_vec: stdout mismatch against $r_want"
        fail=$((fail + 1))
        r_bok=0
      elif [ "$r_err" != "-" ] && ! rg -q "^langc: $r_err:" "$tmp/run.built.err"; then
        echo "FAIL run built $r_vec: want stderr langc: $r_err:, got $(head -n 1 "$tmp/run.built.err")"
        fail=$((fail + 1))
        r_bok=0
      fi
      r_bc=$(awk '/^langc: [A-Z_0-9]+:/ { sub(/^langc: /, ""); sub(/:.*/, ""); print; exit }' "$tmp/run.built.err")
      r_bsame=0
      case "$r_bc:$r_nc" in
        EVAL_FUEL:*|EVAL_DEPTH:*|*:EVAL_FUEL|*:EVAL_DEPTH)
          if [ "$r_status" -eq "$r_nst" ] && [ "$r_bc" = "$r_nc" ]; then r_bsame=1; fi ;;
        *)
          if [ "$r_status" -eq "$r_nst" ] && cmp -s "$tmp/run.out" "$tmp/run.native.out" && cmp -s "$tmp/run.built.err" "$tmp/run.native.err"; then r_bsame=1; fi ;;
      esac
      if [ "$r_bsame" -ne 1 ]; then
        run_built_mismatches=$((run_built_mismatches + 1))
        echo "FAIL run built parity $r_vec: built=($r_status|$(head -n 1 "$tmp/run.built.err")) native=($r_nst|$(head -n 1 "$tmp/run.native.err"))"
        fail=$((fail + 1))
        r_bok=0
      fi
      if [ "$r_is_peak" -eq 1 ]; then
        run_built_peaks=$((run_built_peaks + 1))
        r_rss=$(awk '/maximum resident set size/ && $1 ~ /^[0-9]+$/ { print $1; exit }' "$tmp/run.err")
        if [ -z "$r_rss" ] || [ -z "$r_peak" ]; then
          echo "FAIL run built $r_vec: peak check missing rss=[$r_rss] peak=[$r_peak]"
          fail=$((fail + 1))
          r_bok=0
        elif [ "$r_rss" -gt "$r_peak" ]; then
          echo "FAIL run built $r_vec: peak RSS $r_rss exceeds bound $r_peak"
          fail=$((fail + 1))
          r_bok=0
        fi
      fi
      case ",$r_flags," in
        *,leaves,*) ;;
        *)
          if [ -n "$(ls -A "$r_tmp")" ]; then
            echo "FAIL run built $r_vec: left files in TMPDIR"
            fail=$((fail + 1))
            r_bok=0
          fi
          ;;
      esac
      rm -rf "$r_tmp"
      if [ "$r_bok" -eq 1 ]; then
        run_built_ok=$((run_built_ok + 1))
      fi
    fi
    # S6 U8: per-row --c99 ubtool scan (D6) and strict UBSan standalone run.
    rm -f "$tmp/run-exe.c" "$tmp/run-ubsan" "$tmp"/run_ub_log*
    r_c99_ok=0
    r_c99_rc=0
    "build/$r_bin" build "$r_file" "$r_vec" -o "$tmp/run-exe.c" --c99 >"$tmp/run.c99.out" 2>"$tmp/run.c99.err" || r_c99_rc=$?
    if [ "$r_c99_rc" -ne 0 ] || [ ! -s "$tmp/run-exe.c" ]; then
      echo "FAIL build c99 $r_file:$r_vec: exit $r_c99_rc ($(head -n 1 "$tmp/run.c99.err"))"
      fail=$((fail + 1))
    else
      r_c99_ok=1
      r_ubt_rc=0
      build/ubtool "$tmp/run-exe.c" >"$tmp/run.ubtool.out" 2>"$tmp/run.ubtool.err" || r_ubt_rc=$?
      if [ "$r_ubt_rc" -ne 0 ] || [ -s "$tmp/run.ubtool.out" ] || [ -s "$tmp/run.ubtool.err" ]; then
        echo "FAIL build c99 ub $r_file:$r_vec: exit $r_ubt_rc ($(head -n 1 "$tmp/run.ubtool.err") $(head -n 1 "$tmp/run.ubtool.out"))"
        fail=$((fail + 1))
      else
        run_c99_ub_ok=$((run_c99_ub_ok + 1))
      fi
    fi
    if [ "$run_ub_ready" -eq 1 ] && [ "$r_c99_ok" -eq 1 ]; then
      if [ "$r_bin" = "langc-fault" ]; then
        r_ub_rtlib="$tmp/run_ubobj/librt-fault-ubsan.a"
      else
        r_ub_rtlib="$tmp/run_ubobj/librt-ubsan.a"
      fi
      if ! clang $run_ub_flags -O0 "$tmp/run-exe.c" "$r_ub_rtlib" build/bearssl-cc/libbearssl.a -o "$tmp/run-ubsan" 2>"$tmp/run.ubcc.err"; then
        echo "FAIL run ubsan build $r_vec: $(head -n 1 "$tmp/run.ubcc.err")"
        run_ubsan_reports=$((run_ubsan_reports + 1))
        fail=$((fail + 1))
      else
        r_ub_tmp="$PWD/build/run-ubtmp-$r_vec"
        rm -rf "$r_ub_tmp"
        mkdir -p "$r_ub_tmp"
        rm -f "$tmp"/run_ub_log*
        r_ustatus=0
        (
          export TMPDIR="$r_ub_tmp"
          if [ "$r_fault" != "-" ]; then
            export ERRAND_FAULT="$r_fault"
          else
            unset ERRAND_FAULT
          fi
          if [ "$r_env" != "-" ]; then
            r_old_ifs="$IFS"
            IFS=';'
            for r_ev in $r_env; do
              case "$r_ev" in
                !*) unset "${r_ev#!}" ;;
                *=*) export "$r_ev" ;;
              esac
            done
            IFS="$r_old_ifs"
          fi
          set -f
          if [ "$r_args" = "-" ]; then
            set --
          else
            set -- $r_args
          fi
          set +f
          case "$r_stdio" in
            -) unset UBSAN_OPTIONS; exec "$tmp/run-ubsan" "$@" >"$tmp/run.ub.out" 2>"$tmp/run.ub.err" ;;
            err=closed) : >"$tmp/run.ub.err"; export UBSAN_OPTIONS="log_path=$tmp/run_ub_log"; exec "$tmp/run-ubsan" "$@" >"$tmp/run.ub.out" 2>&- ;;
            out=closed) : >"$tmp/run.ub.out"; unset UBSAN_OPTIONS; exec "$tmp/run-ubsan" "$@" 1>&- 2>"$tmp/run.ub.err" ;;
            in=closed) unset UBSAN_OPTIONS; exec "$tmp/run-ubsan" "$@" <&- >"$tmp/run.ub.out" 2>"$tmp/run.ub.err" ;;
            in=*) unset UBSAN_OPTIONS; exec "$tmp/run-ubsan" "$@" <"${r_stdio#in=}" >"$tmp/run.ub.out" 2>"$tmp/run.ub.err" ;;
            *) echo "FAIL run ubsan $r_vec: bad stdio spec $r_stdio" >&2; exit 99 ;;
          esac
        ) || r_ustatus=$?
        r_uok=1
        r_ub_rep=0
        if rg -q 'runtime error|UndefinedBehaviorSanitizer' "$tmp/run.ub.err"; then
          echo "FAIL run ubsan report $r_vec: $(head -n 1 "$tmp/run.ub.err")"
          run_ubsan_reports=$((run_ubsan_reports + 1))
          r_ub_rep=1
          r_uok=0
          fail=$((fail + 1))
        fi
        if [ "$r_stdio" = "err=closed" ]; then
          for r_ulf in "$tmp"/run_ub_log*; do
            if [ -f "$r_ulf" ]; then
              echo "FAIL run ubsan report $r_vec (log_path): $(head -n 1 "$r_ulf")"
              run_ubsan_reports=$((run_ubsan_reports + 1))
              r_ub_rep=1
              r_uok=0
              fail=$((fail + 1))
              break
            fi
          done
          rm -f "$tmp"/run_ub_log*
        fi
        if [ "$r_ub_rep" -eq 0 ]; then
          if [ "$r_ustatus" -ne "$r_exit" ]; then
            echo "FAIL run ubsan $r_vec: want exit $r_exit, got $r_ustatus ($(head -n 1 "$tmp/run.ub.err"))"
            fail=$((fail + 1))
            r_uok=0
          elif ! cmp -s "$tmp/run.ub.out" "$r_want"; then
            echo "FAIL run ubsan $r_vec: stdout mismatch against $r_want"
            fail=$((fail + 1))
            r_uok=0
          elif [ "$r_err" != "-" ] && ! rg -q "^langc: $r_err:" "$tmp/run.ub.err"; then
            echo "FAIL run ubsan $r_vec: want stderr langc: $r_err:, got $(head -n 1 "$tmp/run.ub.err")"
            fail=$((fail + 1))
            r_uok=0
          fi
          r_uc=$(awk '/^langc: [A-Z_0-9]+:/ { sub(/^langc: /, ""); sub(/:.*/, ""); print; exit }' "$tmp/run.ub.err")
          r_usame=0
          case "$r_uc:$r_nc" in
            EVAL_FUEL:*|EVAL_DEPTH:*|RUN_FUEL:*|*:EVAL_FUEL|*:EVAL_DEPTH|*:RUN_FUEL)
              if [ "$r_ustatus" -eq "$r_nst" ] && [ "$r_uc" = "$r_nc" ]; then r_usame=1; fi ;;
            *)
              if [ "$r_ustatus" -eq "$r_nst" ] && cmp -s "$tmp/run.ub.out" "$tmp/run.native.out" && cmp -s "$tmp/run.ub.err" "$tmp/run.native.err"; then r_usame=1; fi ;;
          esac
          if [ "$r_usame" -ne 1 ]; then
            run_ubsan_mismatches=$((run_ubsan_mismatches + 1))
            echo "FAIL run ubsan parity $r_vec: ubsan=($r_ustatus|$(head -n 1 "$tmp/run.ub.err")) native=($r_nst|$(head -n 1 "$tmp/run.native.err"))"
            fail=$((fail + 1))
            r_uok=0
          fi
        fi
        case ",$r_flags," in
          *,leaves,*) ;;
          *)
            if [ -n "$(ls -A "$r_ub_tmp")" ]; then
              echo "FAIL run ubsan $r_vec: left files in TMPDIR"
              fail=$((fail + 1))
              r_uok=0
            fi
            ;;
        esac
        rm -rf "$r_ub_tmp"
        if [ "$r_uok" -eq 1 ]; then
          run_ubsan_ok=$((run_ubsan_ok + 1))
        fi
      fi
    fi
  fi
  rm -f "$tmp/run-exe" "$tmp/run-exe.c" "$tmp/run-ubsan" "$tmp"/run_ub_log*
done <test/run/expect.tsv
if [ -n "$fixture_pid" ]; then
  kill "$fixture_pid" 2>/dev/null || true
  wait "$fixture_pid" 2>/dev/null || true
  if kill -0 "$fixture_pid" 2>/dev/null; then
    echo "FAIL run http-fixture: process $fixture_pid is still running"
    fail=$((fail + 1))
  fi
  fixture_pid=""
fi
echo "run vectors: $run_vecs checked ($run_check_files files, $run_peaks peak)"
echo "run engines: $run_both both-engine rows, $run_engine_mismatches mismatches, $run_kan eval-only kan rows"
[ "$run_kan" -eq 1 ] || { echo "FAIL run engines: want 1 eval-only kan row (Q-S6-12), got $run_kan"; fail=$((fail + 1)); }
echo "run built: $run_built_ok exes passed, $run_built_refuse refusals, $run_built_mismatches mismatches ($run_built_peaks peak)"
[ "$run_built_ok" -eq 160 ] || { echo "FAIL run built: want 160 exes passed, got $run_built_ok"; fail=$((fail + 1)); }
[ "$run_built_refuse" -eq 2 ] || { echo "FAIL run built: want 2 refusals, got $run_built_refuse"; fail=$((fail + 1)); }
[ "$run_built_peaks" -eq 7 ] || { echo "FAIL run built: want 7 peak checks, got $run_built_peaks"; fail=$((fail + 1)); }
echo "build c99 ub: $run_c99_ub_ok/160 entries passed"
[ "$run_c99_ub_ok" -eq 160 ] || { echo "FAIL build c99 ub: want 160, got $run_c99_ub_ok"; fail=$((fail + 1)); }
echo "run ubsan: $run_ubsan_ok/160 exes passed, $run_ubsan_reports reports, $run_ubsan_mismatches mismatches"
[ "$run_ubsan_ok" -eq 160 ] || { echo "FAIL run ubsan: want 160 exes passed, got $run_ubsan_ok"; fail=$((fail + 1)); }
[ "$run_ubsan_reports" -eq 0 ] || { echo "FAIL run ubsan reports: want 0, got $run_ubsan_reports"; fail=$((fail + 1)); }
[ "$run_ubsan_mismatches" -eq 0 ] || { echo "FAIL run ubsan mismatches: want 0, got $run_ubsan_mismatches"; fail=$((fail + 1)); }
# S6 U6: `langc run` start time on the native engine (information only, the
# model is the irrun start row): the median libtcc load time of the module of
# the largest run Entry.
rs_file=test/run/fs.lang
rs_entry=fsGlobStar
status=0
rs_got=$(build/langc --engine native ir "$rs_file" "$rs_entry" --time 9 2>"$tmp/rs.err") || status=$?
case "$status:$rs_got" in
  "0:start_us "*) echo "run start: $rs_file $rs_entry, median ${rs_got#start_us } us" ;;
  *)
    echo "FAIL run start $rs_file $rs_entry: exit $status, $rs_got $(head -n 1 "$tmp/rs.err")"
    fail=$((fail + 1))
    ;;
esac
for rs_bad in 0 32 nope; do
  status=0
  build/langc --engine native ir "$rs_file" "$rs_entry" --time "$rs_bad" >/dev/null 2>&1 || status=$?
  [ "$status" -eq 2 ] || { echo "FAIL run start --time $rs_bad: want exit 2, got $status"; fail=$((fail + 1)); }
done

# S6 U7: ELF runtime archive hygiene (matches Makefile check-rt-nm, Q-S6-14 (a)).
rt_nm_ok=1
if ! LC_ALL=C nm -g build/rt/librt.a >"$tmp/rt_g" 2>"$tmp/rt_e" ||
   ! LC_ALL=C nm build/rt/librt.a >"$tmp/rt_all" 2>>"$tmp/rt_e" ||
   ! LC_ALL=C nm -g build/rt/librt-fault.a >"$tmp/fault_g" 2>>"$tmp/rt_e" ||
   ! LC_ALL=C nm build/rt/librt-fault.a >"$tmp/fault_all" 2>>"$tmp/rt_e" ||
   [ -s "$tmp/rt_e" ] || [ ! -s "$tmp/rt_g" ] || [ ! -s "$tmp/fault_g" ]; then
  echo "FAIL rt archive: nm failed or empty archive ($(head -n 1 "$tmp/rt_e"))"
  fail=$((fail + 1))
  rt_nm_ok=0
else
  awk '
    /:$/ { mem = $0; sub(/:$/, "", mem); sub(/^.*\(/, "", mem); sub(/\)$/, "", mem); next }
    NF >= 2 {
      typ = $(NF - 1); sym = $NF; sub(/^_/, "", sym);
      if (typ == "T" && sym == "rt_run_standalone") has_rt_main = 1;
      if (typ == "T" && sym == "run_entry") has_run_entry = 1;
      if (typ == "T" && sym == "run_serve") has_run_serve = 1;
      if (typ == "T" && sym == "sh_fault_init") bad = bad " T:sh_fault_init(" mem ")";
    }
    END {
      if (!has_rt_main) bad = bad " missing:rt_run_standalone";
      if (!has_run_entry) bad = bad " missing:run_entry";
      if (!has_run_serve) bad = bad " missing:run_serve";
      if (bad != "") { print "FAIL rt archive librt.a:" bad; exit 1; }
    }
  ' "$tmp/rt_g" || { fail=$((fail + 1)); rt_nm_ok=0; }
  awk '
    /:$/ { mem = $0; sub(/:$/, "", mem); sub(/^.*\(/, "", mem); sub(/\)$/, "", mem); next }
    NF >= 2 {
      typ = $(NF - 1); sym = $NF; sub(/^_/, "", sym);
      if (sym == "rt_module_apply") {
        if (mem == "rt_main.o" && typ == "U") has_apply_undef = 1;
        else bad = bad " rt_module_apply(" mem ":" typ ")";
      }
      if (sym == "script_entry_info" || sym == "serve_entry_info" || sym == "check_program" || sym == "front_load" ||
          sym == "sqlite3_open_v2" || sym == "tcc_new" || sym == "domain_source" ||
          sym == "shim_hit" || sym == "fault_rules" || sym == "shim_calls")
        bad = bad " " sym "(" mem ")";
    }
    END {
      if (!has_apply_undef) bad = bad " missing:U:rt_module_apply(rt_main.o)";
      if (bad != "") { print "FAIL rt archive librt.a forbidden:" bad; exit 1; }
    }
  ' "$tmp/rt_all" || { fail=$((fail + 1)); rt_nm_ok=0; }
  awk '
    /:$/ { mem = $0; sub(/:$/, "", mem); sub(/^.*\(/, "", mem); sub(/\)$/, "", mem); next }
    NF >= 2 {
      typ = $(NF - 1); sym = $NF; sub(/^_/, "", sym);
      if (typ == "T" && sym == "sh_fault_init") has_fault = 1;
    }
    END {
      if (!has_fault) { print "FAIL rt archive librt-fault.a: missing:T:sh_fault_init"; exit 1; }
    }
  ' "$tmp/fault_g" || { fail=$((fail + 1)); rt_nm_ok=0; }
  awk '
    /:$/ { mem = $0; sub(/:$/, "", mem); sub(/^.*\(/, "", mem); sub(/\)$/, "", mem); next }
    NF >= 2 {
      sym = $NF; sub(/^_/, "", sym);
      if (sym == "script_entry_info" || sym == "serve_entry_info" || sym == "check_program" || sym == "front_load" ||
          sym == "sqlite3_open_v2" || sym == "tcc_new" || sym == "domain_source")
        bad = bad " " sym "(" mem ")";
    }
    END {
      if (bad != "") { print "FAIL rt archive librt-fault.a forbidden:" bad; exit 1; }
    }
  ' "$tmp/fault_all" || { fail=$((fail + 1)); rt_nm_ok=0; }
fi
if [ "$rt_nm_ok" -eq 1 ]; then
  echo "rt archive: librt.a + librt-fault.a ok"
fi

# S6 U7 (Q-S6-10, Q-S6-13 (a), Q-S6-15 (a), Q-S6-16 (a)): DB name forms for run and build.
u7_db_ok=0
u7_db_total=0
u7_dtrc=0
u7_dt=$(build/dbtool target 2>&1) || u7_dtrc=$?
u7_db_total=$((u7_db_total + 1))
if [ "$u7_dtrc" -eq 0 ] && [ "$u7_dt" = "dbtool target: passed" ]; then
  u7_db_ok=$((u7_db_ok + 1))
else
  echo "FAIL dbtool target: rc=$u7_dtrc $u7_dt"
  fail=$((fail + 1))
fi
cat >"$tmp/u7-v1.lang" <<'EOF'
def u7Msg : Bytes := b"ver1\n"
def u7Ver : Entry :=
  entryOf 0 0
    (scriptBind (Result StdioErr Unit) ExitCode
      (writeStdout u7Msg)
      (fun (_ : Result StdioErr Unit) => scriptPure ExitCode (exitCodeOf 0)))
    (fun (_ : Interrupt) => exit ExitCode (exitCodeOf 130))
EOF
cat >"$tmp/u7-v2.lang" <<'EOF'
def u7Msg : Bytes := b"ver2\n"
def u7Ver : Entry :=
  entryOf 0 0
    (scriptBind (Result StdioErr Unit) ExitCode
      (writeStdout u7Msg)
      (fun (_ : Result StdioErr Unit) => scriptPure ExitCode (exitCodeOf 0)))
    (fun (_ : Interrupt) => exit ExitCode (exitCodeOf 130))
EOF
printf 'one\n-two\n' >"$tmp/u7-argv.want"
printf 'ver1\n' >"$tmp/u7-v1.want"
printf 'ver2\n' >"$tmp/u7-v2.want"
printf 'one\n' >"$tmp/u7-c1.want"
printf 'two\n' >"$tmp/u7-c2.want"
if command -v sqlite3 >/dev/null 2>&1 &&
   build/langc --db "$tmp/u7.db" add test/run/env.lang >"$tmp/u7add.out" 2>&1 &&
   build/langc --db "$tmp/u7.db" add test/run/stdin.lang >>"$tmp/u7add.out" 2>&1 &&
   build/langc --db "$tmp/u7.db" add test/run/fs.lang >>"$tmp/u7add.out" 2>&1 &&
   build/langc --db "$tmp/u7.db" add test/run/serve.lang >>"$tmp/u7add.out" 2>&1 &&
   build/langc --db "$tmp/u7.db" add "$tmp/u7-v1.lang" >>"$tmp/u7add.out" 2>&1 &&
   u7_h1=$(sqlite3 "$tmp/u7.db" "SELECT lower(hex(hash)) FROM names WHERE name = 'u7Ver'") &&
   build/langc --db "$tmp/u7.db" add "$tmp/u7-v2.lang" >>"$tmp/u7add.out" 2>&1 &&
   u7_h2=$(sqlite3 "$tmp/u7.db" "SELECT lower(hex(hash)) FROM names WHERE name = 'u7Ver'") &&
   [ -n "$u7_h1" ] && [ -n "$u7_h2" ] && [ "$u7_h1" != "$u7_h2" ] &&
   build/dbtool collide "$tmp/u7-collide.db" >"$tmp/u7col.out" 2>&1; then
  u7_p1=$(printf '%s' "$u7_h1" | cut -c1-8)
  u7_p2=$(printf '%s' "$u7_h2" | cut -c1-7 | awk '{ out=""; for (i=1; i<=length($0); i++) { c=substr($0,i,1); out = out ((i%2==1) ? toupper(c) : tolower(c)) } print out }')
  # Positive DB run/build rows.
  u7_db_total=$((u7_db_total + 1))
  if build/langc --db "$tmp/u7.db" run hello >"$tmp/u7.out" 2>"$tmp/u7.err" && cmp -s "$tmp/u7.out" test/run/out/hello.txt; then
    u7_db_ok=$((u7_db_ok + 1))
  else
    echo "FAIL db run hello: $(head -n 1 "$tmp/u7.err")"
    fail=$((fail + 1))
  fi
  u7_db_total=$((u7_db_total + 1))
  if build/langc --db "$tmp/u7.db" run argvEcho one -two >"$tmp/u7.nat.out" 2>"$tmp/u7.nat.err" &&
     build/langc --db "$tmp/u7.db" --engine eval run argvEcho one -two >"$tmp/u7.ev1.out" 2>"$tmp/u7.ev1.err" &&
     build/langc --engine eval --db "$tmp/u7.db" run argvEcho one -two >"$tmp/u7.ev2.out" 2>"$tmp/u7.ev2.err" &&
     cmp -s "$tmp/u7.nat.out" "$tmp/u7-argv.want" &&
     cmp -s "$tmp/u7.ev1.out" "$tmp/u7.nat.out" &&
     cmp -s "$tmp/u7.ev2.out" "$tmp/u7.nat.out"; then
    u7_db_ok=$((u7_db_ok + 1))
  else
    echo "FAIL db run argvEcho flag orders: $(head -n 1 "$tmp/u7.nat.err") $(head -n 1 "$tmp/u7.ev1.err") $(head -n 1 "$tmp/u7.ev2.err")"
    fail=$((fail + 1))
  fi
  u7_db_total=$((u7_db_total + 1))
  if build/langc --db "$tmp/u7.db" run "$u7_p2" >"$tmp/u7.out" 2>"$tmp/u7.err" && cmp -s "$tmp/u7.out" "$tmp/u7-v2.want"; then
    u7_db_ok=$((u7_db_ok + 1))
  else
    echo "FAIL db run hex prefix H2 ($u7_p2): $(head -n 1 "$tmp/u7.err")"
    fail=$((fail + 1))
  fi
  u7_db_total=$((u7_db_total + 1))
  if build/langc --db "$tmp/u7.db" run "$u7_p1" >"$tmp/u7.out" 2>"$tmp/u7.err" && cmp -s "$tmp/u7.out" "$tmp/u7-v1.want"; then
    u7_db_ok=$((u7_db_ok + 1))
  else
    echo "FAIL db run unnamed historical H1 ($u7_p1): $(head -n 1 "$tmp/u7.err")"
    fail=$((fail + 1))
  fi
  u7_db_total=$((u7_db_total + 1))
  rm -f "$tmp/u7-argv"
  if build/langc --db "$tmp/u7.db" build argvEcho -o "$tmp/u7-argv" >"$tmp/u7.out" 2>"$tmp/u7.err" &&
     "$tmp/u7-argv" one -two >"$tmp/u7.run.out" 2>"$tmp/u7.run.err" &&
     cmp -s "$tmp/u7.run.out" "$tmp/u7-argv.want"; then
    u7_db_ok=$((u7_db_ok + 1))
  else
    echo "FAIL db build argvEcho: $(head -n 1 "$tmp/u7.err") $(head -n 1 "$tmp/u7.run.err")"
    fail=$((fail + 1))
  fi
  rm -f "$tmp/u7-argv"
  u7_db_total=$((u7_db_total + 1))
  rm -f "$tmp/u7-v1"
  if build/langc --db "$tmp/u7.db" build "$u7_p1" -o "$tmp/u7-v1" >"$tmp/u7.out" 2>"$tmp/u7.err" &&
     "$tmp/u7-v1" >"$tmp/u7.run.out" 2>"$tmp/u7.run.err" &&
     cmp -s "$tmp/u7.run.out" "$tmp/u7-v1.want"; then
    u7_db_ok=$((u7_db_ok + 1))
  else
    echo "FAIL db build unnamed H1 ($u7_p1): $(head -n 1 "$tmp/u7.err") $(head -n 1 "$tmp/u7.run.err")"
    fail=$((fail + 1))
  fi
  rm -f "$tmp/u7-v1"
  u7_db_total=$((u7_db_total + 1))
  rm -f "$tmp/u7-hello.c"
  if build/langc --db "$tmp/u7.db" build hello -o "$tmp/u7-hello.c" --c99 >"$tmp/u7.out" 2>"$tmp/u7.err" &&
     build/ubtool "$tmp/u7-hello.c" >"$tmp/u7ub.out" 2>"$tmp/u7ub.err"; then
    u7_db_ok=$((u7_db_ok + 1))
  else
    echo "FAIL db build hello --c99 ub: $(head -n 1 "$tmp/u7.err") $(head -n 1 "$tmp/u7ub.err")"
    fail=$((fail + 1))
  fi
  rm -f "$tmp/u7-hello.c"
  u7_db_total=$((u7_db_total + 1))
  if build/langc --db "$tmp/u7.db" run readStdinClosed <&- >"$tmp/u7.out" 2>"$tmp/u7.err" &&
     cmp -s "$tmp/u7.out" test/run/out/readStdinClosed.txt; then
    u7_db_ok=$((u7_db_ok + 1))
  else
    echo "FAIL db run readStdinClosed <&-: $(head -n 1 "$tmp/u7.err")"
    fail=$((fail + 1))
  fi
  u7_db_total=$((u7_db_total + 1))
  rm -f "$tmp/u7-fs.c"
  if build/langc --db "$tmp/u7.db" build fsGlobStar -o "$tmp/u7-fs.c" --c99 >"$tmp/u7.out" 2>"$tmp/u7.err" &&
     build/ubtool "$tmp/u7-fs.c" >"$tmp/u7ub.out" 2>"$tmp/u7ub.err"; then
    u7_db_ok=$((u7_db_ok + 1))
  else
    echo "FAIL db build fsGlobStar --c99 ub: $(head -n 1 "$tmp/u7.err") $(head -n 1 "$tmp/u7ub.err")"
    fail=$((fail + 1))
  fi
  rm -f "$tmp/u7-fs.c"
  # S6 U8: scan the other two DB build targets (argvEcho, unnamed H1) with ubtool.
  u7_db_total=$((u7_db_total + 1))
  rm -f "$tmp/u7-argv.c"
  if build/langc --db "$tmp/u7.db" build argvEcho -o "$tmp/u7-argv.c" --c99 >"$tmp/u7.out" 2>"$tmp/u7.err" &&
     build/ubtool "$tmp/u7-argv.c" >"$tmp/u7ub.out" 2>"$tmp/u7ub.err" &&
     [ ! -s "$tmp/u7ub.out" ] && [ ! -s "$tmp/u7ub.err" ]; then
    u7_db_ok=$((u7_db_ok + 1))
  else
    echo "FAIL db build argvEcho --c99 ub: $(head -n 1 "$tmp/u7.err") $(head -n 1 "$tmp/u7ub.err") $(head -n 1 "$tmp/u7ub.out")"
    fail=$((fail + 1))
  fi
  rm -f "$tmp/u7-argv.c"
  u7_db_total=$((u7_db_total + 1))
  rm -f "$tmp/u7-v1.c"
  if build/langc --db "$tmp/u7.db" build "$u7_p1" -o "$tmp/u7-v1.c" --c99 >"$tmp/u7.out" 2>"$tmp/u7.err" &&
     build/ubtool "$tmp/u7-v1.c" >"$tmp/u7ub.out" 2>"$tmp/u7ub.err" &&
     [ ! -s "$tmp/u7ub.out" ] && [ ! -s "$tmp/u7ub.err" ]; then
    u7_db_ok=$((u7_db_ok + 1))
  else
    echo "FAIL db build unnamed H1 ($u7_p1) --c99 ub: $(head -n 1 "$tmp/u7.err") $(head -n 1 "$tmp/u7ub.err") $(head -n 1 "$tmp/u7ub.out")"
    fail=$((fail + 1))
  fi
  rm -f "$tmp/u7-v1.c"
  # S7 U5: positive DB run/build rows for Serve definitions.
  u7_db_total=$((u7_db_total + 1))
  if build/langc --db "$tmp/u7.db" run serveLines <test/run/in/serve-lines.txt >"$tmp/u7.out" 2>"$tmp/u7.err" &&
     cmp -s "$tmp/u7.out" test/run/out/serveLines.txt; then
    u7_db_ok=$((u7_db_ok + 1))
  else
    echo "FAIL db run serveLines: $(head -n 1 "$tmp/u7.err")"
    fail=$((fail + 1))
  fi
  u7_db_total=$((u7_db_total + 1))
  if build/langc --db "$tmp/u7.db" --engine eval run serveLines <test/run/in/serve-lines.txt >"$tmp/u7.out" 2>"$tmp/u7.err" &&
     cmp -s "$tmp/u7.out" test/run/out/serveLines.txt; then
    u7_db_ok=$((u7_db_ok + 1))
  else
    echo "FAIL db eval run serveLines: $(head -n 1 "$tmp/u7.err")"
    fail=$((fail + 1))
  fi
  u7_db_total=$((u7_db_total + 1))
  rm -f "$tmp/u7-serve"
  if build/langc --db "$tmp/u7.db" build serveLines -o "$tmp/u7-serve" >"$tmp/u7.out" 2>"$tmp/u7.err" &&
     "$tmp/u7-serve" <test/run/in/serve-lines.txt >"$tmp/u7.run.out" 2>"$tmp/u7.run.err" &&
     cmp -s "$tmp/u7.run.out" test/run/out/serveLines.txt; then
    u7_db_ok=$((u7_db_ok + 1))
  else
    echo "FAIL db build serveLines: $(head -n 1 "$tmp/u7.err") $(head -n 1 "$tmp/u7.run.err")"
    fail=$((fail + 1))
  fi
  rm -f "$tmp/u7-serve"
  u7_db_total=$((u7_db_total + 1))
  rm -f "$tmp/u7-serve.c"
  if build/langc --db "$tmp/u7.db" build serveLines -o "$tmp/u7-serve.c" --c99 >"$tmp/u7.out" 2>"$tmp/u7.err" &&
     build/ubtool "$tmp/u7-serve.c" >"$tmp/u7ub.out" 2>"$tmp/u7ub.err" &&
     [ ! -s "$tmp/u7ub.out" ] && [ ! -s "$tmp/u7ub.err" ]; then
    u7_db_ok=$((u7_db_ok + 1))
  else
    echo "FAIL db build serveLines --c99 ub: $(head -n 1 "$tmp/u7.err") $(head -n 1 "$tmp/u7ub.err") $(head -n 1 "$tmp/u7ub.out")"
    fail=$((fail + 1))
  fi
  rm -f "$tmp/u7-serve.c"
  # Negative DB run/build rows.
  u7_neg() {
    u7_nlabel=$1; u7_nwant=$2; u7_ncode=$3; u7_nfile=$4; shift 4
    u7_db_total=$((u7_db_total + 1))
    if [ "$u7_nfile" != "-" ]; then rm -f "$u7_nfile"; fi
    u7_nrc=0
    "$@" >"$tmp/u7.out" 2>"$tmp/u7.err" || u7_nrc=$?
    if [ "$u7_nrc" -eq "$u7_nwant" ] && rg -q "$u7_ncode" "$tmp/u7.err" &&
       { [ "$u7_nfile" = "-" ] || [ ! -e "$u7_nfile" ]; }; then
      u7_db_ok=$((u7_db_ok + 1))
    else
      echo "FAIL db neg $u7_nlabel: want rc=$u7_nwant pat=$u7_ncode, got rc=$u7_nrc ($(head -n 1 "$tmp/u7.err"))"
      fail=$((fail + 1))
    fi
  }
  u7_neg missing-db-run 126 '^langc: DB:' - build/langc --db "$tmp/no-such.db" run hello
  u7_neg missing-db-build 2 '^langc: DB:' "$tmp/u7-x" build/langc --db "$tmp/no-such.db" build hello -o "$tmp/u7-x"
  u7_neg missing-name-run 126 '^langc: DB:' - build/langc --db "$tmp/u7.db" run noSuchDef
  u7_neg missing-name-build 1 '^langc: DB:' "$tmp/u7-x" build/langc --db "$tmp/u7.db" build noSuchDef -o "$tmp/u7-x"
  u7_neg short-hex-run 126 '^langc: DB:' - build/langc --db "$tmp/u7.db" run abc
  u7_neg short-hex-build 1 '^langc: DB:' "$tmp/u7-x" build/langc --db "$tmp/u7.db" build abc -o "$tmp/u7-x"
  u7_neg non-entry-db-build 1 '^langc: RUN_ENTRY:' "$tmp/u7-x" build/langc --db "$tmp/u7.db" build writeLine -o "$tmp/u7-x"
  u7_neg non-entry-db-run 126 '^langc: RUN_ENTRY:' - build/langc --db "$tmp/u7.db" run writeLine
  u7_neg non-entry-file-build 1 '^langc: RUN_ENTRY:' "$tmp/u7-x" build/langc build test/run/env.lang writeLine -o "$tmp/u7-x"
  u7_neg missing-o-db 2 '^langc: USAGE:' - build/langc --db "$tmp/u7.db" build hello
  u7_neg dup-db-run 126 '^langc: USAGE:' - build/langc --db "$tmp/u7.db" --db "$tmp/u7.db" run hello
  u7_neg dup-db-build 2 '^langc: USAGE:' "$tmp/u7-x" build/langc --db "$tmp/u7.db" --db "$tmp/u7.db" build hello -o "$tmp/u7-x"
  # Colliding-prefix CLI rows against deterministic 2-row DB (aabb01, aabb02).
  u7_neg collide-run 126 "ambiguous hash prefix 'aabb'" - build/langc --db "$tmp/u7-collide.db" run aabb
  u7_neg collide-build 1 "ambiguous hash prefix 'aabb'" "$tmp/u7-x" build/langc --db "$tmp/u7-collide.db" build aabb -o "$tmp/u7-x"
  u7_db_total=$((u7_db_total + 1))
  if build/langc --db "$tmp/u7-collide.db" run aabb01 >"$tmp/u7.out" 2>"$tmp/u7.err" &&
     cmp -s "$tmp/u7.out" "$tmp/u7-c1.want"; then
    u7_db_ok=$((u7_db_ok + 1))
  else
    echo "FAIL db collide unique aabb01: $(head -n 1 "$tmp/u7.err")"
    fail=$((fail + 1))
  fi
  u7_db_total=$((u7_db_total + 1))
  rm -f "$tmp/u7-c2"
  if build/langc --db "$tmp/u7-collide.db" build AABB02 -o "$tmp/u7-c2" >"$tmp/u7.out" 2>"$tmp/u7.err" &&
     "$tmp/u7-c2" >"$tmp/u7.run.out" 2>"$tmp/u7.run.err" &&
     cmp -s "$tmp/u7.run.out" "$tmp/u7-c2.want"; then
    u7_db_ok=$((u7_db_ok + 1))
  else
    echo "FAIL db collide unique AABB02 build: $(head -n 1 "$tmp/u7.err") $(head -n 1 "$tmp/u7.run.err")"
    fail=$((fail + 1))
  fi
  rm -f "$tmp/u7-c2"
else
  echo "FAIL db run/build setup: no sqlite3 CLI or add/collide failed ($(head -n 2 "$tmp/u7add.out" "$tmp/u7col.out" 2>/dev/null | tr '\n' ' '))"
  fail=$((fail + 1))
fi
echo "db run/build: $u7_db_ok/$u7_db_total checks passed"
[ "$u7_db_total" -eq 32 ] && [ "$u7_db_ok" -eq 32 ] || { echo "FAIL db run/build: want 32/32, got $u7_db_ok/$u7_db_total"; fail=$((fail + 1)); }

# S7 U4/U5 (Q-S7-3, Q-S7-4, Q-S7-5, Q-S7-6, Q-S7-11 (a)): Serve run vectors
# (eval, signals, faults, plus native, built, and db checks).
s7u4_dir="$tmp/s7u4"
mkdir -p "$s7u4_dir"
s7u4_ok=0
s7u4_total=0
s7u4_chk() {
  s7u4_lbl=$1
  s7u4_wrc=$2
  s7u4_wep=$3
  s7u4_wout=$4
  s7u4_grc=$5
  s7u4_gout=$6
  s7u4_gerr=$7
  s7u4_total=$((s7u4_total + 1))
  s7u4_bad=0
  if [ "$s7u4_grc" -ne "$s7u4_wrc" ]; then
    echo "FAIL serve eval $s7u4_lbl: want rc $s7u4_wrc, got $s7u4_grc ($(head -n 1 "$s7u4_gerr"))"
    s7u4_bad=1
  fi
  if [ "$s7u4_wep" = "-" ]; then
    if [ -s "$s7u4_gerr" ]; then
      echo "FAIL serve eval $s7u4_lbl: unexpected stderr ($(head -n 1 "$s7u4_gerr"))"
      s7u4_bad=1
    fi
  elif ! rg -q -F "$s7u4_wep" "$s7u4_gerr"; then
    echo "FAIL serve eval $s7u4_lbl: stderr missing $s7u4_wep ($(head -n 1 "$s7u4_gerr"))"
    s7u4_bad=1
  fi
  if [ "$s7u4_wout" != "-" ] && ! cmp -s "$s7u4_gout" "$s7u4_wout"; then
    echo "FAIL serve eval $s7u4_lbl: stdout mismatch"
    s7u4_bad=1
  fi
  if [ "$s7u4_bad" -eq 0 ]; then
    s7u4_ok=$((s7u4_ok + 1))
  else
    fail=$((fail + 1))
  fi
}

# 1-3. frameLines: CR kept, empty line, exact cap, trailing line, empty stdin, over-cap drop-to-LF.
printf '1:[a\r]\n2:[]\n3:[12345678]\n4:[tail]\nend:4:eof\n' >"$s7u4_dir/1.want"
s7u4_rc=0
printf 'a\r\n\n12345678\ntail' | build/langc --engine eval run test/run/serve.lang serveLines >"$s7u4_dir/1.out" 2>"$s7u4_dir/1.err" || s7u4_rc=$?
s7u4_chk lines-basic 0 - "$s7u4_dir/1.want" "$s7u4_rc" "$s7u4_dir/1.out" "$s7u4_dir/1.err"

printf 'end:0:eof\n' >"$s7u4_dir/2.want"
s7u4_rc=0
printf '' | build/langc --engine eval run test/run/serve.lang serveLines >"$s7u4_dir/2.out" 2>"$s7u4_dir/2.err" || s7u4_rc=$?
s7u4_chk lines-empty 0 - "$s7u4_dir/2.want" "$s7u4_rc" "$s7u4_dir/2.out" "$s7u4_dir/2.err"

printf '1:OVER\n2:[ok]\n3:OVER\nend:3:eof\n' >"$s7u4_dir/3.want"
s7u4_rc=0
printf '12345678901234567890\nok\nabcdefghi' | build/langc --engine eval run test/run/serve.lang serveLines >"$s7u4_dir/3.out" 2>"$s7u4_dir/3.err" || s7u4_rc=$?
s7u4_chk lines-over 0 - "$s7u4_dir/3.want" "$s7u4_rc" "$s7u4_dir/3.out" "$s7u4_dir/3.err"

# 4. Early stop via inl code.
printf 'seen:one\nseen:two\nstop:2\n' >"$s7u4_dir/4.want"
s7u4_rc=0
printf 'one\ntwo\nquit\nthree\n' | build/langc --engine eval run test/run/serve.lang serveStop >"$s7u4_dir/4.out" 2>"$s7u4_dir/4.err" || s7u4_rc=$?
s7u4_chk early-stop 42 - "$s7u4_dir/4.want" "$s7u4_rc" "$s7u4_dir/4.out" "$s7u4_dir/4.err"

# 5-7. frameChunks: exact + short final, exact multiple with LF/CR, empty stdin.
printf '1:[abcd]\n2:[1234]\n3:[xy]\nend:3:eof\n' >"$s7u4_dir/5.want"
s7u4_rc=0
printf 'abcd1234xy' | build/langc --engine eval run test/run/serve.lang serveChunks >"$s7u4_dir/5.out" 2>"$s7u4_dir/5.err" || s7u4_rc=$?
s7u4_chk chunks-short 0 - "$s7u4_dir/5.want" "$s7u4_rc" "$s7u4_dir/5.out" "$s7u4_dir/5.err"

printf '1:[a\nb\r]\n2:[cdef]\nend:2:eof\n' >"$s7u4_dir/6.want"
s7u4_rc=0
printf 'a\nb\rcdef' | build/langc --engine eval run test/run/serve.lang serveChunks >"$s7u4_dir/6.out" 2>"$s7u4_dir/6.err" || s7u4_rc=$?
s7u4_chk chunks-exact 0 - "$s7u4_dir/6.want" "$s7u4_rc" "$s7u4_dir/6.out" "$s7u4_dir/6.err"

printf 'end:0:eof\n' >"$s7u4_dir/7.want"
s7u4_rc=0
printf '' | build/langc --engine eval run test/run/serve.lang serveChunks >"$s7u4_dir/7.out" 2>"$s7u4_dir/7.err" || s7u4_rc=$?
s7u4_chk chunks-empty 0 - "$s7u4_dir/7.want" "$s7u4_rc" "$s7u4_dir/7.out" "$s7u4_dir/7.err"

# 8-10. StdinEnd: stdinClosed, stdinFailed (read@1 and after partial frame).
printf 'end:0:closed\n' >"$s7u4_dir/8.want"
s7u4_rc=0
build/langc --engine eval run test/run/serve.lang serveLines <&- >"$s7u4_dir/8.out" 2>"$s7u4_dir/8.err" || s7u4_rc=$?
s7u4_chk end-closed 2 - "$s7u4_dir/8.want" "$s7u4_rc" "$s7u4_dir/8.out" "$s7u4_dir/8.err"

printf 'end:0:failed:pos\n' >"$s7u4_dir/9.want"
s7u4_rc=0
printf 'abc\n' | env ERRAND_FAULT=read@1=errno:EIO build/langc-fault --engine eval run test/run/serve.lang serveLines >"$s7u4_dir/9.out" 2>"$s7u4_dir/9.err" || s7u4_rc=$?
s7u4_chk end-failed-eio 3 - "$s7u4_dir/9.want" "$s7u4_rc" "$s7u4_dir/9.out" "$s7u4_dir/9.err"

printf 'end:0:failed:pos\n' >"$s7u4_dir/10.want"
s7u4_rc=0
printf 'abc' | env ERRAND_FAULT=read@2=errno:EIO build/langc-fault --engine eval run test/run/serve.lang serveLines >"$s7u4_dir/10.out" 2>"$s7u4_dir/10.err" || s7u4_rc=$?
s7u4_chk end-failed-partial 3 - "$s7u4_dir/10.want" "$s7u4_rc" "$s7u4_dir/10.out" "$s7u4_dir/10.err"

# 11. World budget carving (308 - 2*16 - 256 = 20 left: 21 -> capOver, 20 -> ok).
printf 'capOver\nok:hello stdin\ndone:2\n' >"$s7u4_dir/11.want"
s7u4_rc=0
printf 'over\nfit\n' | build/langc --engine eval run test/run/serve.lang serveCarve test/run/in/stdin-ok.txt >"$s7u4_dir/11.out" 2>"$s7u4_dir/11.err" || s7u4_rc=$?
s7u4_chk budget-carve 0 - "$s7u4_dir/11.want" "$s7u4_rc" "$s7u4_dir/11.out" "$s7u4_dir/11.err"

# 12-14. Per-step bound reset (fuel, commands) and step bound failure (exit 125).
printf 'fuel:2\n' >"$s7u4_dir/12.want"
s7u4_rc=0
printf 'burn\nburn\n' | build/langc --engine eval run test/run/serve.lang serveFuelReset >"$s7u4_dir/12.out" 2>"$s7u4_dir/12.err" || s7u4_rc=$?
s7u4_chk fuel-reset 0 - "$s7u4_dir/12.want" "$s7u4_rc" "$s7u4_dir/12.out" "$s7u4_dir/12.err"

printf 'cmds:2\n' >"$s7u4_dir/13.want"
s7u4_rc=0
printf 'run\nrun\n' | build/langc --engine eval run test/run/serve.lang serveCmdReset >"$s7u4_dir/13.out" 2>"$s7u4_dir/13.err" || s7u4_rc=$?
s7u4_chk cmd-reset 0 - "$s7u4_dir/13.want" "$s7u4_rc" "$s7u4_dir/13.out" "$s7u4_dir/13.err"

s7u4_rc=0
printf 'burn\n' | build/langc --engine eval run test/run/serve.lang serveFuelFail >"$s7u4_dir/14.out" 2>"$s7u4_dir/14.err" || s7u4_rc=$?
s7u4_chk fuel-fail 125 RUN_FUEL - "$s7u4_rc" "$s7u4_dir/14.out" "$s7u4_dir/14.err"

# 15-20. Signals: poll INT, partial-frame TERM drop, between commands, second signal,
# real blocking pipe wake_pipe INT, and tempdir sweep at exit.
printf 'sigInt\nhandled\n' >"$s7u4_dir/15.want"
s7u4_rc=0
printf 'a\n' | env ERRAND_FAULT=poll@1=signal:INT build/langc-fault --engine eval run test/run/serve.lang serveSig >"$s7u4_dir/15.out" 2>"$s7u4_dir/15.err" || s7u4_rc=$?
s7u4_chk sig-poll-int 7 - "$s7u4_dir/15.want" "$s7u4_rc" "$s7u4_dir/15.out" "$s7u4_dir/15.err"

printf 'sigTerm\nhandled\n' >"$s7u4_dir/16.want"
s7u4_rc=0
printf 'part' | env ERRAND_FAULT=poll@2=signal:TERM build/langc-fault --engine eval run test/run/serve.lang serveSig >"$s7u4_dir/16.out" 2>"$s7u4_dir/16.err" || s7u4_rc=$?
s7u4_chk sig-partial-term 9 - "$s7u4_dir/16.want" "$s7u4_rc" "$s7u4_dir/16.out" "$s7u4_dir/16.err"

printf 'step1\nstep2\nsigInt\nhandled\n' >"$s7u4_dir/17.want"
s7u4_rc=0
printf 'go\nnext\n' | env ERRAND_FAULT=write@2=signal:INT build/langc-fault --engine eval run test/run/serve.lang serveSigStep >"$s7u4_dir/17.out" 2>"$s7u4_dir/17.err" || s7u4_rc=$?
s7u4_chk sig-between-cmds 7 - "$s7u4_dir/17.want" "$s7u4_rc" "$s7u4_dir/17.out" "$s7u4_dir/17.err"

printf 'sigInt\n' >"$s7u4_dir/18.want"
s7u4_rc=0
printf 'a\n' | env ERRAND_FAULT=poll@1=signal:INT,write@1=signal:INT build/langc-fault --engine eval run test/run/serve.lang serveSig >"$s7u4_dir/18.out" 2>"$s7u4_dir/18.err" || s7u4_rc=$?
s7u4_chk sig-second 130 RUN_BOUND "$s7u4_dir/18.want" "$s7u4_rc" "$s7u4_dir/18.out" "$s7u4_dir/18.err"

printf '1:[first]\nsigInt\nhandled\n' >"$s7u4_dir/19.want"
s7u4_fifo="$s7u4_dir/sig.fifo"
rm -f "$s7u4_fifo"
mkfifo "$s7u4_fifo"
build/langc --engine eval run test/run/serve.lang serveSig <"$s7u4_fifo" >"$s7u4_dir/19.out" 2>"$s7u4_dir/19.err" &
s7u4_spid=$!
exec 3>"$s7u4_fifo"
printf 'first\npart' >&3
s7u4_w=0
while [ "$s7u4_w" -lt 50 ]; do
  if rg -q -F '1:[first]' "$s7u4_dir/19.out" 2>/dev/null; then
    break
  fi
  sleep 0.1
  s7u4_w=$((s7u4_w + 1))
done
sleep 0.1
kill -INT "$s7u4_spid" 2>/dev/null || true
s7u4_w=0
while [ "$s7u4_w" -lt 30 ]; do
  if ! kill -0 "$s7u4_spid" 2>/dev/null; then
    break
  fi
  sleep 0.1
  s7u4_w=$((s7u4_w + 1))
done
if kill -0 "$s7u4_spid" 2>/dev/null; then
  kill -KILL "$s7u4_spid" 2>/dev/null || true
fi
s7u4_rc=0
wait "$s7u4_spid" || s7u4_rc=$?
exec 3>&-
rm -f "$s7u4_fifo"
s7u4_chk sig-real-pipe 7 - "$s7u4_dir/19.want" "$s7u4_rc" "$s7u4_dir/19.out" "$s7u4_dir/19.err"

s7u4_total=$((s7u4_total + 1))
s7u4_rc=0
printf 'mk\n' | env ERRAND_FAULT=poll@2=signal:INT build/langc-fault --engine eval run test/run/serve.lang serveSigSweep >"$s7u4_dir/20.out" 2>"$s7u4_dir/20.err" || s7u4_rc=$?
s7u4_td=$(head -n 1 "$s7u4_dir/20.out")
if [ "$s7u4_rc" -eq 7 ] && [ ! -s "$s7u4_dir/20.err" ] && [ -n "$s7u4_td" ] && [ ! -e "$s7u4_td" ] &&
   rg -q -F 'sigInt' "$s7u4_dir/20.out" && rg -q -F 'handled' "$s7u4_dir/20.out"; then
  s7u4_ok=$((s7u4_ok + 1))
else
  echo "FAIL serve eval sig-sweep: rc=$s7u4_rc td=$s7u4_td ($(head -n 1 "$s7u4_dir/20.err"))"
  fail=$((fail + 1))
fi

# 21-25. --db --engine eval run on Serve; native run and build refuse Serve with RUN_ENTRY.
s7u4_db="$s7u4_dir/serve.db"
rm -f "$s7u4_db"
s7u4_rc=0
build/langc --db "$s7u4_db" add test/run/serve.lang >"$s7u4_dir/21a.out" 2>"$s7u4_dir/21a.err" || s7u4_rc=$?
if [ "$s7u4_rc" -eq 0 ]; then
  s7u4_rc=0
  printf 'a\r\n\n12345678\ntail' | build/langc --db "$s7u4_db" --engine eval run serveLines >"$s7u4_dir/21.out" 2>"$s7u4_dir/21.err" || s7u4_rc=$?
  s7u4_chk db-eval-serve 0 - "$s7u4_dir/1.want" "$s7u4_rc" "$s7u4_dir/21.out" "$s7u4_dir/21.err"
else
  s7u4_total=$((s7u4_total + 1))
  echo "FAIL serve eval db-add-serve: rc=$s7u4_rc ($(head -n 1 "$s7u4_dir/21a.err"))"
  fail=$((fail + 1))
fi

# 22-25. S7 U5: positive native, built, and db Serve checks.
s7u4_rc=0
printf 'a\r\n\n12345678\ntail' | build/langc --engine native run test/run/serve.lang serveLines >"$s7u4_dir/22.out" 2>"$s7u4_dir/22.err" || s7u4_rc=$?
s7u4_chk native-serve 0 - "$s7u4_dir/1.want" "$s7u4_rc" "$s7u4_dir/22.out" "$s7u4_dir/22.err"

s7u4_rc=0
rm -f "$s7u4_dir/serve.exe"
build/langc build test/run/serve.lang serveLines -o "$s7u4_dir/serve.exe" >"$s7u4_dir/23b.out" 2>"$s7u4_dir/23b.err" || s7u4_rc=$?
if [ "$s7u4_rc" -ne 0 ] || [ ! -x "$s7u4_dir/serve.exe" ]; then
  s7u4_total=$((s7u4_total + 1))
  echo "FAIL serve build-serve: rc=$s7u4_rc ($(head -n 1 "$s7u4_dir/23b.err"))"
  fail=$((fail + 1))
else
  s7u4_rc=0
  printf 'a\r\n\n12345678\ntail' | "$s7u4_dir/serve.exe" >"$s7u4_dir/23.out" 2>"$s7u4_dir/23.err" || s7u4_rc=$?
  s7u4_chk build-serve 0 - "$s7u4_dir/1.want" "$s7u4_rc" "$s7u4_dir/23.out" "$s7u4_dir/23.err"
fi
rm -f "$s7u4_dir/serve.exe"

s7u4_rc=0
printf 'a\r\n\n12345678\ntail' | build/langc --db "$s7u4_db" --engine native run serveLines >"$s7u4_dir/24.out" 2>"$s7u4_dir/24.err" || s7u4_rc=$?
s7u4_chk db-native-serve 0 - "$s7u4_dir/1.want" "$s7u4_rc" "$s7u4_dir/24.out" "$s7u4_dir/24.err"

s7u4_rc=0
rm -f "$s7u4_dir/serve-db.exe"
build/langc --db "$s7u4_db" build serveLines -o "$s7u4_dir/serve-db.exe" >"$s7u4_dir/25b.out" 2>"$s7u4_dir/25b.err" || s7u4_rc=$?
if [ "$s7u4_rc" -ne 0 ] || [ ! -x "$s7u4_dir/serve-db.exe" ]; then
  s7u4_total=$((s7u4_total + 1))
  echo "FAIL serve db-build-serve: rc=$s7u4_rc ($(head -n 1 "$s7u4_dir/25b.err"))"
  fail=$((fail + 1))
else
  s7u4_rc=0
  printf 'a\r\n\n12345678\ntail' | "$s7u4_dir/serve-db.exe" >"$s7u4_dir/25.out" 2>"$s7u4_dir/25.err" || s7u4_rc=$?
  s7u4_chk db-build-serve 0 - "$s7u4_dir/1.want" "$s7u4_rc" "$s7u4_dir/25.out" "$s7u4_dir/25.err"
fi
rm -f "$s7u4_dir/serve-db.exe"

# 26-27. Non-Entry/non-Serve definitions still fail with RUN_ENTRY.
s7u4_rc=0
build/langc --engine native run test/run/serve.lang inc </dev/null >"$s7u4_dir/26.out" 2>"$s7u4_dir/26.err" || s7u4_rc=$?
s7u4_chk non-serve-run-refuse 126 RUN_ENTRY - "$s7u4_rc" "$s7u4_dir/26.out" "$s7u4_dir/26.err"

s7u4_rc=0
rm -f "$s7u4_dir/non-serve.exe"
build/langc build test/run/serve.lang inc -o "$s7u4_dir/non-serve.exe" >"$s7u4_dir/27.out" 2>"$s7u4_dir/27.err" || s7u4_rc=$?
if [ -e "$s7u4_dir/non-serve.exe" ]; then
  s7u4_total=$((s7u4_total + 1))
  echo "FAIL serve non-serve-build-refuse: output file created"
  fail=$((fail + 1))
else
  s7u4_chk non-serve-build-refuse 1 RUN_ENTRY - "$s7u4_rc" "$s7u4_dir/27.out" "$s7u4_dir/27.err"
fi

echo "serve (S7 U4/U5): $s7u4_ok/$s7u4_total checks passed"
[ "$s7u4_total" -eq 27 ] && [ "$s7u4_ok" -eq 27 ] || { echo "FAIL serve: want 27/27, got $s7u4_ok/$s7u4_total"; fail=$((fail + 1)); }

# S7 U6 and S9 U8. Check the protocol and inline tools with both compilers.
s7u6_mcp_ok=1
s7u6_tcc_rc=0
build/mcptool --inline "$tmp" >"$tmp/mcptool.tcc.out" 2>"$tmp/mcptool.tcc.err" || s7u6_tcc_rc=$?
s7u6_tcc_line=$(cat "$tmp/mcptool.tcc.out")
if [ "$s7u6_tcc_rc" -ne 0 ] || [ -s "$tmp/mcptool.tcc.err" ] || [ "$s7u6_tcc_line" != "mcptool: 294/294 checks passed" ]; then
  echo "FAIL mcptool (tcc): rc=$s7u6_tcc_rc out='$s7u6_tcc_line'"
  cat "$tmp/mcptool.tcc.err"
  fail=$((fail + 1))
  s7u6_mcp_ok=0
fi
s7u6_ub_flags="${ne_ub_flags:--std=c99 -fsanitize=undefined,integer -fno-sanitize=unsigned-integer-overflow,unsigned-shift-base -fno-sanitize-recover=all}"
if ! clang $s7u6_ub_flags -Isrc test/mcptool.c src/mcp_proto.c src/front/json.c -o "$tmp/mcptool.ub" 2>"$tmp/mcptool.ubcc.err"; then
  echo "FAIL mcptool (ubsan compile)"
  cat "$tmp/mcptool.ubcc.err"
  fail=$((fail + 1))
  s7u6_mcp_ok=0
else
  if [ -s "$tmp/mcptool.ubcc.err" ]; then
    echo "FAIL mcptool (ubsan compile stderr)"
    cat "$tmp/mcptool.ubcc.err"
    fail=$((fail + 1))
    s7u6_mcp_ok=0
  fi
  s7u6_ub_rc=0
  "$tmp/mcptool.ub" --inline "$tmp" >"$tmp/mcptool.ub.out" 2>"$tmp/mcptool.ub.err" || s7u6_ub_rc=$?
  s7u6_ub_line=$(cat "$tmp/mcptool.ub.out")
  if [ "$s7u6_ub_rc" -ne 0 ] || [ -s "$tmp/mcptool.ub.err" ] || [ "$s7u6_ub_line" != "mcptool: 294/294 checks passed" ]; then
    echo "FAIL mcptool (ubsan): rc=$s7u6_ub_rc out='$s7u6_ub_line'"
    cat "$tmp/mcptool.ub.err"
    fail=$((fail + 1))
    s7u6_mcp_ok=0
  fi
fi
if [ "$s7u6_mcp_ok" -eq 1 ]; then
  echo "mcptool: 294/294 checks passed"
fi

# S7 U7: end-to-end stdio MCP sessions, CLI byte parity, usage, and isolation.
s7u7_mcp_rc=0
sh test/mcp/check.sh build/langc "$tmp" >"$tmp/s7u7.out" 2>"$tmp/s7u7.err" || s7u7_mcp_rc=$?
cat "$tmp/s7u7.out"
s7u7_mcp_line=$(tail -n 1 "$tmp/s7u7.out")
if [ "$s7u7_mcp_rc" -ne 0 ] || [ -s "$tmp/s7u7.err" ] || [ "$s7u7_mcp_line" != "mcp (S7 U7): 42/42 checks passed" ]; then
  echo "FAIL mcp (S7 U7): rc=$s7u7_mcp_rc line='$s7u7_mcp_line'"
  cat "$tmp/s7u7.err"
  fail=$((fail + 1))
fi

# S8 U4: fmt (errand-lang S8). fmttool unit under TinyCC and under clang
# UBSan/ASan, the fmttool fixed sets, the byte fixed point of the 43 examples,
# the same Core hashes before and after fmt, and the `langc fmt` CLI contract.
s8u4_ok=0
s8u4_total=0
# s8u4_row NAME RC OUT ERR CMD...: OUT is `empty` or the exact stdout text; ERR
# is `empty` or a prefix of stderr line 1.
s8u4_row() {
  s8u4_name=$1
  s8u4_want_rc=$2
  s8u4_want_out=$3
  s8u4_want_err=$4
  shift 4
  s8u4_total=$((s8u4_total + 1))
  s8u4_rc=0
  "$@" >"$tmp/s8u4.out" 2>"$tmp/s8u4.err" || s8u4_rc=$?
  s8u4_good=1
  [ "$s8u4_rc" -eq "$s8u4_want_rc" ] || s8u4_good=0
  if [ "$s8u4_want_out" = empty ]; then
    [ ! -s "$tmp/s8u4.out" ] || s8u4_good=0
  else
    [ "$(cat "$tmp/s8u4.out")" = "$s8u4_want_out" ] || s8u4_good=0
  fi
  if [ "$s8u4_want_err" = empty ]; then
    [ ! -s "$tmp/s8u4.err" ] || s8u4_good=0
  else
    case "$(head -n 1 "$tmp/s8u4.err")" in "$s8u4_want_err"*) ;; *) s8u4_good=0 ;; esac
  fi
  if [ "$s8u4_good" -eq 1 ]; then
    s8u4_ok=$((s8u4_ok + 1))
  else
    echo "FAIL fmt $s8u4_name: exit $s8u4_rc, stdout '$(head -n 1 "$tmp/s8u4.out")', stderr '$(head -n 1 "$tmp/s8u4.err")'"
    fail=$((fail + 1))
  fi
}
# s8u4_same NAME A B: A is not empty and A and B hold the same bytes.
s8u4_same() {
  s8u4_total=$((s8u4_total + 1))
  if [ -s "$2" ] && cmp -s "$2" "$3"; then
    s8u4_ok=$((s8u4_ok + 1))
  else
    echo "FAIL fmt $1: $2 is empty or is not $3"
    fail=$((fail + 1))
  fi
}
# s8u4_hashes PROG KIT OUT: adds PROG to a fresh DB and writes the definition
# hashes and the names to OUT. A failed add or a failed read leaves OUT empty.
s8u4_hashes() {
  rm -f "$tmp/s8u4.db"
  build/langc $2 --db "$tmp/s8u4.db" add "$1" >/dev/null 2>&1 &&
    sqlite3 "$tmp/s8u4.db" "SELECT hex(hash), kind FROM defs ORDER BY 1; SELECT namespace, name, hex(hash) FROM names ORDER BY 1, 2" >"$3" 2>/dev/null ||
    : >"$3"
}

s8u4_san="${ne_ub_flags:--std=c99 -fsanitize=undefined,integer -fno-sanitize=unsigned-integer-overflow,unsigned-shift-base -fno-sanitize-recover=all} -fsanitize=address -fno-omit-frame-pointer"
s8u4_row "fmttool unit (tcc)" 0 "fmttool unit: ok" empty build/fmttool unit
s8u4_row "fmttool sanitizer compile" 0 empty empty clang $s8u4_san -Isrc test/fmttool.c src/fmt.c src/front/base.c src/front/lexer.c src/front/parser.c -o "$tmp/fmttool.san"
s8u4_row "fmttool unit (sanitizer)" 0 "fmttool unit: ok" empty "$tmp/fmttool.san" unit

# The fixed sets: parse, format, parse again, the same declarations, and a
# second format gives the same bytes. A file that does not parse is skipped.
s8u4_tests=$(rg --files -g '*.lang' test | rg -v '^test/tokens/' | sort)
for s8u4_tool in build/fmttool "$tmp/fmttool.san"; do
  s8u4_row "fixed examples ($s8u4_tool)" 0 "43 files / 0 skipped / 0 diffs" empty "$s8u4_tool" fixed examples/*.lang
  s8u4_row "fixed seed ($s8u4_tool)" 0 "1 files / 0 skipped / 0 diffs" empty "$s8u4_tool" fixed examples/seed/inventory.lang
  s8u4_row "fixed domain ($s8u4_tool)" 0 "1 files / 0 skipped / 0 diffs" empty "$s8u4_tool" fixed --domain domain/domain.lang
  s8u4_row "fixed test ($s8u4_tool)" 0 "360 files / 31 skipped / 0 diffs" empty "$s8u4_tool" fixed $s8u4_tests
  s8u4_row "fixed test --domain ($s8u4_tool)" 0 "360 files / 31 skipped / 0 diffs" empty "$s8u4_tool" fixed --domain $s8u4_tests
done

# Each example is a byte fixed point. A copy with one more space at the end of
# each code line is not canonical, fmt gives back the bytes of the example,
# and the copy has the same Core hashes as the example.
for s8u4_prog in examples/*.lang; do
  s8u4_kit=$(kit examples/kit.txt "${s8u4_prog#examples/}")
  s8u4_row "check $s8u4_prog" 0 empty empty build/langc fmt --check "$s8u4_prog"
  awk '/^[ \t]*--/ || /^[ \t]*$/ { print; next } { print $0 " " }' "$s8u4_prog" >"$tmp/s8u4-wide.lang"
  s8u4_row "check wide $s8u4_prog" 1 empty "langc: FMT_DIFF:" build/langc fmt --check "$tmp/s8u4-wide.lang"
  build/langc fmt "$tmp/s8u4-wide.lang" >"$tmp/s8u4-back.lang" 2>/dev/null || true
  s8u4_same "fmt wide $s8u4_prog" "$tmp/s8u4-back.lang" "$s8u4_prog"
  s8u4_hashes "$s8u4_prog" "$s8u4_kit" "$tmp/s8u4.h1"
  s8u4_hashes "$tmp/s8u4-wide.lang" "$s8u4_kit" "$tmp/s8u4.h2"
  s8u4_same "hashes $s8u4_prog" "$tmp/s8u4.h1" "$tmp/s8u4.h2"
done
s8u4_row "check examples/seed/inventory.lang" 0 empty empty build/langc fmt --check examples/seed/inventory.lang

# test/fmt/NAME.lang is the S7 text of a kit example (the `*` Sigma form, one
# binder for each `fun` and each arrow, spare parentheses). fmt changes tokens
# there, gives test/fmt/NAME.want, and keeps the Core hashes.
for s8u4_base in paths sigma; do
  s8u4_row "check test/fmt/$s8u4_base.lang" 1 empty "langc: FMT_DIFF:" build/langc fmt --check "test/fmt/$s8u4_base.lang"
  build/langc fmt "test/fmt/$s8u4_base.lang" >"$tmp/s8u4-$s8u4_base.lang" 2>/dev/null || true
  s8u4_same "fmt test/fmt/$s8u4_base.lang" "$tmp/s8u4-$s8u4_base.lang" "test/fmt/$s8u4_base.want"
  s8u4_hashes "test/fmt/$s8u4_base.lang" --kit "$tmp/s8u4.h1"
  s8u4_hashes "$tmp/s8u4-$s8u4_base.lang" --kit "$tmp/s8u4.h2"
  s8u4_same "hashes test/fmt/$s8u4_base.lang" "$tmp/s8u4.h1" "$tmp/s8u4.h2"
done

# The `langc fmt` CLI contract: exit 0 ok, exit 1 refusal, exit 2 usage or IO.
s8u4_f=examples/functions.lang
build/langc fmt "$s8u4_f" >"$tmp/s8u4-print.lang" 2>/dev/null || true
s8u4_same "print" "$tmp/s8u4-print.lang" "$s8u4_f"
awk '!done && !/^[ \t]*--/ && !/^[ \t]*$/ { print $0 " "; done = 1; next } { print }' "$s8u4_f" >"$tmp/s8u4-one.lang"
s8u4_row "check one byte" 1 empty "langc: FMT_DIFF:" build/langc fmt --check "$tmp/s8u4-one.lang"
: >"$tmp/s8u4-empty.lang"
printf 'def a : Nat := ?\n' >"$tmp/s8u4-badlex.lang"
printf 'def a := 1\n' >"$tmp/s8u4-badparse.lang"
s8u4_row "empty print" 0 empty empty build/langc fmt "$tmp/s8u4-empty.lang"
s8u4_row "empty check" 0 empty empty build/langc fmt --check "$tmp/s8u4-empty.lang"
s8u4_row "lex refusal" 1 empty "langc: LEX_CHAR:" build/langc fmt "$tmp/s8u4-badlex.lang"
s8u4_row "lex refusal check" 1 empty "langc: LEX_CHAR:" build/langc fmt --check "$tmp/s8u4-badlex.lang"
s8u4_row "parse refusal" 1 empty "langc: PARSE_EXPECT:" build/langc fmt "$tmp/s8u4-badparse.lang"
s8u4_row "parse refusal check" 1 empty "langc: PARSE_EXPECT:" build/langc fmt --check "$tmp/s8u4-badparse.lang"
s8u4_row "missing file" 2 empty "langc: IO:" build/langc fmt "$tmp/s8u4-none.lang"
s8u4_row "missing file check" 2 empty "langc: IO:" build/langc fmt --check "$tmp/s8u4-none.lang"
s8u4_row "usage no path" 2 empty "langc: USAGE:" build/langc fmt
s8u4_row "usage check no path" 2 empty "langc: USAGE:" build/langc fmt --check
s8u4_row "usage two checks" 2 empty "langc: USAGE:" build/langc fmt --check --check "$s8u4_f"
s8u4_row "usage check after the path" 2 empty "langc: USAGE:" build/langc fmt "$s8u4_f" --check
s8u4_row "usage two paths" 2 empty "langc: USAGE:" build/langc fmt "$s8u4_f" "$s8u4_f"
s8u4_row "usage check on check" 2 empty "langc: USAGE:" build/langc check --check "$s8u4_f"
s8u4_row "usage --kit" 2 empty "langc: USAGE:" build/langc --kit fmt "$s8u4_f"
s8u4_row "usage --db" 2 empty "langc: USAGE:" build/langc --db "$tmp/s8u4-x.db" fmt "$s8u4_f"
s8u4_row "usage --db makes no file" 0 empty empty test ! -e "$tmp/s8u4-x.db"
s8u4_row "usage --engine" 2 empty "langc: USAGE:" build/langc --engine eval fmt "$s8u4_f"

s8u4_want=212
echo "fmt (S8 U4): $s8u4_ok/$s8u4_total checks passed"
[ "$s8u4_total" -eq "$s8u4_want" ] && [ "$s8u4_ok" -eq "$s8u4_want" ] || { echo "FAIL fmt: want ${s8u4_want}/${s8u4_want}, got $s8u4_ok/$s8u4_total"; fail=$((fail + 1)); }

# S8 U5: check --json (errand-lang S8, Q-S8-4 to Q-S8-8 (a), docs/CHECK-JSON.md).
# checkjsontool unit under TinyCC and clang UBSan/ASan, source-derived hint
# table coverage, schema rows for ok/lex/parse/check/IO, 43 examples + Entry/
# Serve parity, plain text and stderr byte parity, and CLI usage rows.
s8u5_ok=0
s8u5_total=0
s8u5_pass() {
  s8u5_total=$((s8u5_total + 1))
  s8u5_ok=$((s8u5_ok + 1))
}
s8u5_fail() {
  s8u5_total=$((s8u5_total + 1))
  echo "FAIL check-json $1: $2"
  fail=$((fail + 1))
}
# s8u5_row NAME RC OUT ERR CMD...: plain command row (OUT is `empty` or exact).
s8u5_row() {
  s8u5_name=$1
  s8u5_want_rc=$2
  s8u5_want_out=$3
  s8u5_want_err=$4
  shift 4
  s8u5_rc=0
  "$@" >"$tmp/s8u5.out" 2>"$tmp/s8u5.err" || s8u5_rc=$?
  s8u5_good=1
  [ "$s8u5_rc" -eq "$s8u5_want_rc" ] || s8u5_good=0
  if [ "$s8u5_want_out" = empty ]; then
    [ ! -s "$tmp/s8u5.out" ] || s8u5_good=0
  else
    [ "$(cat "$tmp/s8u5.out")" = "$s8u5_want_out" ] || s8u5_good=0
  fi
  if [ "$s8u5_want_err" = empty ]; then
    [ ! -s "$tmp/s8u5.err" ] || s8u5_good=0
  else
    case "$(head -n 1 "$tmp/s8u5.err")" in "$s8u5_want_err"*) ;; *) s8u5_good=0 ;; esac
  fi
  if [ "$s8u5_good" -eq 1 ]; then
    s8u5_pass
  else
    s8u5_fail "$s8u5_name" "exit $s8u5_rc, stdout '$(head -n 1 "$tmp/s8u5.out")', stderr '$(head -n 1 "$tmp/s8u5.err")'"
  fi
}
# s8u5_json NAME RC MODE WANT ERR CMD...: runs CMD, validates errand-check-v1
# schema via checkjsontool parse-json, checks MODE (`exact` or `sub`) against
# WANT, and checks stderr (`empty` or prefix).
s8u5_json() {
  s8u5_name=$1
  s8u5_want_rc=$2
  s8u5_mode=$3
  s8u5_want=$4
  s8u5_want_err=$5
  shift 5
  s8u5_rc=0
  "$@" >"$tmp/s8u5.out" 2>"$tmp/s8u5.err" || s8u5_rc=$?
  s8u5_good=1
  s8u5_why=""
  [ "$s8u5_rc" -eq "$s8u5_want_rc" ] || { s8u5_good=0; s8u5_why="exit $s8u5_rc != $s8u5_want_rc"; }
  if [ "$s8u5_good" -eq 1 ] && ! build/checkjsontool parse-json "$tmp/s8u5.out" 2>"$tmp/s8u5.parse"; then
    s8u5_good=0
    s8u5_why=$(cat "$tmp/s8u5.parse")
  fi
  if [ "$s8u5_good" -eq 1 ]; then
    s8u5_got=$(cat "$tmp/s8u5.out")
    if [ "$s8u5_mode" = exact ]; then
      [ "$s8u5_got" = "$s8u5_want" ] || { s8u5_good=0; s8u5_why="stdout mismatch: $s8u5_got"; }
    else
      case "$s8u5_got" in *"$s8u5_want"*) ;; *) s8u5_good=0; s8u5_why="missing '$s8u5_want' in $s8u5_got" ;; esac
    fi
  fi
  if [ "$s8u5_good" -eq 1 ]; then
    if [ "$s8u5_want_err" = empty ]; then
      [ ! -s "$tmp/s8u5.err" ] || { s8u5_good=0; s8u5_why="unexpected stderr: $(head -n 1 "$tmp/s8u5.err")"; }
    else
      case "$(head -n 1 "$tmp/s8u5.err")" in "$s8u5_want_err"*) ;; *) s8u5_good=0; s8u5_why="stderr '$(head -n 1 "$tmp/s8u5.err")'" ;; esac
    fi
  fi
  if [ "$s8u5_good" -eq 1 ]; then
    s8u5_pass
  else
    s8u5_fail "$s8u5_name" "$s8u5_why"
  fi
}

s8u5_san="${ne_ub_flags:--std=c99 -fsanitize=undefined,integer -fno-sanitize=unsigned-integer-overflow,unsigned-shift-base -fno-sanitize-recover=all} -fsanitize=address -fno-omit-frame-pointer"
s8u5_row "checkjsontool unit (tcc)" 0 "checkjsontool unit: ok" empty build/checkjsontool unit
s8u5_row "checkjsontool sanitizer compile" 0 empty empty \
  clang $s8u5_san -Isrc -Ivendor/bearssl/inc test/checkjsontool.c src/check_json.c \
  src/front/base.c src/front/bigint.c src/front/crypto.c src/front/json.c \
  src/front/script.c src/front/lexer.c src/front/parser.c src/front/front.c src/front/imports.c \
  src/front/pattern_core.c src/front/pattern.c src/front/eval.c src/front/ops.c \
  src/front/check.c build/domain.c build/bearssl-cc/libbearssl.a -o "$tmp/checkjsontool.san"
s8u5_row "checkjsontool unit (sanitizer)" 0 "checkjsontool unit: ok" empty "$tmp/checkjsontool.san" unit

# Source-derived hint table coverage (Q-S8-7 (a)): no hand-kept code list.
if build/checkjsontool hints >"$tmp/s8u5-tbl.codes" && [ -s "$tmp/s8u5-tbl.codes" ] && env LC_ALL=C sort -c -u "$tmp/s8u5-tbl.codes"; then
  s8u5_pass
else
  s8u5_fail "hints sorted" "checkjsontool hints failed or not strictly sorted"
fi
awk '
function emit_codes(s,   rest, arg, c) {
  while (match(s, /(diag_fail(_at)?|FAIL)\([^,]+,/)) {
    rest = substr(s, RSTART + RLENGTH)
    if (match(rest, /^[^,)]+/)) {
      arg = substr(rest, RSTART, RLENGTH)
      while (match(arg, /"[A-Z][A-Z0-9_]*"/)) {
        c = substr(arg, RSTART + 1, RLENGTH - 2)
        print c
        arg = substr(arg, RSTART + RLENGTH)
      }
    }
    s = rest
  }
}
FILENAME ~ /src\/main\.c$/ {
  if (/^static int read_source\(/) in_main = 1
  else if (/^  if \(opt->command == CMD_FMT\) \{/) in_main = 2
  else if (/^  if \(opt->command == CMD_CHECK && opt->check_json\) \{/) in_main = 2
  if (in_main) emit_codes($0)
  if (in_main == 1 && /^\}/) in_main = 0
  if (in_main == 2 && /^  \}/) in_main = 0
  next
}
{ emit_codes($0) }
' src/front/check.c src/front/lexer.c src/front/parser.c src/front/imports.c src/front/eval.c \
  src/front/pattern.c src/fmt.c src/main.c | env LC_ALL=C sort -u >"$tmp/s8u5-src.codes"
s8u5_missing=$(env LC_ALL=C comm -23 "$tmp/s8u5-src.codes" "$tmp/s8u5-tbl.codes")
if [ -s "$tmp/s8u5-src.codes" ] && [ -z "$s8u5_missing" ]; then
  s8u5_pass
else
  s8u5_fail "coverage missing" "codes without hint row: $s8u5_missing"
fi
s8u5_extra=$(env LC_ALL=C comm -13 "$tmp/s8u5-src.codes" "$tmp/s8u5-tbl.codes")
if [ -s "$tmp/s8u5-tbl.codes" ] && [ -z "$s8u5_extra" ]; then
  s8u5_pass
else
  s8u5_fail "coverage extra" "hint rows without source code: $s8u5_extra"
fi
s8u5_ht_want=6c17a900c192fa56e20b0377eee25f83c3d34cbc086e0febd868dc4a374a55e5
s8u5_ht_rc=0
build/checkjsontool hints-table >"$tmp/s8u5-hints.tsv" 2>"$tmp/s8u5-hints.err" || s8u5_ht_rc=$?
s8u5_ht_got=$(shasum -a 256 <"$tmp/s8u5-hints.tsv" | cut -c1-64)
if [ "$s8u5_ht_rc" -eq 0 ] && [ ! -s "$tmp/s8u5-hints.err" ] && [ "$s8u5_ht_got" = "$s8u5_ht_want" ]; then
  s8u5_pass
else
  s8u5_fail "hints table sha256" "rc=$s8u5_ht_rc got=$s8u5_ht_got want=$s8u5_ht_want"
fi

# Schema rows for ok, Entry/Serve, lex, parse, check, and I/O faults.
: >"$tmp/s8u5-empty.lang"
printf 'def a : Nat := 1\ndef b : Nat := a\n' >"$tmp/s8u5-ok.lang"
printf '%s\n%s\n' \
  'def firstEntry : Entry := entryOf 128 0 (scriptPure ExitCode (exitCodeOf 0)) (fun (_ : Interrupt) => exit ExitCode (exitCodeOf 130))' \
  'def lineServe : Serve := serveOf 4096 8 (frameLines 1024) 512 (pack Nat (pair 0 (pair (fun (s : Nat) (_ : StdinFrame) => scPure (Sum ExitCode Nat) (inr s)) (fun (_ : Nat) (_ : StdinEnd) => scPure ExitCode (exitCodeOf 0))))) (fun (_ : Interrupt) => exit ExitCode (exitCodeOf 130))' \
  >"$tmp/s8u5-entries.lang"
printf '%s\n' \
  'def capEntry : Entry := entryOf 128 999 (scriptPure ExitCode (exitCodeOf 0)) (fun (_ : Interrupt) => exit ExitCode (exitCodeOf 130))' \
  >"$tmp/s8u5-cap.lang"
printf 'def a : Nat := 1\ndef b : Nat := ?\n' >"$tmp/s8u5-lex-char.lang"
printf 'def s : Text := "unclosed\n' >"$tmp/s8u5-lex-str.lang"
printf 'def b : Bytes := b"\\xGG"\n' >"$tmp/s8u5-lex-bytes.lang"
printf 'def s : Text := "\377"\n' >"$tmp/s8u5-lex-utf8.lang"
printf 'def := 1\n' >"$tmp/s8u5-parse-nodef.lang"
awk 'BEGIN { printf "def d : Nat := "; for (i = 0; i < 1050; i++) printf "("; printf "1"; for (i = 0; i < 1050; i++) printf ")"; printf "\n" }' >"$tmp/s8u5-parse-depth.lang"
printf 'def a : Nat := 1\ndef b : Nat := 2\n\ndef bad : Nat := true\n' >"$tmp/s8u5-prefix.lang"
printf 'def dup : Nat := 1\n\ndef dup : Nat := 2\n' >"$tmp/s8u5-dup.lang"
dd if=/dev/zero bs=1048577 count=1 2>/dev/null | tr '\000' ' ' >"$tmp/s8u5-big.lang"

s8u5_json "ok empty" 0 exact \
  '{"schema":"errand-check-v1","ok":true,"counts":{"parsed":0,"typed":0,"laws":0,"domain":{"defs":93,"laws":0}},"entries":[],"diagnostics":[]}' \
  empty build/langc check --json "$tmp/s8u5-empty.lang"
s8u5_json "ok guest simple" 0 exact \
  '{"schema":"errand-check-v1","ok":true,"counts":{"parsed":2,"typed":2,"laws":0,"domain":{"defs":93,"laws":0}},"entries":[],"diagnostics":[]}' \
  empty build/langc check --json "$tmp/s8u5-ok.lang"
s8u5_json "ok entries and serve" 0 exact \
  '{"schema":"errand-check-v1","ok":true,"counts":{"parsed":2,"typed":2,"laws":0,"domain":{"defs":93,"laws":0}},"entries":[{"kind":"entry","name":"firstEntry","budget":128,"cleanup":0,"statecap":null,"peak":2182821122},{"kind":"serve","name":"lineServe","budget":4096,"cleanup":8,"statecap":512,"peak":2182825090}],"diagnostics":[]}' \
  empty build/langc check --json "$tmp/s8u5-entries.lang"
s8u5_json "ok entry cleanup cap" 0 exact \
  '{"schema":"errand-check-v1","ok":true,"counts":{"parsed":1,"typed":1,"laws":0,"domain":{"defs":93,"laws":0}},"entries":[{"kind":"entry","name":"capEntry","budget":128,"cleanup":256,"statecap":null,"peak":2182821122}],"diagnostics":[]}' \
  empty build/langc check --json "$tmp/s8u5-cap.lang"
s8u5_json "ok kit" 0 exact \
  '{"schema":"errand-check-v1","ok":true,"counts":{"parsed":8,"typed":8,"laws":0,"domain":{"defs":93,"laws":0}},"entries":[],"diagnostics":[]}' \
  empty build/langc --kit check --json examples/functions.lang
s8u5_json "refuse lex char" 1 exact \
  "{\"schema\":\"errand-check-v1\",\"ok\":false,\"counts\":{\"parsed\":0,\"typed\":0,\"laws\":0,\"domain\":{\"defs\":0,\"laws\":0}},\"entries\":[],\"diagnostics\":[{\"code\":\"LEX_CHAR\",\"def\":\"\",\"line\":2,\"col\":16,\"message\":\"$tmp/s8u5-lex-char.lang:2:16: unexpected byte 0x3f\",\"hint\":\"Remove the unexpected character or separate the number literal from the following identifier.\"}]}" \
  "langc: LEX_CHAR: -:" build/langc check --json "$tmp/s8u5-lex-char.lang"
s8u5_json "refuse lex string" 1 sub \
  '"code":"LEX_STRING","def":"","line":1,"col":17,' \
  "langc: LEX_STRING: -:" build/langc check --json "$tmp/s8u5-lex-str.lang"
s8u5_json "refuse lex bytes" 1 sub \
  '"code":"LEX_BYTES","def":"","line":1,"col":22,' \
  "langc: LEX_BYTES: -:" build/langc check --json "$tmp/s8u5-lex-bytes.lang"
s8u5_json "refuse lex utf8" 1 sub \
  '"code":"LEX_UTF8","def":"","line":1,"col":18,' \
  "langc: LEX_UTF8: -:" build/langc check --json "$tmp/s8u5-lex-utf8.lang"
s8u5_json "refuse parse in def" 1 exact \
  '{"schema":"errand-check-v1","ok":false,"counts":{"parsed":0,"typed":0,"laws":0,"domain":{"defs":0,"laws":0}},"entries":[],"diagnostics":[{"code":"PARSE_EXPECT","def":"x","line":2,"col":1,"message":"test/parse/unclosed.lang:2:1: expected '\'')'\'', found end of input","hint":"Insert the expected token or close the open delimiter at the reported line and column."}]}' \
  "langc: PARSE_EXPECT: x:" build/langc check --json test/parse/unclosed.lang
s8u5_json "refuse parse before def" 1 sub \
  '"code":"PARSE_EXPECT","def":"","line":1,"col":5,' \
  "langc: PARSE_EXPECT: -:" build/langc check --json "$tmp/s8u5-parse-nodef.lang"
s8u5_json "refuse parse depth" 1 sub \
  '"code":"PARSE_DEPTH","def":"d","line":1,' \
  "langc: PARSE_DEPTH: d:" build/langc check --json "$tmp/s8u5-parse-depth.lang"
s8u5_json "refuse check rec" 1 exact \
  '{"schema":"errand-check-v1","ok":false,"counts":{"parsed":1,"typed":0,"laws":0,"domain":{"defs":93,"laws":0}},"entries":[],"diagnostics":[{"code":"REFUSE_REC","def":"loop","line":1,"col":1,"message":"def rec is refused (rule R3); use fold or unfold","hint":"Remove rec and rewrite the loop with structural fold or guarded unfold."}]}' \
  "langc: REFUSE_REC: loop:" build/langc check --json test/check/rec.lang
s8u5_json "refuse check prefix" 1 sub \
  '"counts":{"parsed":3,"typed":2,"laws":0,"domain":{"defs":93,"laws":0}},"entries":[],"diagnostics":[{"code":"TYPE_MISMATCH","def":"bad","line":4,"col":1,' \
  "langc: TYPE_MISMATCH: bad:" build/langc check --json "$tmp/s8u5-prefix.lang"
s8u5_json "refuse check dup name" 1 sub \
  '"counts":{"parsed":2,"typed":1,"laws":0,"domain":{"defs":93,"laws":0}},"entries":[],"diagnostics":[{"code":"REFUSE_NAME","def":"dup","line":3,"col":1,' \
  "langc: REFUSE_NAME: dup:" build/langc check --json "$tmp/s8u5-dup.lang"
s8u5_json "refuse check guest kit" 1 sub \
  '"counts":{"parsed":8,"typed":1,"laws":0,"domain":{"defs":93,"laws":0}},"entries":[],"diagnostics":[{"code":"REFUSE_KIT","def":"next","line":3,"col":1,' \
  "langc: REFUSE_KIT: next:" build/langc check --json examples/functions.lang
s8u5_json "fault io missing" 2 exact \
  "{\"schema\":\"errand-check-v1\",\"ok\":false,\"counts\":{\"parsed\":0,\"typed\":0,\"laws\":0,\"domain\":{\"defs\":0,\"laws\":0}},\"entries\":[],\"diagnostics\":[{\"code\":\"IO\",\"def\":\"\",\"line\":null,\"col\":null,\"message\":\"cannot open $tmp/s8u5-none.lang\",\"hint\":\"Verify that the file path exists and is readable.\"}]}" \
  "langc: IO: -:" build/langc check --json "$tmp/s8u5-none.lang"
s8u5_json "fault io size" 2 exact \
  "{\"schema\":\"errand-check-v1\",\"ok\":false,\"counts\":{\"parsed\":0,\"typed\":0,\"laws\":0,\"domain\":{\"defs\":0,\"laws\":0}},\"entries\":[],\"diagnostics\":[{\"code\":\"IO_SIZE\",\"def\":\"\",\"line\":null,\"col\":null,\"message\":\"$tmp/s8u5-big.lang is larger than 1048576 bytes\",\"hint\":\"Reduce the source file size so it does not exceed the 1048576-byte limit.\"}]}" \
  "langc: IO_SIZE: -:" build/langc check --json "$tmp/s8u5-big.lang"
s8u5_json "fault io escaping" 2 sub \
  '\"q\"\\s.lang' \
  "langc: IO: -:" build/langc check --json "$tmp/no-such-\"q\"\\s.lang"

# All 43 examples plus multi-Entry (test/run/fs.lang) and multi-Serve
# (test/run/serve.lang): valid schema and exact entries parity with text check.
s8u5_check_entries_parity() {
  s8u5_p_prog=$1
  s8u5_p_kit=$2
  s8u5_p_rc1=0
  s8u5_p_rc2=0
  build/langc $s8u5_p_kit check "$s8u5_p_prog" >"$tmp/s8u5-p.txt" 2>"$tmp/s8u5-p.terr" || s8u5_p_rc1=$?
  build/langc $s8u5_p_kit check --json "$s8u5_p_prog" >"$tmp/s8u5-p.json" 2>"$tmp/s8u5-p.jerr" || s8u5_p_rc2=$?
  s8u5_p_want=$(awk '
    BEGIN { printf "\"entries\":[" ; first = 1 }
    $1 == "entry" {
      b = $3; sub(/^budget=/, "", b)
      c = $4; sub(/^cleanup=/, "", c)
      p = $5; sub(/^peak=/, "", p)
      if (!first) printf ","
      first = 0
      printf "{\"kind\":\"entry\",\"name\":\"%s\",\"budget\":%s,\"cleanup\":%s,\"statecap\":null,\"peak\":%s}", $2, b, c, p
    }
    $1 == "serve" {
      b = $3; sub(/^budget=/, "", b)
      c = $4; sub(/^cleanup=/, "", c)
      s = $5; sub(/^statecap=/, "", s)
      p = $6; sub(/^peak=/, "", p)
      if (!first) printf ","
      first = 0
      printf "{\"kind\":\"serve\",\"name\":\"%s\",\"budget\":%s,\"cleanup\":%s,\"statecap\":%s,\"peak\":%s}", $2, b, c, s, p
    }
    END { printf "],\"diagnostics\":[]" }
  ' "$tmp/s8u5-p.txt")
  s8u5_p_got=$(cat "$tmp/s8u5-p.json")
  if [ "$s8u5_p_rc1" -eq 0 ] && [ "$s8u5_p_rc2" -eq 0 ] && [ ! -s "$tmp/s8u5-p.terr" ] && [ ! -s "$tmp/s8u5-p.jerr" ] &&
     build/checkjsontool parse-json "$tmp/s8u5-p.json" 2>/dev/null; then
    case "$s8u5_p_got" in
      *'"ok":true,'*"$s8u5_p_want"*) s8u5_pass ;;
      *) s8u5_fail "parity $s8u5_p_prog" "entries mismatch" ;;
    esac
  else
    s8u5_fail "parity $s8u5_p_prog" "rc=($s8u5_p_rc1,$s8u5_p_rc2)"
  fi
}
for s8u5_prog in examples/*.lang; do
  s8u5_check_entries_parity "$s8u5_prog" "$(kit examples/kit.txt "${s8u5_prog#examples/}")"
done
s8u5_check_entries_parity test/run/fs.lang ""
s8u5_check_entries_parity test/run/serve.lang ""

# Plain text mode byte parity and stderr parity between text and JSON modes.
printf 'entry firstEntry budget=128 cleanup=0 peak=2182821122\nserve lineServe budget=4096 cleanup=8 statecap=512 peak=2182825090\nok\n' >"$tmp/s8u5-want-text.out"
build/langc check "$tmp/s8u5-entries.lang" >"$tmp/s8u5-got-text.out" 2>"$tmp/s8u5-got-text.err" && [ ! -s "$tmp/s8u5-got-text.err" ] && cmp -s "$tmp/s8u5-got-text.out" "$tmp/s8u5-want-text.out" && s8u5_pass || s8u5_fail "text parity entries" "plain check output changed"
s8u5_row "text parity kit" 0 "ok" empty build/langc --kit check examples/functions.lang
s8u5_stderr_parity() {
  s8u5_sp_name=$1
  s8u5_sp_rc=$2
  s8u5_sp_prog=$3
  s8u5_r1=0
  s8u5_r2=0
  build/langc check "$s8u5_sp_prog" >"$tmp/s8u5-sp1.out" 2>"$tmp/s8u5-sp1.err" || s8u5_r1=$?
  build/langc check --json "$s8u5_sp_prog" >"$tmp/s8u5-sp2.out" 2>"$tmp/s8u5-sp2.err" || s8u5_r2=$?
  if [ "$s8u5_r1" -eq "$s8u5_sp_rc" ] && [ "$s8u5_r2" -eq "$s8u5_sp_rc" ] && [ ! -s "$tmp/s8u5-sp1.out" ] && [ -s "$tmp/s8u5-sp1.err" ] && cmp -s "$tmp/s8u5-sp1.err" "$tmp/s8u5-sp2.err"; then
    s8u5_pass
  else
    s8u5_fail "stderr parity $s8u5_sp_name" "rc=($s8u5_r1,$s8u5_r2) or stderr differs"
  fi
}
s8u5_stderr_parity lex 1 "$tmp/s8u5-lex-char.lang"
s8u5_stderr_parity parse 1 test/parse/unclosed.lang
s8u5_stderr_parity check 1 test/check/rec.lang
s8u5_stderr_parity io 2 "$tmp/s8u5-none.lang"

# docs/CHECK-JSON.md section 7 examples must equal live check --json stdout byte for byte (Q-S8-13 (a)).
rm -f "$tmp"/s8u5-doc*.json
s8u5_dn=$(awk -v d="$tmp" '$0 == "```json" { n++; f = 1; next } f && $0 == "```" { f = 0; next } f { print > (d "/s8u5-doc" n ".json") } END { print n + 0 }' docs/CHECK-JSON.md 2>/dev/null) || s8u5_dn=0
if [ "$s8u5_dn" = 4 ]; then
  s8u5_pass
else
  s8u5_fail "docs/CHECK-JSON.md blocks" "got $s8u5_dn json blocks, want 4"
fi
s8u5_doc_eq() {
  s8u5_de_n=$1
  s8u5_de_rc=$2
  shift 2
  s8u5_de_got=0
  "$@" >"$tmp/s8u5-de.out" 2>"$tmp/s8u5-de.err" || s8u5_de_got=$?
  if [ "$s8u5_de_got" -eq "$s8u5_de_rc" ] && [ -f "$tmp/s8u5-doc$s8u5_de_n.json" ] && cmp -s "$tmp/s8u5-de.out" "$tmp/s8u5-doc$s8u5_de_n.json"; then
    s8u5_pass
  else
    s8u5_fail "docs/CHECK-JSON.md example $s8u5_de_n" "rc=$s8u5_de_got (want $s8u5_de_rc) or stdout differs from doc block"
  fi
}
s8u5_doc_eq 1 0 build/langc check --json "$tmp/s8u5-entries.lang"
s8u5_doc_eq 2 1 build/langc check --json test/check/rec.lang
s8u5_doc_eq 3 1 build/langc check --json test/parse/unclosed.lang
mkdir -p "$tmp/s8u5-empty-dir"
s8u5_abs_langc="$(pwd)/build/langc"
s8u5_de_got=0
( cd "$tmp/s8u5-empty-dir" && "$s8u5_abs_langc" check --json missing.lang ) >"$tmp/s8u5-de.out" 2>"$tmp/s8u5-de.err" || s8u5_de_got=$?
if [ "$s8u5_de_got" -eq 2 ] && [ -f "$tmp/s8u5-doc4.json" ] && cmp -s "$tmp/s8u5-de.out" "$tmp/s8u5-doc4.json"; then
  s8u5_pass
else
  s8u5_fail "docs/CHECK-JSON.md example 4" "rc=$s8u5_de_got (want 2) or stdout differs from doc block"
fi

# CLI usage rows: exit 2, empty stdout (no JSON), langc: USAGE: on stderr.
s8u5_f=examples/functions.lang
s8u5_row "usage json no path" 2 empty "langc: USAGE:" build/langc check --json
s8u5_row "usage dup json" 2 empty "langc: USAGE:" build/langc check --json --json "$s8u5_f"
s8u5_row "usage trailing dup json" 2 empty "langc: USAGE:" build/langc check --json "$s8u5_f" --json
s8u5_row "usage json after path" 2 empty "langc: USAGE:" build/langc check "$s8u5_f" --json
s8u5_row "usage extra arg" 2 empty "langc: USAGE:" build/langc check --json "$s8u5_f" "$s8u5_f"
s8u5_row "usage prefix json" 2 empty "langc: USAGE:" build/langc --json check "$s8u5_f"
s8u5_row "usage json on fmt" 2 empty "langc: USAGE:" build/langc fmt --json "$s8u5_f"
s8u5_row "usage json on eval" 2 empty "langc: USAGE:" build/langc eval --json "$s8u5_f" id
s8u5_row "usage json on add" 2 empty "langc: USAGE:" build/langc add --json "$s8u5_f"
s8u5_row "usage native on check json" 2 empty "langc: USAGE:" build/langc --engine native check --json "$s8u5_f"

s8u5_want=92
echo "check --json (S8 U5): $s8u5_ok/$s8u5_total checks passed"
[ "$s8u5_total" -eq "$s8u5_want" ] && [ "$s8u5_ok" -eq "$s8u5_want" ] || { echo "FAIL check-json: want ${s8u5_want}/${s8u5_want}, got $s8u5_ok/$s8u5_total"; fail=$((fail + 1)); }

# S8 U6: SKILL.md (errand-lang S8, Q-S8-9 (a)). Frontmatter, the fixed section
# set, the 7 verbs, 5 fenced blocks byte-equal to examples/skill/g1..g5.lang,
# and for each example: check, check --json, fmt --check, and run rows with a
# pinned exit code and exact stdout on the default engine and on the evaluator.
s8u6_ok=0
s8u6_total=0
s8u6_pass() {
  s8u6_total=$((s8u6_total + 1))
  s8u6_ok=$((s8u6_ok + 1))
}
s8u6_fail() {
  s8u6_total=$((s8u6_total + 1))
  echo "FAIL skill $1: $2"
  fail=$((fail + 1))
}
s8u6_head=$(awk 'NR == 1 && $0 == "---" { a = 1 } NR == 2 && $0 == "name: errand-lang" { b = 1 } NR == 3 && /^description: [A-Z]/ && length($0) >= 60 && $0 !~ /: .*: / { c = 1 } NR == 4 && $0 == "---" { d = 1 } END { print a + b + c + d }' SKILL.md 2>/dev/null) || s8u6_head=0
if [ "$s8u6_head" = 4 ]; then s8u6_pass; else s8u6_fail frontmatter "got $s8u6_head of 4 frontmatter lines"; fi
s8u6_secs=$(awk '/^```/ { f = !f; next } !f && /^#/ { printf "%s|", $0 }' SKILL.md 2>/dev/null) || s8u6_secs=
if [ "$s8u6_secs" = '# errand-lang|## When to use|## The loop|## Commands|## Diagnostics|## Examples|' ]; then s8u6_pass; else s8u6_fail sections "got $s8u6_secs"; fi
rm -f "$tmp"/s8u6-b*.lang
s8u6_nblk=$(awk -v d="$tmp" '$0 == "```errand" { n++; f = 1; next } f && $0 == "```" { f = 0; next } f { print > (d "/s8u6-b" n ".lang") } END { print n + 0 }' SKILL.md 2>/dev/null) || s8u6_nblk=0
if [ "$s8u6_nblk" = 5 ]; then s8u6_pass; else s8u6_fail blocks "got $s8u6_nblk fenced errand blocks, want 5"; fi
s8u6_verbs=0
for s8u6_v in 'langc fmt [--check] PROG' 'langc check [--json] PROG' 'add PROG' 'query FORM ARG' 'run PROG NAME' 'build PROG NAME' 'langc [--db PATH] mcp'; do
  if rg -q -F -- "$s8u6_v" SKILL.md; then s8u6_verbs=$((s8u6_verbs + 1)); fi
done
if [ "$s8u6_verbs" -eq 7 ]; then s8u6_pass; else s8u6_fail verbs "got $s8u6_verbs of 7 verb forms"; fi
for s8u6_n in 1 2 3 4 5; do
  s8u6_p="examples/skill/g$s8u6_n.lang"
  if [ -f "$tmp/s8u6-b$s8u6_n.lang" ] && cmp -s "$tmp/s8u6-b$s8u6_n.lang" "$s8u6_p"; then
    s8u6_pass
  else
    s8u6_fail "block g$s8u6_n" "the fenced block is not byte-equal to $s8u6_p"
  fi
  s8u6_rc=0
  s8u6_out=$(build/langc check "$s8u6_p" 2>&1) || s8u6_rc=$?
  if [ "$s8u6_rc" -eq 0 ] && [ "$(printf '%s\n' "$s8u6_out" | tail -n 1)" = ok ]; then
    s8u6_pass
  else
    s8u6_fail "check g$s8u6_n" "rc=$s8u6_rc: $s8u6_out"
  fi
  s8u6_rc=0
  build/langc check --json "$s8u6_p" >"$tmp/s8u6.json" 2>"$tmp/s8u6.err" || s8u6_rc=$?
  if [ "$s8u6_rc" -eq 0 ] && [ ! -s "$tmp/s8u6.err" ] \
    && build/checkjsontool parse-json "$tmp/s8u6.json" >/dev/null 2>&1 \
    && rg -q -F '"schema":"errand-check-v1","ok":true' "$tmp/s8u6.json" \
    && rg -q -F '"name":"main"' "$tmp/s8u6.json" \
    && rg -q -F '"diagnostics":[]' "$tmp/s8u6.json"; then
    s8u6_pass
  else
    s8u6_fail "check --json g$s8u6_n" "rc=$s8u6_rc: $(head -c 200 "$tmp/s8u6.json")"
  fi
  s8u6_rc=0
  s8u6_out=$(build/langc fmt --check "$s8u6_p" 2>&1) || s8u6_rc=$?
  if [ "$s8u6_rc" -eq 0 ] && [ -z "$s8u6_out" ]; then
    s8u6_pass
  else
    s8u6_fail "fmt --check g$s8u6_n" "rc=$s8u6_rc: $s8u6_out"
  fi
done
# s8u6_run NAME RC WANT STDIN ARGS...: runs `langc run ARGS` (the default
# engine) and `langc --engine eval run ARGS` with stdin from STDIN. WANT is
# the exact stdout in printf form. Stderr must be empty.
s8u6_run() {
  s8u6_name=$1
  s8u6_want_rc=$2
  s8u6_want=$3
  s8u6_in=$4
  shift 4
  printf "$s8u6_want" >"$tmp/s8u6.want"
  for s8u6_e in default eval; do
    s8u6_rc=0
    if [ "$s8u6_e" = default ]; then
      build/langc run "$@" <"$s8u6_in" >"$tmp/s8u6.out" 2>"$tmp/s8u6.err" || s8u6_rc=$?
    else
      build/langc --engine eval run "$@" <"$s8u6_in" >"$tmp/s8u6.out" 2>"$tmp/s8u6.err" || s8u6_rc=$?
    fi
    if [ "$s8u6_rc" -eq "$s8u6_want_rc" ] && [ ! -s "$tmp/s8u6.err" ] && cmp -s "$tmp/s8u6.out" "$tmp/s8u6.want"; then
      s8u6_pass
    else
      s8u6_fail "run $s8u6_name [$s8u6_e]" "rc=$s8u6_rc (want $s8u6_want_rc) out=$(head -c 200 "$tmp/s8u6.out") err=$(head -n 1 "$tmp/s8u6.err")"
    fi
  done
}
# 16 bytes (the cap of g3), 17 bytes (1 byte over the cap), and 6 stdin lines
# for g5: 2 empty lines, 1 line over the 32-byte frame cap, no last newline.
printf '0123456789abcde\n' >"$tmp/s8u6-cap.txt"
printf '0123456789abcdef\n' >"$tmp/s8u6-over.txt"
printf 'alpha\n\nbeta\nthis line is longer than thirty-two bytes in all\n\ngamma' >"$tmp/s8u6-lines.txt"
rm -f "$tmp/s8u6-none.txt"
s8u6_run g1 0 '385\n' /dev/null examples/skill/g1.lang main
s8u6_run g2 0 'ERRAND 42\n' /dev/null examples/skill/g2.lang main
s8u6_run "g3 at the cap" 0 '0123456789abcde\n' /dev/null examples/skill/g3.lang main "$tmp/s8u6-cap.txt"
s8u6_run "g3 capOver" 3 'capOver: the file is larger than 16 bytes\n' /dev/null examples/skill/g3.lang main "$tmp/s8u6-over.txt"
s8u6_run "g3 missing file" 1 'read failed\n' /dev/null examples/skill/g3.lang main "$tmp/s8u6-none.txt"
s8u6_run "g3 no argument" 2 'usage: g3 PATH\n' /dev/null examples/skill/g3.lang main
s8u6_run g4 0 'exit 0: hello from a child\n' /dev/null examples/skill/g4.lang main
s8u6_run g5 0 '1: alpha\n2: beta\nskip: line over 32 bytes\n3: gamma\nkept 3\n' "$tmp/s8u6-lines.txt" examples/skill/g5.lang main

s8u6_want=40
echo "skill (S8 U6): $s8u6_ok/$s8u6_total checks passed"
[ "$s8u6_total" -eq "$s8u6_want" ] && [ "$s8u6_ok" -eq "$s8u6_want" ] || { echo "FAIL skill: want ${s8u6_want}/${s8u6_want}, got $s8u6_ok/$s8u6_total"; fail=$((fail + 1)); }

# S8 U7: tokens (15 twins pinned by sha256, toktool TinyCC + UBSan/ASan,
# docs/TOKENS.md table verified with 0 drift, negative rows; no python3/rustc).
s8u7_total=0
s8u7_ok=0
s8u7_pass() { s8u7_total=$((s8u7_total + 1)); s8u7_ok=$((s8u7_ok + 1)); }
s8u7_fail() { s8u7_total=$((s8u7_total + 1)); echo "FAIL tokens $1: $2"; fail=$((fail + 1)); }

s8u7_pin() {
  s8u7_got=$(shasum -a 256 "test/tokens/$1" 2>/dev/null | cut -c1-64)
  if [ "$s8u7_got" = "$2" ]; then
    s8u7_pass
  else
    s8u7_fail "sha256 $1" "got=$s8u7_got want=$2"
  fi
}
s8u7_pin g1.lang f8120c68bf1e14b3edb3a29b6f471647e79f961a8e0f986a7aaef414d8ec51f4
s8u7_pin g1.py   634f24208bc4bdc9e84b1732a03019f7ae29ce4f86574dcbf2e62544116f44e9
s8u7_pin g1.rs   6c236d78660ac693c60ee068cb9fe9222774c53fff76c1e3b6a606a45cfa3e28
s8u7_pin g2.lang 4454942ad9fc25f942ead1f2921685c08a453893e0227ca27501b587dd6e3010
s8u7_pin g2.py   eacb689eb1965edbd0d180e30ab1f554d98eed2907b30ead80414cd375511f2e
s8u7_pin g2.rs   a4627803ba8226654d53e4336ad36bebe906460c1a17d1488c754cc3732058ff
s8u7_pin g3.lang fa32773ab30e4c67c76bb4b67a661f8606d3e7c44ca492524f2ca3328ca86121
s8u7_pin g3.py   5f88ac32ae4379aa126cae0391793190d9927b5dc8523c7fa0e717d55af4f198
s8u7_pin g3.rs   661a1373f84cc9c8d59b55a427d954f412d5fe5640c5f598529f10f589b5bbc9
s8u7_pin g4.lang b55f1572d7bf174d123d777e60c5f9886511e7dc32ecbe3bb326a8def38c8d5d
s8u7_pin g4.py   fb80b1d1a6f0d57a7a724c8c533ad6c53570d947c12e7e21c8fde0389a54d9fd
s8u7_pin g4.rs   0010a6ffa5a72a2ec73a1bc15904d28b410353e120d2b95c8236e4b4c520326f
s8u7_pin g5.lang e49034bc4abe1fc1429bec94b86e85af5a03a8b61bf0c1e5315fdd92ad65828f
s8u7_pin g5.py   6b704238a6133242dbb30bbc59b4a856b589944eb3805c55e557496160e1a0c9
s8u7_pin g5.rs   aca182bcff891650c189322d0628673865874edaaaa7082fe0b29ac74fcf64b3

s8u7_nfiles=$(rg --files test/tokens | wc -l | tr -d ' ')
if [ "$s8u7_nfiles" = "15" ]; then
  s8u7_pass
else
  s8u7_fail "file count" "got=$s8u7_nfiles want=15"
fi

for s8u7_n in 1 2 3 4 5; do
  if cmp -s "examples/skill/g$s8u7_n.lang" "test/tokens/g$s8u7_n.lang"; then
    s8u7_pass
  else
    s8u7_fail "cmp g$s8u7_n.lang" "differs from examples/skill/g$s8u7_n.lang"
  fi
  s8u7_rc=0
  s8u7_out=$(build/langc check "test/tokens/g$s8u7_n.lang" 2>&1) || s8u7_rc=$?
  s8u7_last=$(printf '%s\n' "$s8u7_out" | tail -n 1)
  if [ "$s8u7_rc" -eq 0 ] && [ "$s8u7_last" = "ok" ]; then
    s8u7_pass
  else
    s8u7_fail "check g$s8u7_n.lang" "rc=$s8u7_rc out=$s8u7_out"
  fi
  s8u7_rc=0
  s8u7_out=$(build/langc fmt --check "test/tokens/g$s8u7_n.lang" 2>&1) || s8u7_rc=$?
  if [ "$s8u7_rc" -eq 0 ] && [ -z "$s8u7_out" ]; then
    s8u7_pass
  else
    s8u7_fail "fmt --check g$s8u7_n.lang" "rc=$s8u7_rc out=$s8u7_out"
  fi
done

s8u7_san="${ne_ub_flags:--std=c99 -fsanitize=undefined,integer -fno-sanitize=unsigned-integer-overflow,unsigned-shift-base -fno-sanitize-recover=all} -fsanitize=address -fno-omit-frame-pointer"
s8u7_rc=0
clang $s8u7_san -Isrc test/toktool.c src/front/base.c -o "$tmp/toktool.san" >"$tmp/s8u7.out" 2>"$tmp/s8u7.err" || s8u7_rc=$?
if [ "$s8u7_rc" -eq 0 ] && [ ! -s "$tmp/s8u7.out" ] && [ ! -s "$tmp/s8u7.err" ]; then
  s8u7_pass
else
  s8u7_fail "toktool sanitizer compile" "rc=$s8u7_rc err=$(head -n 1 "$tmp/s8u7.err")"
fi

mkdir -p "$tmp/s8u7-rules"
for s8u7_rt in g1 g2 g3 g4 g5; do
  for s8u7_re in lang py rs; do
    printf 'a\n' >"$tmp/s8u7-rules/${s8u7_rt}.${s8u7_re}"
  done
done
printf "a1234++\n's't'm'd're've'll'S'RE abc \n  ++\n   9  " >"$tmp/s8u7-rules/g1.lang"

for s8u7_tool in build/toktool "$tmp/toktool.san"; do
  s8u7_rc=0
  s8u7_out=$("$s8u7_tool" --unit 2>&1) || s8u7_rc=$?
  if [ "$s8u7_rc" -eq 0 ] && [ "$s8u7_out" = "toktool unit: ok" ]; then
    s8u7_pass
  else
    s8u7_fail "unit ($s8u7_tool)" "rc=$s8u7_rc out=$s8u7_out"
  fi
  s8u7_rc=0
  s8u7_out=$("$s8u7_tool" --verify docs/TOKENS.md test/tokens 2>&1) || s8u7_rc=$?
  if [ "$s8u7_rc" -eq 0 ] && [ "$s8u7_out" = "tokens: 5 tasks x 3 langs verified (0 drift)" ]; then
    s8u7_pass
  else
    s8u7_fail "verify ($s8u7_tool)" "rc=$s8u7_rc out=$s8u7_out"
  fi
  s8u7_rc=0
  s8u7_row=$("$s8u7_tool" "$tmp/s8u7-rules" | rg '^\| g1 \| errand \|') || s8u7_rc=$?
  if [ "$s8u7_rc" -eq 0 ] && [ "$s8u7_row" = "| g1 | errand | 21 | 47 | 4 |" ]; then
    s8u7_pass
  else
    s8u7_fail "rules 1..7 ($s8u7_tool)" "rc=$s8u7_rc got=[$s8u7_row]"
  fi
done

s8u7_neg() {
  s8u7_tag=$1
  s8u7_wrc=$2
  shift 2
  s8u7_rc=0
  "$@" >"$tmp/s8u7-neg.out" 2>"$tmp/s8u7-neg.err" || s8u7_rc=$?
  if [ "$s8u7_rc" -eq "$s8u7_wrc" ] && [ ! -s "$tmp/s8u7-neg.out" ] && [ -s "$tmp/s8u7-neg.err" ]; then
    s8u7_pass
  else
    s8u7_fail "neg $s8u7_tag" "rc=$s8u7_rc (want $s8u7_wrc) out=$(head -c 80 "$tmp/s8u7-neg.out") err=$(head -n 1 "$tmp/s8u7-neg.err")"
  fi
}

cp docs/TOKENS.md "$tmp/s8u7-drift.md"
sd '\| 168 \|' '| 169 |' "$tmp/s8u7-drift.md"
s8u7_neg "drift (tcc)" 1 build/toktool --verify "$tmp/s8u7-drift.md" test/tokens
s8u7_neg "drift (san)" 1 "$tmp/toktool.san" --verify "$tmp/s8u7-drift.md" test/tokens

mkdir -p "$tmp/s8u7-missing"
cp test/tokens/g*.lang test/tokens/g*.py test/tokens/g*.rs "$tmp/s8u7-missing/"
rm -f "$tmp/s8u7-missing/g5.rs"
s8u7_neg "missing twin" 1 build/toktool "$tmp/s8u7-missing"

mkdir -p "$tmp/s8u7-extra"
cp test/tokens/g*.lang test/tokens/g*.py test/tokens/g*.rs "$tmp/s8u7-extra/"
printf 'a\n' >"$tmp/s8u7-extra/extra.lang"
s8u7_neg "extra file (tcc)" 1 build/toktool "$tmp/s8u7-extra"
s8u7_neg "extra file (san)" 1 "$tmp/toktool.san" "$tmp/s8u7-extra"

mkdir -p "$tmp/s8u7-nonascii"
cp test/tokens/g*.lang test/tokens/g*.py test/tokens/g*.rs "$tmp/s8u7-nonascii/"
printf '\200' >>"$tmp/s8u7-nonascii/g1.lang"
s8u7_neg "non-ASCII" 1 build/toktool "$tmp/s8u7-nonascii"

mkdir -p "$tmp/s8u7-nul"
cp test/tokens/g*.lang test/tokens/g*.py test/tokens/g*.rs "$tmp/s8u7-nul/"
printf '\000' >>"$tmp/s8u7-nul/g1.lang"
s8u7_neg "NUL byte" 1 build/toktool "$tmp/s8u7-nul"

mkdir -p "$tmp/s8u7-empty"
cp test/tokens/g*.lang test/tokens/g*.py test/tokens/g*.rs "$tmp/s8u7-empty/"
: >"$tmp/s8u7-empty/g1.lang"
s8u7_neg "empty file" 1 build/toktool "$tmp/s8u7-empty"

cp docs/TOKENS.md "$tmp/s8u7-baddoc.md"
printf '\000' >>"$tmp/s8u7-baddoc.md"
s8u7_neg "malformed doc" 1 build/toktool --verify "$tmp/s8u7-baddoc.md" test/tokens
s8u7_neg "missing port rows" 1 build/toktool --verify-ports README.md ports README.md
s8u7_neg "missing port summary" 1 "$tmp/toktool.san" --verify-ports docs/TOKENS.md ports docs/TOKENS.md
s8u7_neg "missing doc" 1 build/toktool --verify "$tmp/s8u7-nodoc.md" test/tokens
s8u7_neg "usage no args" 2 build/toktool
s8u7_neg "usage bad flag" 2 build/toktool --bogus

if rg -Fq 'pieces (pre-tokenizer estimate, not model tokens)' docs/TOKENS.md; then
  s8u7_pass
else
  s8u7_fail "label" "docs/TOKENS.md missing exact Q-S8-11 label"
fi

if rg -n '^check:' Makefile | rg -Fq 'tokens-twins'; then
  s8u7_fail "Makefile" "tokens-twins must not be a check prerequisite"
else
  s8u7_pass
fi

s8u7_want=62

# Compare AGENTS.md S8 count text against the gate want values (Q-S8-13 (a)).
s8u7_agents_count() {
  s8u7_ac_label=$1
  s8u7_ac_want=$2
  s8u7_ac_needle="${s8u7_ac_want}/${s8u7_ac_want} \`${s8u7_ac_label}\` checks"
  s8u7_ac_hits=$(rg -c -F -- "$s8u7_ac_needle" AGENTS.md || true)
  if [ "${s8u7_ac_hits:-0}" = "1" ]; then
    s8u7_pass
  else
    s8u7_fail "AGENTS.md $s8u7_ac_label count" "want 1 match for [$s8u7_ac_needle], got ${s8u7_ac_hits:-0}"
  fi
}
s8u7_agents_count fmt "$s8u4_want"
s8u7_agents_count "check --json" "$s8u5_want"
s8u7_agents_count skill "$s8u6_want"
s8u7_agents_count tokens "$s8u7_want"

# Compare README.md piece-count table rows against live toktool output (Q-S8-13 (a)).
build/toktool test/tokens >"$tmp/s8u7-readme-tok.md" 2>"$tmp/s8u7-readme-tok.err" || true
awk -F '|' '
/^\| (g[1-5]|total) \|/ {
  t = $2; gsub(/^[ \t]+|[ \t]+$/, "", t)
  l = $3; gsub(/^[ \t]+|[ \t]+$/, "", l)
  v[t, l] = $4 + 0
}
function min3(a, b, c,   m) { m = a; if (b < m) m = b; if (c < m) m = c; return m }
function max3(a, b, c,   m) { m = a; if (b > m) m = b; if (c > m) m = c; return m }
END {
  printf "g2..g4|`g2`..`g4`: %d to %d (`python` %d to %d, `rust` %d to %d)\n", \
    min3(v["g2","errand"], v["g3","errand"], v["g4","errand"]), \
    max3(v["g2","errand"], v["g3","errand"], v["g4","errand"]), \
    min3(v["g2","python"], v["g3","python"], v["g4","python"]), \
    max3(v["g2","python"], v["g3","python"], v["g4","python"]), \
    min3(v["g2","rust"], v["g3","rust"], v["g4","rust"]), \
    max3(v["g2","rust"], v["g3","rust"], v["g4","rust"])
  printf "g4/g5|`g4` %d / `g5` %d (`python` %d / %d, `rust` %d / %d)\n", \
    v["g4","errand"], v["g5","errand"], v["g4","python"], v["g5","python"], v["g4","rust"], v["g5","rust"]
  printf "total|`g1`..`g5` total: %d (`python` %d, `rust` %d)\n", \
    v["total","errand"], v["total","python"], v["total","rust"]
  printf "g1|`g1` numeric loop: `errand` %d (`python` %d, `rust` %d)\n", \
    v["g1","errand"], v["g1","python"], v["g1","rust"]
}
' "$tmp/s8u7-readme-tok.md" >"$tmp/s8u7-readme-want.txt"
while IFS='|' read -r s8u7_rk s8u7_rv; do
  s8u7_rhits=$(rg -c -F -- "$s8u7_rv" README.md || true)
  if [ -n "$s8u7_rv" ] && [ "${s8u7_rhits:-0}" = "1" ]; then
    s8u7_pass
  else
    s8u7_fail "README.md pieces $s8u7_rk" "want 1 match for [$s8u7_rv], got ${s8u7_rhits:-0}"
  fi
done <"$tmp/s8u7-readme-want.txt"

echo "tokens (S8 U7): $s8u7_ok/$s8u7_total checks passed"
[ "$s8u7_total" -eq "$s8u7_want" ] && [ "$s8u7_ok" -eq "$s8u7_want" ] || { echo "FAIL tokens: want ${s8u7_want}/${s8u7_want}, got $s8u7_ok/$s8u7_total"; fail=$((fail + 1)); }

# ---- S9 U2: corpus ports differential harness (ports/diff.lang) and u2-counts (no python3) ----
s9u2_ok=0
s9u2_total=0
s9u2_pass() { s9u2_total=$((s9u2_total + 1)); s9u2_ok=$((s9u2_ok + 1)); }
s9u2_fail() { s9u2_total=$((s9u2_total + 1)); echo "FAIL ports $1: $2"; fail=$((fail + 1)); }

# 1. Makefile check target must not depend on ports-diff (Q-S9-2 (a)).
if rg -n '^check:' Makefile | rg -Fq 'ports-diff'; then
  s9u2_fail "Makefile" "ports-diff must not be a check prerequisite"
else
  s9u2_pass
fi

# 2. SHA-256 pins for frozen old script, real fixtures, cases, and expect (Q-S9-3 (a)).
s9u2_pin() {
  s9u2_got=$(shasum -a 256 "$1" 2>/dev/null | cut -c1-64)
  if [ "$s9u2_got" = "$2" ]; then
    s9u2_pass
  else
    s9u2_fail "pin $1" "got $s9u2_got want $2"
  fi
}
s9u2_pin ports/u2-counts/old/u2-counts.py 437f5035bfff86ac5a8c36fb097b45fc0f11fa121f845286f119c54516db36fe
s9u2_pin ports/u2-counts/port.lang 9fe8fcb6a99e21a79d1732e07a7bcca435f153c58021895eed99c22226080aed
s9u2_pin ports/agent-type-guard/port.lang 766e58b612033074970aaf6a3deb92b7cfb6c9f8438d984f332a46f9668dc9d9
s9u2_pin ports/kit-gate-head/port.lang 3485985f6e0fb7f0819a8a8a9b451f88e3334ce21ef37ce66891d69a0528e055
s9u2_pin ports/prefer-rg-sd/port.lang 97fa7f3383c469a217ba11fb4d718bf737b3c3b7a24b0e9eecb9c1bc1e09eecc
s9u2_pin ports/u2-counts/fixtures/s10/base-gate-expected.txt d32f37c9a2410a0c8a174606df35f71a12355701e5f94c0d8ac2279926fae1d3
s9u2_pin ports/u2-counts/fixtures/s10b/u2-ref-counts.txt 0058cc8ec4da20097e44ed5253200afa0eac08b86fc54d42463a27a5ec7eda55
s9u2_pin ports/u2-counts/fixtures/gate-u2.log c9c88145bbb57ff8345d8c61a9b671b9bcc419a3e8db49a51f5957f527564d31
s9u2_pin ports/u2-counts/fixtures/gate-close.log a995a8b2e829e9bc682a64ceca4275604be9bf51d81899c0bc2c00ee4eb9e832
s9u2_pin ports/u2-counts/cases.jsonl 17cf2e308c12b3189a58f82f6a0486bc208267e37049b635b7cd08840c0cf8fa
s9u2_pin ports/u2-counts/expect.jsonl 641d9c9dab7170ac5a8cefe3a3fbb15acf6dd443e9600ed737b37304cb0c52b8
s9u2_pin ports/agent-type-guard/old/agent-type-guard.py aca232fbcd2ab1de0483714d8170fc4cfa0861e2662afac230d0c76c7da4acf8
s9u2_pin ports/agent-type-guard/cases.jsonl f4b71ecd9c02da4e4c0975df24edefb421ef0774476faddeceef859df22bf141
s9u2_pin ports/agent-type-guard/expect.jsonl 2b06160274bbd01cc9799b6397a44ae2c81fc5343f96b7e99216dbff4a89512d
s9u2_pin ports/agent-type-guard/fixtures/proj/.claude/agents/has-tools.md 281ebb4bf461b9280c59136d485cd948b1c15ff0d861bd6a65e4ac0ef288f3e4
s9u2_pin ports/agent-type-guard/fixtures/proj/.claude/agents/no-tools.md 7d345b7d4d04ea586c6b73e3458389200714cf807c8f07c69a768b922f84e565
s9u2_pin ports/agent-type-guard/fixtures/proj/.claude/agents/proj-wins-yes.md 8f9e9904118a4880ff6c26784ad7ebbb6577e463668bf3ab95f45b56bee3053d
s9u2_pin ports/agent-type-guard/fixtures/proj/.claude/agents/proj-wins-no.md 15be706f6f31b7f65c61916055dc3c61995ae5c40588206547690f1555208bdd
s9u2_pin ports/agent-type-guard/fixtures/proj/.claude/agents/no-fm.md 48e689ba11f721b33f17621c110b67a1eb8aaa5443995c07c7bbf05c8f1ba96c
s9u2_pin ports/agent-type-guard/fixtures/proj/.claude/agents/tools-after-fm.md aecdf172b783b73dc77fb643820a83251c620557c8c402f3dc26ce62b1b54432
s9u2_pin ports/agent-type-guard/fixtures/proj/.claude/agents/tools-yaml-list.md 0e865c69ef502a9ff1821f4ebaa9059aa6041067c471984a96cc53c1885a19f6
s9u2_pin ports/agent-type-guard/fixtures/proj/.claude/agents/tools-last.md de72f944128637b921a6dde9aebef6b7844c7632344c91b2faa300bdfaef57ab
s9u2_pin ports/agent-type-guard/fixtures/proj/.claude/agents/tools-next-key.md e2ba9ef9efc2925173729c1c32e0e188467cd5448d7efc7111117a4fcde3f824
s9u2_pin ports/agent-type-guard/fixtures/proj/.claude/agents/tools-indented.md 118bb09dd627b986624fc9e81bad560d9fa571e460e8c05cc262fb8460e2e416
s9u2_pin ports/agent-type-guard/fixtures/proj/.claude/agents/crlf-tools.md 91254d2f09255a5950229709273d260f2c6b00dfc36b77e10fdef3468ec3f3f9
s9u2_pin ports/agent-type-guard/fixtures/proj/.claude/agents/unclosed-fm.md d87affc299b2c14628f1aeb2dd2159fae253b1a0de76e634efe859d17423ca8b
s9u2_pin ports/agent-type-guard/fixtures/proj/.claude/agents/fm-past-4096.md 0405b83861fb657a67eb6c0ed882435430baad667535700d6321d846ebbe76eb
s9u2_pin ports/agent-type-guard/fixtures/proj/.claude/agents/fm-mb-under-4096.md ea483700ef2a6657500fa79e812fdd30d0067453fa88475c7ae3f6237459da00
s9u2_pin ports/agent-type-guard/fixtures/home/.claude/agents/home-no-tools.md a3aa94a14ae6a2deeabe32df82d1a9fc211c2f5b4ce6fcc5659245adb7902b0a
s9u2_pin ports/agent-type-guard/fixtures/home/.claude/agents/proj-wins-yes.md ffdb71616fc98c5024cf2b62c405c5daebf7349ed71ef9ce5b6bc486354eabe4
s9u2_pin ports/agent-type-guard/fixtures/home/.claude/agents/proj-wins-no.md 3c72ea1b90d3c834dbd166abdde715f039500b4b47c85a3ffcc7aa5ad6ab316c

s9u2_pin ports/kit-gate-head/cases.jsonl 225bef5a7aa350b52e46d6cf7dde897610609423e957706518662dbc82fba17b
s9u2_pin ports/kit-gate-head/expect.jsonl 73e559b8ca979b2028f0933c7c0cf995d30f7ec2ba95905770d9381c7402d122
s9u2_pin ports/kit-gate-head/fixtures/kit-min/.dash-note.txt cbc28d3e5b030b2cf5545a447b205ee1beb29cfcedb8ddfe0bc3a3a420547307
s9u2_pin ports/kit-gate-head/fixtures/kit-min/examples/z.lang 63ad3488d0a1329d7d0649643b40b468e3de5c933648ff096708e6437410d8fe
s9u2_pin ports/kit-gate-head/fixtures/kit-min/stub.jsonl fc4229c1163865aabffd974ec4ec39e41ff86812499fe437edf73d205dd890c9
s9u2_pin ports/kit-gate-head/fixtures/kit-min/test/check/expect.txt e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855
s9u2_pin ports/kit-gate-head/fixtures/kit-min/test/eval/expect.txt e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855
s9u2_pin ports/kit-gate-head/fixtures/kit-min/test/parse/expect.txt e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855
s9u2_pin ports/kit-gate-head/fixtures/kit/.dash-note.txt cbc28d3e5b030b2cf5545a447b205ee1beb29cfcedb8ddfe0bc3a3a420547307
s9u2_pin ports/kit-gate-head/fixtures/kit/binary.txt f71610c405025e03d292c0f088ff68c36f5292f4e7fc09e8bf76d1f59b41192b
s9u2_pin ports/kit-gate-head/fixtures/kit/examples/.skip.lang e8aa695b572475afe22e067f7ed5cf9a47e7b2eabc82101431bbabdb9ce5547c
s9u2_pin ports/kit-gate-head/fixtures/kit/examples/B.lang 246c4d0e40e48658b438109a3e9f6ac4df41e597ce078ed6544c580a52945caa
s9u2_pin ports/kit-gate-head/fixtures/kit/examples/a-b.lang 3448c2a72bc29445f32aac5c4195c7251b9ff4828ed422ea3d9d67676c298da9
s9u2_pin ports/kit-gate-head/fixtures/kit/examples/a.lang 27873ac74568bcbc46779350a92d7d76112497d4f65075ec74caa17039ae8bdb
s9u2_pin ports/kit-gate-head/fixtures/kit/examples/a_b.lang ebbc6b7fea87430fcba4decf92894caa002c5898e728e6a79f83218d2b4b9854
s9u2_pin ports/kit-gate-head/fixtures/kit/examples/entries.lang e044fb884a6b2e2261852678d5b938f49e12bd0293400d0cc756b96b482dfe89
s9u2_pin ports/kit-gate-head/fixtures/kit/examples/kit.txt f0292e264560b73b2b64a248a4bbfecad5e34d937526a32e2974183c04899494
s9u2_pin ports/kit-gate-head/fixtures/kit/stub.jsonl 734eff9b3acf622199f2a813ebd7ded5c2565391ae2c920e9b63444bcee1201b
s9u2_pin ports/kit-gate-head/fixtures/kit/test/check/bad-refl.lang 62905c755e51991236b50e2d1a2dad2abbfa6bffb3d459f31597d7c5beb0877e
s9u2_pin ports/kit-gate-head/fixtures/kit/test/check/closed.lang fb9b74821384f83ceb58909cc4296f2a5a067367e6f2e6bb97f9edf276382632
s9u2_pin ports/kit-gate-head/fixtures/kit/test/check/expect.txt fc41434b74560e441648f0a4d0785473ea7eb62fc687b34d373f9a498aca4a5c
s9u2_pin ports/kit-gate-head/fixtures/kit/test/check/kit.txt 1468b15c565df88a43c75b63d84da9316c340774806c5f353ee02519ea388faa
s9u2_pin ports/kit-gate-head/fixtures/kit/test/check/locked.lang 4b521d888e8809b2790ce79c63741a7709d115c5a624196ddafc17e102fa12f3
s9u2_pin ports/kit-gate-head/fixtures/kit/test/eval/expect.txt 0c930380e4e76856eca08376572e024186c96a338a33e1761a22bb6ea49d776c
s9u2_pin ports/kit-gate-head/fixtures/kit/test/parse/bad.lang 1ea7e8624fa75736cd2b8585b6629b772437aa7531cbebceae9e49e92654a942
s9u2_pin ports/kit-gate-head/fixtures/kit/test/parse/expect.txt 7f1f7d369150b78cf675c06ab9baa35e1e3dfe7ba261f2acd5c8bfb799361da4
s9u2_pin ports/kit-gate-head/fixtures/kit/test/parse/kit.txt 1609b1e645f852a872cc9a6cbc85d9e68012f8df3eb1a6d1cc13e89cbd92990c
s9u2_pin ports/kit-gate-head/fixtures/kit/test/parse/listed.lang 4d4698f347d1bac860661fd89a89e96fd79ebf280af25bb8e8e30fa2db8f1fde
s9u2_pin ports/kit-gate-head/old/gate.sh fd5c7ae57a1ce096c2ed7ac6c6ccf981e28e386470dbd433720bb7f1943653fb
s9u2_pin ports/prefer-rg-sd/old/prefer-rg-sd.py 3380f61fce2c3ce789b7fd81f5f1debc2562544bdd80aadae40b6c4837ba5ddc
s9u2_pin ports/prefer-rg-sd/cases-first.jsonl b887508c3ef7f12c01eee69f0b87f3618c3e6c7a3563bca640f11dca70486553
s9u2_pin ports/prefer-rg-sd/cases-later.jsonl 24f52b1252b6cf2f2d2ad078137900eab7ee02ede129a565d262a031473ae1a0
s9u2_pin ports/prefer-rg-sd/expect.jsonl 80da1f7d8e8563202983fe835a52f8ffa85d1c6b21a20af7d72403816fbc8761

# 3. Check S9 sources and their canonical format.
cat scripts/install.lang scripts/rollback-tests.lang.inc >"$tmp/s9u10-rollback.lang"
for s9u2_src in ports/diff.lang ports/runner.lang ports/u2-counts/port.lang ports/output-tests.lang ports/agent-type-guard/port.lang ports/shadow.lang ports/shadow-tests.lang \
  ports/kit-gate-head/port.lang ports/kit-gate-head/stub/langc.lang ports/kit-gate-head/kitrun.lang \
  ports/prefer-rg-sd/port.lang ports/measure.lang ports/measure-tests.lang \
  scripts/install.lang scripts/install-tests.lang "$tmp/s9u10-rollback.lang" \
  hooks/suggest.lang hooks/suggest-tests.lang; do
  s9u2_rc=0
  build/langc check "$s9u2_src" >"$tmp/s9u2.out" 2>"$tmp/s9u2.err" || s9u2_rc=$?
  if [ "$s9u2_rc" -eq 0 ] && [ ! -s "$tmp/s9u2.err" ]; then
    s9u2_pass
  else
    s9u2_fail "check $s9u2_src" "rc=$s9u2_rc $(head -n 1 "$tmp/s9u2.err")"
  fi
  s9u2_rc=0
  build/langc fmt --check "$s9u2_src" >"$tmp/s9u2.out" 2>"$tmp/s9u2.err" || s9u2_rc=$?
  if [ "$s9u2_rc" -eq 0 ] && [ ! -s "$tmp/s9u2.out" ] && [ ! -s "$tmp/s9u2.err" ]; then
    s9u2_pass
  else
    s9u2_fail "fmt $s9u2_src" "rc=$s9u2_rc $(head -n 1 "$tmp/s9u2.err")"
  fi
done

# 4. Build the harness and port executables.
mkdir -p "$tmp/s9u2-work"
s9u2_build() {
  s9u2_rc=0
  build/langc build "$1" "$2" -o "$3" >"$tmp/s9u2.out" 2>"$tmp/s9u2.err" || s9u2_rc=$?
  if [ "$s9u2_rc" -eq 0 ] && [ -x "$3" ]; then
    s9u2_pass
  else
    s9u2_fail "build $1 $2" "rc=$s9u2_rc $(head -n 1 "$tmp/s9u2.err")"
  fi
}
s9u2_build ports/diff.lang checkExpect "$tmp/s9u2-checkexpect"
s9u2_build ports/diff.lang diffLive "$tmp/s9u2-difflive"
s9u2_build ports/u2-counts/port.lang main "$tmp/s9u2-u2counts"
s9u2_build ports/agent-type-guard/port.lang main "$tmp/s9u2-atg"
s9u2_build ports/shadow.lang main "$tmp/s9u2-shadow"
s9u2_build ports/shadow.lang observe "$tmp/s9u7-observe"
s9u2_build ports/prefer-rg-sd/port.lang main "$tmp/s9u7-prefer"
s9u2_build ports/kit-gate-head/port.lang main "$tmp/s9u5-port"
s9u2_build ports/kit-gate-head/stub/langc.lang main "$tmp/s9u5-stub"
s9u2_build ports/kit-gate-head/kitrun.lang main "$tmp/s9u5-kitrun"
s9u2_build ports/prefer-rg-sd/port.lang classifyOnly "$tmp/s9u6-classifier"

# 5. Harness diffLive JSON comparison and negative refusal self-tests (zero python3).
s9u2_run_harness() {
  s9u2_label=$1
  s9u2_wrc=$2
  s9u2_wmatch=$3
  s9u2_in=$4
  shift 4
  s9u2_rc=0
  "$@" <"$s9u2_in" >"$tmp/s9u2.out" 2>"$tmp/s9u2.err" || s9u2_rc=$?
  if [ "$s9u2_rc" -eq "$s9u2_wrc" ] && rg -q -F -- "$s9u2_wmatch" "$tmp/s9u2.out"; then
    s9u2_pass
  else
    s9u2_fail "$s9u2_label" "rc=$s9u2_rc (want $s9u2_wrc) out=$(tail -n 2 "$tmp/s9u2.out" | tr '\n' ' ') err=$(head -n 1 "$tmp/s9u2.err")"
  fi
}

cat >"$tmp/s9u2-json-ok.jsonl" <<'EOF'
{"id":"json-norm","mode":"json","argv":[],"stdin":"","check_out":false}
EOF
s9u2_run_harness "diffLive json normalize" 0 "diff: 1/1 passed (0 failed)" "$tmp/s9u2-json-ok.jsonl" \
  "$tmp/s9u2-difflive" "{\"tmp\":\"$tmp/s9u2-work\",\"old\":[\"/bin/echo\",\"{\\\"a\\\": 1, \\\"b\\\": 2}\"],\"port\":[\"/bin/echo\",\"{\\\"b\\\":2,\\\"a\\\":1}\"]}"

cat >"$tmp/s9u2-json-bad.jsonl" <<'EOF'
{"id":"json-diff","mode":"json","argv":[],"stdin":"","check_out":false}
EOF
s9u2_run_harness "diffLive json mismatch" 1 "FAIL json-diff: stdout mismatch" "$tmp/s9u2-json-bad.jsonl" \
  "$tmp/s9u2-difflive" "{\"tmp\":\"$tmp/s9u2-work\",\"old\":[\"/bin/echo\",\"{\\\"a\\\": 1}\"],\"port\":[\"/bin/echo\",\"{\\\"a\\\": 2}\"]}"

cat >"$tmp/s9u2-rc-bad.jsonl" <<'EOF'
{"id":"rc-diff","mode":"raw","argv":[],"stdin":"","check_out":false}
EOF
s9u2_run_harness "diffLive exit mismatch" 1 "FAIL rc-diff: exit old=0 port=1" "$tmp/s9u2-rc-bad.jsonl" \
  "$tmp/s9u2-difflive" "{\"tmp\":\"$tmp/s9u2-work\",\"old\":[\"/usr/bin/true\"],\"port\":[\"/usr/bin/false\"]}"

# 6. u2-counts vs expect.jsonl across all 3 port forms and all 3 harness forms.
s9u2_cfg_eval="{\"tmp\":\"$tmp/s9u2-work\",\"expect\":\"ports/u2-counts/expect.jsonl\",\"port\":[\"build/langc\",\"--engine\",\"eval\",\"run\",\"ports/u2-counts/port.lang\",\"main\"]}"
s9u2_cfg_nat="{\"tmp\":\"$tmp/s9u2-work\",\"expect\":\"ports/u2-counts/expect.jsonl\",\"port\":[\"build/langc\",\"--engine\",\"native\",\"run\",\"ports/u2-counts/port.lang\",\"main\"]}"
s9u2_cfg_exe="{\"tmp\":\"$tmp/s9u2-work\",\"expect\":\"ports/u2-counts/expect.jsonl\",\"port\":[\"$tmp/s9u2-u2counts\"]}"

s9u2_run_harness "u2-counts expect (port eval)" 0 "expect: 6/6 passed (0 failed)" ports/u2-counts/cases.jsonl "$tmp/s9u2-checkexpect" "$s9u2_cfg_eval"
s9u2_run_harness "u2-counts expect (port native)" 0 "expect: 6/6 passed (0 failed)" ports/u2-counts/cases.jsonl "$tmp/s9u2-checkexpect" "$s9u2_cfg_nat"
s9u2_run_harness "u2-counts expect (port exe)" 0 "expect: 6/6 passed (0 failed)" ports/u2-counts/cases.jsonl "$tmp/s9u2-checkexpect" "$s9u2_cfg_exe"
s9u2_run_harness "u2-counts expect (harness eval)" 0 "expect: 6/6 passed (0 failed)" ports/u2-counts/cases.jsonl build/langc --engine eval run ports/diff.lang checkExpect "$s9u2_cfg_exe"
s9u2_run_harness "u2-counts expect (harness native)" 0 "expect: 6/6 passed (0 failed)" ports/u2-counts/cases.jsonl build/langc --engine native run ports/diff.lang checkExpect "$s9u2_cfg_exe"

# 7. Built-in negative checks on mutated expect.jsonl (stdout and exit code).
awk 'NR==1{sub(/same/, "DIFFERS")} {print}' ports/u2-counts/expect.jsonl >"$tmp/s9u2-bad-stdout.jsonl"
s9u2_run_harness "u2-counts neg stdout" 1 "FAIL real-u2: stdout mismatch" ports/u2-counts/cases.jsonl \
  "$tmp/s9u2-checkexpect" "{\"tmp\":\"$tmp/s9u2-work\",\"expect\":\"$tmp/s9u2-bad-stdout.jsonl\",\"port\":[\"$tmp/s9u2-u2counts\"]}"

awk 'NR==1{sub(/"exit":0/, "\"exit\":1")} {print}' ports/u2-counts/expect.jsonl >"$tmp/s9u2-bad-exit.jsonl"
s9u2_run_harness "u2-counts neg exit" 1 "FAIL real-u2: exit 0 != 1" ports/u2-counts/cases.jsonl \
  "$tmp/s9u2-checkexpect" "{\"tmp\":\"$tmp/s9u2-work\",\"expect\":\"$tmp/s9u2-bad-exit.jsonl\",\"port\":[\"$tmp/s9u2-u2counts\"]}"

# The errand regression rejects stale files and accepts fresh matching outputs.
s9u2_run_harness "output isolation" 0 "output isolation: 4/4 passed" /dev/null \
  build/langc run ports/output-tests.lang main "$tmp/s9u2-checkexpect" "$tmp/s9u2-difflive" "$tmp/s9u2-work"

# 8. agent-type-guard (S9 U4) vs expect.jsonl across all 3 forms, negative checks, and shadow tests (zero python3).
s9u4_cfg_eval="{\"tmp\":\"$tmp/s9u2-work\",\"expect\":\"ports/agent-type-guard/expect.jsonl\",\"port\":[\"build/langc\",\"--engine\",\"eval\",\"run\",\"ports/agent-type-guard/port.lang\",\"main\"]}"
s9u4_cfg_nat="{\"tmp\":\"$tmp/s9u2-work\",\"expect\":\"ports/agent-type-guard/expect.jsonl\",\"port\":[\"build/langc\",\"--engine\",\"native\",\"run\",\"ports/agent-type-guard/port.lang\",\"main\"]}"
s9u4_cfg_exe="{\"tmp\":\"$tmp/s9u2-work\",\"expect\":\"ports/agent-type-guard/expect.jsonl\",\"port\":[\"$tmp/s9u2-atg\"]}"

s9u2_run_harness "agent-type-guard expect (port eval)" 0 "expect: 111/111 passed (0 failed)" ports/agent-type-guard/cases.jsonl "$tmp/s9u2-checkexpect" "$s9u4_cfg_eval"
s9u2_run_harness "agent-type-guard expect (port native)" 0 "expect: 111/111 passed (0 failed)" ports/agent-type-guard/cases.jsonl "$tmp/s9u2-checkexpect" "$s9u4_cfg_nat"
s9u2_run_harness "agent-type-guard expect (port exe)" 0 "expect: 111/111 passed (0 failed)" ports/agent-type-guard/cases.jsonl "$tmp/s9u2-checkexpect" "$s9u4_cfg_exe"

awk 'NR==7{sub(/PreToolUse/, "PostToolUse")} {print}' ports/agent-type-guard/expect.jsonl >"$tmp/s9u4-bad-stdout.jsonl"
s9u2_run_harness "agent-type-guard neg stdout" 1 "FAIL fat-deny: stdout mismatch" ports/agent-type-guard/cases.jsonl \
  "$tmp/s9u2-checkexpect" "{\"tmp\":\"$tmp/s9u2-work\",\"expect\":\"$tmp/s9u4-bad-stdout.jsonl\",\"port\":[\"$tmp/s9u2-atg\"]}"

awk 'NR==7{sub(/"exit":0/, "\"exit\":1")} {print}' ports/agent-type-guard/expect.jsonl >"$tmp/s9u4-bad-exit.jsonl"
s9u2_run_harness "agent-type-guard neg exit" 1 "FAIL fat-deny: exit 0 != 1" ports/agent-type-guard/cases.jsonl \
  "$tmp/s9u2-checkexpect" "{\"tmp\":\"$tmp/s9u2-work\",\"expect\":\"$tmp/s9u4-bad-exit.jsonl\",\"port\":[\"$tmp/s9u2-atg\"]}"

s9u2_run_harness "shadow tests" 0 "shadow tests: 7/7 passed" /dev/null \
  build/langc run ports/shadow-tests.lang main "$tmp/s9u2-shadow" "$tmp/s9u2-atg" "$tmp/s9u2-work"

# 9. Check the three kit-gate-head forms with the saved rows (S9 U5).
s9u5_dir=ports/kit-gate-head
s9u5_wrap="\"$tmp/s9u5-kitrun\",\"$tmp/s9u5-stub\""
s9u5_eval="[$s9u5_wrap,\"@/build/langc\",\"--engine\",\"eval\",\"run\",\"@/$s9u5_dir/port.lang\",\"main\",\"--\"]"
s9u5_native="[$s9u5_wrap,\"@/build/langc\",\"--engine\",\"native\",\"run\",\"@/$s9u5_dir/port.lang\",\"main\",\"--\"]"
s9u5_exe="[$s9u5_wrap,\"$tmp/s9u5-port\",\"--\"]"
s9u2_run_harness "kit-gate-head expect (port eval)" 0 "expect: 21/21 passed (0 failed)" "$s9u5_dir/cases.jsonl" \
  "$tmp/s9u2-checkexpect" "{\"tmp\":\"$tmp/s9u2-work\",\"expect\":\"$s9u5_dir/expect.jsonl\",\"port\":$s9u5_eval}"
s9u2_run_harness "kit-gate-head expect (port native)" 0 "expect: 21/21 passed (0 failed)" "$s9u5_dir/cases.jsonl" \
  "$tmp/s9u2-checkexpect" "{\"tmp\":\"$tmp/s9u2-work\",\"expect\":\"$s9u5_dir/expect.jsonl\",\"port\":$s9u5_native}"
s9u2_run_harness "kit-gate-head expect (port exe)" 0 "expect: 21/21 passed (0 failed)" "$s9u5_dir/cases.jsonl" \
  "$tmp/s9u2-checkexpect" "{\"tmp\":\"$tmp/s9u2-work\",\"expect\":\"$s9u5_dir/expect.jsonl\",\"port\":$s9u5_exe}"

# Change one field of the first expected row for each negative check.
head -n 1 "$s9u5_dir/cases.jsonl" >"$tmp/s9u5-one.jsonl"
build/langc run "$s9u5_dir/kitrun.lang" badStdout >"$tmp/s9u5-bad-stdout.jsonl"
build/langc run "$s9u5_dir/kitrun.lang" badExit >"$tmp/s9u5-bad-exit.jsonl"
s9u2_run_harness "kit-gate-head neg stdout" 1 "FAIL pass: stdout mismatch" "$tmp/s9u5-one.jsonl" \
  "$tmp/s9u2-checkexpect" "{\"tmp\":\"$tmp/s9u2-work\",\"expect\":\"$tmp/s9u5-bad-stdout.jsonl\",\"port\":$s9u5_exe}"
s9u2_run_harness "kit-gate-head neg exit" 1 "FAIL pass: exit 0 != 1" "$tmp/s9u5-one.jsonl" \
  "$tmp/s9u2-checkexpect" "{\"tmp\":\"$tmp/s9u2-work\",\"expect\":\"$tmp/s9u5-bad-exit.jsonl\",\"port\":$s9u5_exe}"

# 10. Check both prefer-rg-sd groups with one set of saved results (S9 U6).
# Each report pin covers all 52 PASS lines in order and the summary with LF.
s9u6_dir=ports/prefer-rg-sd
# Check the full U6 prefix once and pin its executable definitions
# for the repeated runs. Build the binary from the complete port above.
s9u2_run_harness "prefer-rg-sd classifier source" 0 "def classifyOnly : Entry" /dev/null build/langc run ports/runner.lang classifierSource
cp "$tmp/s9u2.out" "$tmp/s9u6-source.lang"
s9u2_pin "$tmp/s9u6-source.lang" abdc88e6b750ab5c54549d9c5832ce61bae14a2dc40c8eadca5624ae95a95b41
s9u2_run_harness "prefer-rg-sd classifier check" 0 '"parsed":717,"typed":717' /dev/null build/langc check --json "$tmp/s9u6-source.lang"
s9u2_run_harness "prefer-rg-sd classifier definitions" 0 "def classifyOnly : Entry" /dev/null build/langc run ports/runner.lang classifierDefinitions
cp "$tmp/s9u2.out" "$tmp/s9u6-run.lang"
s9u2_pin "$tmp/s9u6-run.lang" 46b72a5e00fd1038fd664ade0f9a92444dfb6859ea944410a999f19ed0ed960e
s9u6_eval="[\"build/langc\",\"--engine\",\"eval\",\"run\",\"$tmp/s9u6-run.lang\",\"classifyOnly\"]"
s9u6_native="[\"build/langc\",\"--engine\",\"native\",\"run\",\"$tmp/s9u6-run.lang\",\"classifyOnly\"]"
s9u6_exe="[\"$tmp/s9u6-classifier\"]"
s9u6_cfg="{\"tmp\":\"$tmp/s9u2-work\",\"expect\":\"$s9u6_dir/expect.jsonl\",\"port\":"
s9u6_summary="expect: 52/52 passed (0 failed)"
s9u6_first=014c206bc0092138c5991c39bffbc3be76c0f0319fdd6e61155f65abe9e61fa4
s9u6_later=f362160e118574feb9770d78ad14a6f51dbcbd4322bba13d9a4a9a234a494c74
s9u2_run_harness "prefer-rg-sd eval first" 0 "$s9u6_summary" "$s9u6_dir/cases-first.jsonl" "$tmp/s9u2-checkexpect" "$s9u6_cfg$s9u6_eval}"
s9u2_pin "$tmp/s9u2.out" "$s9u6_first"
s9u2_run_harness "prefer-rg-sd eval later" 0 "$s9u6_summary" "$s9u6_dir/cases-later.jsonl" "$tmp/s9u2-checkexpect" "$s9u6_cfg$s9u6_eval}"
s9u2_pin "$tmp/s9u2.out" "$s9u6_later"
s9u2_run_harness "prefer-rg-sd native first" 0 "$s9u6_summary" "$s9u6_dir/cases-first.jsonl" "$tmp/s9u2-checkexpect" "$s9u6_cfg$s9u6_native}"
s9u2_pin "$tmp/s9u2.out" "$s9u6_first"
s9u2_run_harness "prefer-rg-sd native later" 0 "$s9u6_summary" "$s9u6_dir/cases-later.jsonl" "$tmp/s9u2-checkexpect" "$s9u6_cfg$s9u6_native}"
s9u2_pin "$tmp/s9u2.out" "$s9u6_later"
s9u2_run_harness "prefer-rg-sd exe first" 0 "$s9u6_summary" "$s9u6_dir/cases-first.jsonl" "$tmp/s9u2-checkexpect" "$s9u6_cfg$s9u6_exe}"
s9u2_pin "$tmp/s9u2.out" "$s9u6_first"
s9u2_run_harness "prefer-rg-sd exe later" 0 "$s9u6_summary" "$s9u6_dir/cases-later.jsonl" "$tmp/s9u2-checkexpect" "$s9u6_cfg$s9u6_exe}"
s9u2_pin "$tmp/s9u2.out" "$s9u6_later"

awk 'NR==15 {print}' "$s9u6_dir/cases-first.jsonl" >"$tmp/s9u6-one-first.jsonl"
awk 'NR==15 {sub(/PreToolUse/, "PostToolUse")} {print}' "$s9u6_dir/expect.jsonl" >"$tmp/s9u6-bad-stdout.jsonl"
s9u2_run_harness "prefer-rg-sd neg stdout" 1 "FAIL source-39: stdout mismatch" "$tmp/s9u6-one-first.jsonl" \
  "$tmp/s9u2-checkexpect" "{\"tmp\":\"$tmp/s9u2-work\",\"expect\":\"$tmp/s9u6-bad-stdout.jsonl\",\"port\":$s9u6_exe}"

awk 'NR==15 {sub(/"exit":0/, "\"exit\":1")} {print}' "$s9u6_dir/expect.jsonl" >"$tmp/s9u6-bad-exit.jsonl"
s9u2_run_harness "prefer-rg-sd neg exit" 1 "FAIL source-39: exit 0 != 1" "$tmp/s9u6-one-first.jsonl" \
  "$tmp/s9u2-checkexpect" "{\"tmp\":\"$tmp/s9u2-work\",\"expect\":\"$tmp/s9u6-bad-exit.jsonl\",\"port\":$s9u6_exe}"

awk 'NR==19 {print}' "$s9u6_dir/cases-later.jsonl" >"$tmp/s9u6-one-root.jsonl"
awk 'NR==71 {sub(/"exit":1/, "\"exit\":0")} {print}' "$s9u6_dir/expect.jsonl" >"$tmp/s9u6-bad-root-exit.jsonl"
s9u2_run_harness "prefer-rg-sd neg root exit" 1 "FAIL protocol-root-null: exit 1 != 0" "$tmp/s9u6-one-root.jsonl" \
  "$tmp/s9u2-checkexpect" "{\"tmp\":\"$tmp/s9u2-work\",\"expect\":\"$tmp/s9u6-bad-root-exit.jsonl\",\"port\":$s9u6_exe}"

# 11. Check all full hook cases with the saved results and no Python.
s9u2_run_harness "prefer-rg-sd full" 0 "prefer-rg-sd full 371/371 passed on both engines and executable" /dev/null build/langc run ports/runner.lang savedFull

s9u2_run_harness "shadow observer" 0 "observer tests 12/12 passed" /dev/null build/langc run ports/shadow-tests.lang observeTests "$tmp/s9u7-observe" "$tmp/s9u2-atg" "$tmp/s9u7-prefer"

# 12. Verify the port table and README. Run the weekly fixture in each mode.
s9u2_run_harness "port counts (tcc)" 0 "4 port pairs verified (0 drift)" /dev/null build/toktool --verify-ports docs/TOKENS.md ports README.md
s9u2_run_harness "port counts (san)" 0 "4 port pairs verified (0 drift)" /dev/null "$tmp/toktool.san" --verify-ports docs/TOKENS.md ports README.md
s9u2_build ports/measure.lang main "$tmp/s9u9-measure"
s9u2_build ports/measure-tests.lang main "$tmp/s9u9-fixtures"
s9u2_run_harness "weekly (eval)" 0 "measure tests 7/7 passed" /dev/null "$tmp/s9u9-fixtures" build/langc --engine eval run ports/measure.lang main
s9u2_run_harness "weekly (native)" 0 "measure tests 7/7 passed" /dev/null "$tmp/s9u9-fixtures" build/langc --engine native run ports/measure.lang main
s9u2_run_harness "weekly (exe)" 0 "measure tests 7/7 passed" /dev/null "$tmp/s9u9-fixtures" "$tmp/s9u9-measure"

# 13. Use temporary homes for the installers and the Write hook.
s9u2_build hooks/suggest.lang main "$tmp/s9u10-suggest"
s9u2_build hooks/suggest-tests.lang main "$tmp/s9u10-nudges"
s9u2_build scripts/install-tests.lang main "$tmp/s9u10-install"
s9u2_build "$tmp/s9u10-rollback.lang" rollbackTest "$tmp/s9u10-undo"
s9u2_run_harness "suggest (eval)" 0 "suggest tests 15/15 passed" /dev/null "$tmp/s9u10-nudges" build/langc --engine eval run hooks/suggest.lang main
s9u2_run_harness "suggest (native)" 0 "suggest tests 15/15 passed" /dev/null "$tmp/s9u10-nudges" build/langc --engine native run hooks/suggest.lang main
s9u2_run_harness "suggest (exe)" 0 "suggest tests 15/15 passed" /dev/null "$tmp/s9u10-nudges" "$tmp/s9u10-suggest"
s9u2_run_harness "rollback (eval)" 0 "installer rollback passed" /dev/null build/langc --engine eval run "$tmp/s9u10-rollback.lang" rollbackTest
s9u2_run_harness "rollback (native)" 0 "installer rollback passed" /dev/null build/langc --engine native run "$tmp/s9u10-rollback.lang" rollbackTest
s9u2_run_harness "rollback (exe)" 0 "installer rollback passed" /dev/null "$tmp/s9u10-undo"
s9u2_run_harness "install (eval)" 0 "installer tests 127/127 passed" /dev/null build/langc --engine eval run scripts/install-tests.lang main "$PWD"
s9u2_run_harness "install (native)" 0 "installer tests 127/127 passed" /dev/null build/langc --engine native run scripts/install-tests.lang main "$PWD"
s9u2_run_harness "install (exe)" 0 "installer tests 127/127 passed" /dev/null "$tmp/s9u10-install" "$PWD"

s9u2_want=176
echo "ports (S9 U2): $s9u2_ok/$s9u2_total checks passed"
[ "$s9u2_total" -eq "$s9u2_want" ] && [ "$s9u2_ok" -eq "$s9u2_want" ] || { echo "FAIL ports: want ${s9u2_want}/${s9u2_want}, got $s9u2_ok/$s9u2_total"; fail=$((fail + 1)); }

# design/DESIGN.md keeps the USER request byte-exact, so the scan skips it.
if rg -n -g '!design/DESIGN.md' '\x{2013}|\x{2014}' . >/dev/null; then
  echo "FAIL: an em-dash or en-dash is in the kit"
  fail=$((fail + 1))
fi
echo "gate: $fail failures"
[ "$fail" -eq 0 ]
