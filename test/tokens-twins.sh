#!/bin/sh
# On-demand parity check for test/tokens/g1..g5.{lang,py,rs} (make tokens-twins).
# Not a prerequisite of make check (Q-S8-10 (a)).
set -eu

tmp=$(mktemp -d "${TMPDIR:-/tmp}/errand-twins.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT HUP INT TERM

fail=0
total=0
ok=0

for n in 1 2 3 4 5; do
  total=$((total + 1))
  if cmp -s "examples/skill/g$n.lang" "test/tokens/g$n.lang"; then
    ok=$((ok + 1))
  else
    echo "FAIL cmp test/tokens/g$n.lang != examples/skill/g$n.lang"
    fail=$((fail + 1))
  fi
done

for n in 1 2 3 4 5; do
  total=$((total + 1))
  rc=0
  rustc -D warnings -o "$tmp/g$n" "test/tokens/g$n.rs" >"$tmp/rc.out" 2>"$tmp/rc.err" || rc=$?
  if [ "$rc" -eq 0 ] && [ ! -s "$tmp/rc.err" ]; then
    ok=$((ok + 1))
  else
    echo "FAIL rustc test/tokens/g$n.rs: rc=$rc $(head -n 1 "$tmp/rc.err")"
    fail=$((fail + 1))
  fi
done

printf '0123456789abcde\n' >"$tmp/cap.txt"
printf '0123456789abcdef\n' >"$tmp/over.txt"
printf 'alpha\n\nbeta\nthis line is longer than thirty-two bytes in all\n\ngamma' >"$tmp/lines.txt"
rm -f "$tmp/none.txt"

check_vec() {
  vname=$1
  task=$2
  wrc=$3
  want=$4
  vin=$5
  shift 5

  printf "$want" >"$tmp/want"

  total=$((total + 1))
  rc=0
  build/langc run "test/tokens/$task.lang" main "$@" <"$vin" >"$tmp/e.out" 2>"$tmp/e.err" || rc=$?
  if [ "$rc" -eq "$wrc" ] && [ ! -s "$tmp/e.err" ] && cmp -s "$tmp/e.out" "$tmp/want"; then
    ok=$((ok + 1))
  else
    echo "FAIL $vname [errand-default]: rc=$rc (want $wrc)"
    fail=$((fail + 1))
  fi

  total=$((total + 1))
  rc=0
  build/langc --engine eval run "test/tokens/$task.lang" main "$@" <"$vin" >"$tmp/ev.out" 2>"$tmp/ev.err" || rc=$?
  if [ "$rc" -eq "$wrc" ] && [ ! -s "$tmp/ev.err" ] && cmp -s "$tmp/ev.out" "$tmp/e.out"; then
    ok=$((ok + 1))
  else
    echo "FAIL $vname [errand-eval]: rc=$rc (want $wrc)"
    fail=$((fail + 1))
  fi

  total=$((total + 1))
  rc=0
  python3 "test/tokens/$task.py" "$@" <"$vin" >"$tmp/py.out" 2>"$tmp/py.err" || rc=$?
  if [ "$rc" -eq "$wrc" ] && [ ! -s "$tmp/py.err" ] && cmp -s "$tmp/py.out" "$tmp/e.out"; then
    ok=$((ok + 1))
  else
    echo "FAIL $vname [python3]: rc=$rc (want $wrc)"
    fail=$((fail + 1))
  fi

  total=$((total + 1))
  rc=0
  "$tmp/$task" "$@" <"$vin" >"$tmp/rs.out" 2>"$tmp/rs.err" || rc=$?
  if [ "$rc" -eq "$wrc" ] && [ ! -s "$tmp/rs.err" ] && cmp -s "$tmp/rs.out" "$tmp/e.out"; then
    ok=$((ok + 1))
  else
    echo "FAIL $vname [rust]: rc=$rc (want $wrc)"
    fail=$((fail + 1))
  fi
}

check_vec "g1" g1 0 '385\n' /dev/null
check_vec "g2" g2 0 'ERRAND 42\n' /dev/null
check_vec "g3 at cap" g3 0 '0123456789abcde\n' /dev/null "$tmp/cap.txt"
check_vec "g3 capOver" g3 3 'capOver: the file is larger than 16 bytes\n' /dev/null "$tmp/over.txt"
check_vec "g3 missing file" g3 1 'read failed\n' /dev/null "$tmp/none.txt"
check_vec "g3 no argument" g3 2 'usage: g3 PATH\n' /dev/null
check_vec "g4" g4 0 'exit 0: hello from a child\n' /dev/null
check_vec "g5" g5 0 '1: alpha\n2: beta\nskip: line over 32 bytes\n3: gamma\nkept 3\n' "$tmp/lines.txt"

echo "tokens-twins: $ok/$total checks passed"
[ "$fail" -eq 0 ]
