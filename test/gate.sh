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

# The target (S3). The Wasm writer is in the build: `langc build
# examples/functions.lang` must exit 0 and write a module that wasm-validate
# accepts.
builds=0
status=0
build/langc $(kit examples/kit.txt functions.lang) build examples/functions.lang -o "$tmp/functions.wasm" 2>"$tmp/err" || status=$?
builds=$((builds + 1))
if [ "$status" -ne 0 ] || ! wasm-validate "$tmp/functions.wasm" 2>>"$tmp/err"; then
  echo "FAIL build functions: want exit 0 and a valid module, got exit $status: $(head -n 1 "$tmp/err")"
  fail=$((fail + 1))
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
ir_refused kmap.lang "REFUSE_LOWER: got: the Wasm host does not lower an elim, KMap"
ir_refused tree.lang "REFUSE_RUNTIME_TREE: tips: "
ir_refused spine.lang "REFUSE_LOWER: trapHead: heap use has no static bound"
ir_refused lazy.lang "REFUSE_LOWER: lazy: heap use has no static bound"
ir_refused hop.lang "REFUSE_LOWER: hopDepth: a recursive fold over a block of families"
ir_refused wtype-closure.lang "REFUSE_RUNTIME_CLOSURE: bad: a fold over the function-field family WTree"
ir_refused wtype-fold.lang "REFUSE_RUNTIME_CLOSURE: bad: a fold over the function-field family WTree"
ir_refused wtype-ctor.lang "REFUSE_RUNTIME_CLOSURE: bad: a function value must exist at run time"
ir_refused wtype-proj.lang "REFUSE_RUNTIME_CLOSURE: bad: a function value must exist at run time"
ir_refused b1-int.lang "REFUSE_LOWER: bad: the Wasm host does not lower an S4 base operation"
ir_refused b1-entry.lang "REFUSE_LOWER: bad: the Wasm host does not lower an Int, Bool or Text entry"
ir_refused b2-map.lang "REFUSE_LOWER: bad: the Wasm host does not lower an S4 base operation"
ir_refused b3-text.lang "REFUSE_LOWER: bad: the Wasm host does not lower an S4 base operation"
ir_refused b4-pattern.lang "REFUSE_LOWER: bad: the Wasm host does not lower an S4 base operation"
ir_refused b5-json.lang "REFUSE_LOWER: bad: the Wasm host does not lower an S4 base operation"
ir_refused b10-crypto.lang "REFUSE_LOWER: bad: the Wasm host does not lower an S4 base operation"
ir_refused b10-base64.lang "REFUSE_LOWER: bad: the Wasm host does not lower an S4 base operation"
ir_refused s5-u4-ops.lang "REFUSE_LOWER: bad: the Wasm host does not lower an S5 base operation"
ir_refused s5-u4-script.lang "REFUSE_RUNTIME_CLOSURE: bad: a fold over the function-field family Script"
ir_refused test/run/env.lang "REFUSE_RUNTIME_CLOSURE: hello: a function value must exist at run time"
ir_refused test/run/time.lang "REFUSE_LOWER: isoIsOkMicros: the Wasm host does not lower an Int, Bool or Text entry"
ir_refused test/run/law.lang "REFUSE_RUNTIME_CLOSURE: lawLeftA: a function value must exist at run time"
ir_refused test/run/limits.lang "REFUSE_LOWER: burnOn: the Wasm host does not lower an Int, Bool or Text entry"
ir_refused test/db/s5-u4.lang "REFUSE_RUNTIME_CLOSURE: dbScriptEntry: a function value must exist at run time"
ir_refused s5-u5-ops.lang "REFUSE_LOWER: bad: the Wasm host does not lower an S5 base operation"
ir_refused test/db/s5-u5.lang "REFUSE_RUNTIME_CLOSURE: dbFsEntry: a function value must exist at run time"
ir_refused test/eval/b6-path.lang "REFUSE_LOWER: t_fspath_bounds: the Wasm host does not lower an Int, Bool or Text entry"
ir_refused test/run/fs.lang "REFUSE_LOWER: natSame: the Wasm host does not lower an Int, Bool or Text entry"
ir_refused test/eval/b7-cmdspec.lang "REFUSE_LOWER: t_cmdspec_valid: the Wasm host does not lower an Int, Bool or Text entry"
ir_refused test/run/proc.lang "REFUSE_RUNTIME_CLOSURE: procExit3: a function value must exist at run time"
ir_refused s5-u6-ops.lang "REFUSE_LOWER: bad: the Wasm host does not lower an S5 base operation"
ir_refused test/db/s5-u6.lang "REFUSE_RUNTIME_CLOSURE: dbProcEntry: a function value must exist at run time"
ir_refused test/db/s5-u7.lang "REFUSE_RUNTIME_CLOSURE: dbStdinEntry: a function value must exist at run time"
ir_refused test/run/stdin.lang "REFUSE_RUNTIME_CLOSURE: stdinOver: a function value must exist at run time"
ir_refused test/run/signal.lang "REFUSE_RUNTIME_CLOSURE: sigIntHandler: a function value must exist at run time"
ir_refused test/run/peak/empty.lang "REFUSE_RUNTIME_CLOSURE: peakEmpty: a function value must exist at run time"
ir_refused test/run/peak/reserve.lang "REFUSE_RUNTIME_CLOSURE: peakReserve: a function value must exist at run time"
ir_refused test/run/peak/over.lang "REFUSE_RUNTIME_CLOSURE: peakOver: a function value must exist at run time"
ir_refused test/run/peak/full.lang "REFUSE_RUNTIME_CLOSURE: peakFull: a function value must exist at run time"
ir_refused test/run/peak/arena.lang "REFUSE_LOWER: burnOn: the Wasm host does not lower an Int, Bool or Text entry"
ir_refused test/eval/b11-http.lang "REFUSE_LOWER: t_httpreq_valid: the Wasm host does not lower an Int, Bool or Text entry"
ir_refused test/eval/b11-trust.lang "REFUSE_LOWER: natEqB: the Wasm host does not lower an Int, Bool or Text entry"
ir_refused test/eval/b11-trust-pem.lang "REFUSE_LOWER: natEqB: the Wasm host does not lower an Int, Bool or Text entry"
ir_refused s5-u8-ops.lang "REFUSE_LOWER: bad: the Wasm host does not lower an S5 base operation"
ir_refused test/db/s5-u8.lang "REFUSE_RUNTIME_CLOSURE: dbHttpEntry: a function value must exist at run time"
ir_refused test/run/http.lang "REFUSE_RUNTIME_CLOSURE: httpDnsFail: a function value must exist at run time"
ir_refused test/run/trust.lang "REFUSE_RUNTIME_CLOSURE: trustFileMissing: a function value must exist at run time"
status=0
first=$(build/langc --kit build test/ir/wtype-closure.lang -o "$tmp/wtype-closure.wasm" 2>&1) || status=$?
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

# The writer (S3): `langc --kit build
# test/ir/natops.lang` must exit 0 and write a module that wasm-validate
# accepts. In `wasm-objdump -x`, memory 0 must have 1 page (minimum =
# maximum = the pages of the largest heap bound, at least 1). The module of
# examples/functions.lang (the builds rows) has 0 heap words: its memory 0
# must also have 1 page. The Wasm runs and the differential lines run node:
# they are in the Wasm block below.

status=0
build/langc --kit build test/ir/natops.lang -o "$tmp/natops.wasm" 2>"$tmp/err" || status=$?
if [ "$status" -ne 0 ] || ! wasm-validate "$tmp/natops.wasm" 2>>"$tmp/err"; then
  echo "FAIL build natops: want exit 0 and a valid module, got exit $status: $(head -n 1 "$tmp/err")"
  fail=$((fail + 1))
fi
# The module of test/ir/block.lang (S3): the same build
# check. The notrap row below uses it.
status=0
build/langc --kit build test/ir/block.lang -o "$tmp/block.wasm" 2>"$tmp/err" || status=$?
if [ "$status" -ne 0 ] || ! wasm-validate "$tmp/block.wasm" 2>>"$tmp/err"; then
  echo "FAIL build block: want exit 0 and a valid module, got exit $status: $(head -n 1 "$tmp/err")"
  fail=$((fail + 1))
fi
# The module of examples/state-no-history.lang: build lowers a
# state family as a plain family. The same build check; the notrap row
# below uses it. Its differential row is in the Wasm block below.
status=0
build/langc $(kit examples/kit.txt state-no-history.lang) build examples/state-no-history.lang -o "$tmp/state-no-history.wasm" 2>"$tmp/err" || status=$?
if [ "$status" -ne 0 ] || ! wasm-validate "$tmp/state-no-history.wasm" 2>>"$tmp/err"; then
  echo "FAIL build state-no-history: want exit 0 and a valid module, got exit $status: $(head -n 1 "$tmp/err")"
  fail=$((fail + 1))
fi
for mod in natops functions; do
  wasm-objdump -x "$tmp/$mod.wasm" 2>/dev/null | rg -q -x -F ' - memory[0] pages: initial=1 max=1' ||
    { echo "FAIL $mod.wasm: memory 0 is not initial=1 max=1"; fail=$((fail + 1)); }
done
# build/notraptool (test/notraptool.c, S3) must accept the
# modules of natops.lang, block.lang, functions.lang and
# state-no-history.lang: exit 0 and no output. It fails a module with unreachable, memory.grow, an opcode that
# is not in src/wasmop.h, an i64.div_u or i64.rem_u with no divisor guard,
# or a memory with no maximum or a maximum that is not the minimum.
notrapmods=0
for mod in natops block functions state-no-history; do
  notrapmods=$((notrapmods + 1))
  status=0
  got=$(build/notraptool "$tmp/$mod.wasm" 2>&1) || status=$?
  [ "$status" -eq 0 ] && [ -z "$got" ] ||
    { echo "FAIL notrap $mod.wasm: want exit 0 and no output, got exit $status: $got"; fail=$((fail + 1)); }
done
echo "notrap modules: $notrapmods checked"
# The bad rows (S3): each line of test/notrap/bad/expect.txt is
# `NAME MESSAGE`. wat2wasm makes $tmp/NAME.wasm from test/notrap/bad/NAME.wat.
# build/notraptool must exit 1 and print the one line
# `notraptool: $tmp/NAME.wasm: MESSAGE`.
notrapbad=0
while read -r name msg; do
  notrapbad=$((notrapbad + 1))
  status=0
  got=$(wat2wasm "test/notrap/bad/$name.wat" -o "$tmp/$name.wasm" 2>&1 && build/notraptool "$tmp/$name.wasm" 2>&1) || status=$?
  [ "$status" -eq 1 ] && [ "$got" = "notraptool: $tmp/$name.wasm: $msg" ] ||
    { echo "FAIL notrap bad $name: want exit 1 and $msg, got exit $status: $got"; fail=$((fail + 1)); }
done <test/notrap/bad/expect.txt
echo "notrap bad rows: $notrapbad checked"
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

# The Wasm target: each module builds and is valid. Then the differential:
# on the grid of test/grid.awk, node and `langc eval` give the same result
# for each entry. A trap on either side fails (Q-S2-5 (a)). The stderr of
# eval stays separate from stdout. A file in test/ir/ takes --kit.
wasms=0
cases=0
mismatches=0
difkit() {
  case "$1" in
    test/ir/*) echo --kit ;;
    *) kit examples/kit.txt "$(basename "$1")" ;;
  esac
}
for f in examples/*.lang test/ir/natops.lang test/ir/block.lang test/ir/proof-trap.lang; do
  w="$tmp/$(basename "$f" .lang).wasm"
  wasms=$((wasms + 1))
  if ! build/langc $(difkit "$f") build "$f" -o "$w" 2>"$tmp/w.err" || ! wasm-validate "$w" 2>>"$tmp/w.err" ||
    ! build/notraptool "$w" 2>>"$tmp/w.err" ||
    ! wasm-objdump -x "$w" >/dev/null 2>>"$tmp/w.err"; then
    echo "FAIL wasm $f: $(head -n 1 "$tmp/w.err")"
    fail=$((fail + 1))
    continue
  fi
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
  if ! node test/run-wasm.mjs "$w" - <"$tmp/cases.txt" >"$tmp/got.txt" 2>"$tmp/w.err"; then
    echo "FAIL node $f: $(head -n 1 "$tmp/w.err")"
    fail=$((fail + 1))
    continue
  fi
  cases=$((cases + $(rg -c '.' "$tmp/cases.txt" || echo 0)))
  paste -d '|' "$tmp/cases.txt" "$tmp/want.txt" "$tmp/got.txt" |
    awk -F '|' '$2 == "trap" || $3 == "trap" || $2 != $3' >"$tmp/bad.txt"
  bad=$(rg -c '.' "$tmp/bad.txt" || echo 0)
  mismatches=$((mismatches + bad))
  [ "$bad" -eq 0 ] || { echo "FAIL differential $f: $bad mismatches, first $(head -n 1 "$tmp/bad.txt")"; fail=$((fail + 1)); }
done
echo "wasm: $wasms modules valid"
echo "differential: $cases cases, $mismatches mismatches"
# T-5 (Q-S2-9 (b), Q-S2-11): a Flag argument of 2 or more is a typed Refused
# result. The entry returns the status 1 and the value 0, and node prints
# Refused, as `langc eval` does. Kill row of M7 (the status is always 0).
got=$(node test/run-wasm.mjs "$tmp/entries.wasm" pick 2 4 9 2>&1) || true
[ "$got" = "Refused" ] || { echo "FAIL wasm pick 2 4 9: want Refused, got $got"; fail=$((fail + 1)); }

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
# (a), kill row for m11). foldN and foldL share the same bare body and must
# yield distinct canonical tree bytes; export refuses foldNat and foldList.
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
  [ "$f19exrc" = 1 ]; } ||
  { echo "FAIL fold distinct kit: rc $f19exrc $(head -4 "$tmp/f19.out" 2>&1 | tr '\n' ' ')"; fail=$((fail + 1)); }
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
# injection refusal (S3 U3, Q-S3-5 (a)). foldN renames to foldNatRenamed even
# though foldL cannot be exported; injection text is refused with bad name and
# DB bytes stay unchanged. A name of 255 bytes is accepted and a name of 256
# bytes is refused with bad name (S3 U5, RENAME_NAME_MAX = 255; also kills m16).
# The fault line keeps at most 199 bytes of the long name (STORE_TEXT_BYTES = 200).
dbrows=$((dbrows + 1))
r24f='{"fault":"rename","hash":"%s","name":"%s","kind":"definition","constraint":"bad name","hint":"use a valid non-reserved identifier"}'
if command -v sqlite3 > /dev/null 2>&1 &&
  build/langc --kit --db "$tmp/r24.db" add test/db/fold-distinct-kit.lang > "$tmp/r24.out" 2>&1; then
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
  { [ -n "$r24fn" ] && [ -n "$r24fl" ] &&
    [ "$r24okrc" = 0 ] && [ "$r24ok" = '{"defs":0,"types":0,"refs":0,"names":1,"repointed":0}' ] &&
    [ "$r24maxrc" = 0 ] && [ "$r24maxout" = '{"defs":0,"types":0,"refs":0,"names":1,"repointed":0}' ] &&
    [ "$(sqlite3 "$tmp/r24.db" "SELECT count(*) FROM names WHERE name = 'foldN'")" = 0 ] &&
    [ "$(sqlite3 "$tmp/r24.db" "SELECT count(*) FROM names WHERE name = 'foldNatRenamed'")" = 0 ] &&
    [ "$(sqlite3 "$tmp/r24.db" "SELECT lower(hex(hash)) FROM names WHERE name = '$r24max'")" = "$r24fn" ] &&
    [ "$(sqlite3 "$tmp/r24.db" "SELECT lower(hex(hash)) FROM names WHERE name = 'foldL'")" = "$r24fl" ] &&
    [ "$r24badrc" = 1 ] && [ "$r24bad" = "$r24want_bad" ] &&
    [ "$r24lngrc" = 1 ] && [ "$r24lng" = "$r24want_lng" ] &&
    cmp -s "$tmp/r24.db" "$tmp/r24.keep"; } ||
    { echo "FAIL o1 rename: ok=$r24okrc/$r24ok max=$r24maxrc bad=$r24badrc/$r24bad long=$r24lngrc"; fail=$((fail + 1)); }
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
# Check entry lines printed by `langc check` (final peak constants verified in U7).
run_check_files=0
for rfile in test/run/*.lang test/run/peak/*.lang; do
  status=0
  build/langc check "$rfile" >"$tmp/rcheck.out" 2>"$tmp/rcheck.err" || status=$?
  run_check_files=$((run_check_files + 1))
  if [ "$status" -ne 0 ] || [ "$(tail -n 1 "$tmp/rcheck.out")" != "ok" ]; then
    echo "FAIL run check $rfile: exit $status $(head -n 1 "$tmp/rcheck.err")"
    fail=$((fail + 1))
  else
    r_bad=$(awk '$0 != "ok" && $0 !~ /^entry [A-Za-z0-9_]+ budget=[0-9]+ cleanup=[0-9]+ peak=[0-9]+$/ { print; exit 1 }' "$tmp/rcheck.out" || true)
    if [ -n "$r_bad" ]; then
      echo "FAIL run check $rfile: bad entry line: $r_bad"
      fail=$((fail + 1))
    fi
  fi
done
# Verify cleanup cap (500 -> 256) and entry line format on test/run/env.lang.
build/langc check test/run/env.lang >"$tmp/envcheck.out" 2>/dev/null || true
if ! rg -q '^entry hello budget=0 cleanup=0 peak=572208258$' "$tmp/envcheck.out" ||
   ! rg -q '^entry stderrClosed budget=0 cleanup=256 peak=572208258$' "$tmp/envcheck.out"; then
  echo "FAIL run check entry lines on test/run/env.lang"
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
      -) exec $r_time "build/$r_bin" run "$r_file" "$r_vec" "$@" >"$tmp/run.out" 2>"$tmp/run.err" ;;
      err=closed) : >"$tmp/run.err"; exec $r_time "build/$r_bin" run "$r_file" "$r_vec" "$@" >"$tmp/run.out" 2>&- ;;
      out=closed) : >"$tmp/run.out"; exec $r_time "build/$r_bin" run "$r_file" "$r_vec" "$@" 1>&- 2>"$tmp/run.err" ;;
      in=closed) exec $r_time "build/$r_bin" run "$r_file" "$r_vec" "$@" <&- >"$tmp/run.out" 2>"$tmp/run.err" ;;
      in=*) exec $r_time "build/$r_bin" run "$r_file" "$r_vec" "$@" <"${r_stdio#in=}" >"$tmp/run.out" 2>"$tmp/run.err" ;;
      *) echo "FAIL run $r_vec: bad stdio spec $r_stdio" >&2; exit 99 ;;
    esac
  ) || r_status=$?
  if [ "$r_status" -ne "$r_exit" ]; then
    echo "FAIL run $r_vec: want exit $r_exit, got $r_status ($(head -n 1 "$tmp/run.err"))"
    fail=$((fail + 1))
  elif ! cmp -s "$tmp/run.out" "$r_want"; then
    echo "FAIL run $r_vec: stdout mismatch against $r_want"
    fail=$((fail + 1))
  elif [ "$r_err" != "-" ] && ! rg -q "^langc: $r_err:" "$tmp/run.err"; then
    echo "FAIL run $r_vec: want stderr langc: $r_err:, got $(head -n 1 "$tmp/run.err")"
    fail=$((fail + 1))
  fi
  if [ "$r_is_peak" -eq 1 ]; then
    run_peaks=$((run_peaks + 1))
    r_rss=$(awk '/maximum resident set size/ && $1 ~ /^[0-9]+$/ { print $1; exit }' "$tmp/run.err")
    r_peak=$(build/langc check "$r_file" 2>/dev/null | awk -v v="$r_vec" '$1 == "entry" && $2 == v { for (i = 3; i <= NF; i++) if ($i ~ /^peak=[0-9]+$/) { sub(/^peak=/, "", $i); print $i; exit } }')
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

# design/DESIGN.md keeps the USER request byte-exact, so the scan skips it.
if rg -n -g '!design/DESIGN.md' '\x{2013}|\x{2014}' . >/dev/null; then
  echo "FAIL: an em-dash or en-dash is in the kit"
  fail=$((fail + 1))
fi
echo "gate: $fail failures"
[ "$fail" -eq 0 ]
