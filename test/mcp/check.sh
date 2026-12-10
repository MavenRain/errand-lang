#!/bin/sh
# S7 U7: end-to-end stdio MCP sessions, CLI byte-parity, usage errors, and
# step isolation checks for `langc [--db PATH] mcp`.
# Usage: sh test/mcp/check.sh [LANGC_BIN] [TMP_DIR]
s7u7_bin_arg="${1:-build/langc}"
s7u7_tmp_arg="$2"

case "$s7u7_bin_arg" in
  /*) s7u7_bin="$s7u7_bin_arg" ;;
  *) s7u7_bin="$(pwd)/$s7u7_bin_arg" ;;
esac

if [ -n "$s7u7_tmp_arg" ]; then
  s7u7_dir="$s7u7_tmp_arg/s7u7"
  rm -rf "$s7u7_dir"
  mkdir -p "$s7u7_dir"
else
  s7u7_dir=$(mktemp -d "${TMPDIR:-/tmp}/errand-mcp.XXXXXXXX") || exit 1
  trap 'rm -rf "$s7u7_dir"' EXIT
fi

s7u7_ok=0
s7u7_total=0
s7u7_fail=0

s7u7_pass() {
  s7u7_total=$((s7u7_total + 1))
  s7u7_ok=$((s7u7_ok + 1))
}

s7u7_err() {
  s7u7_total=$((s7u7_total + 1))
  s7u7_fail=$((s7u7_fail + 1))
  echo "FAIL mcp $1: $2"
}

# Emit one JSON-RPC tools/call request from raw bytes in a file (or literal string).
s7u7_emit_req_str() {
  perl -MJSON::PP -e '
    my ($id, $tool, $key, $val) = @ARGV;
    my $j = JSON::PP->new->utf8(0);
    printf "{\"jsonrpc\":\"2.0\",\"id\":%d,\"method\":\"tools/call\",\"params\":{\"name\":%s,\"arguments\":{%s:%s}}}\n",
      $id, $j->encode($tool), $j->encode($key), $j->encode($val);
  ' "$1" "$2" "$3" "$4"
}

s7u7_emit_req_file() {
  perl -MJSON::PP -e '
    my ($id, $tool, $key, $path) = @ARGV;
    open my $fh, "<:raw", $path or die "open $path: $!";
    local $/;
    my $val = <$fh>;
    close $fh;
    my $j = JSON::PP->new->utf8(0);
    printf "{\"jsonrpc\":\"2.0\",\"id\":%d,\"method\":\"tools/call\",\"params\":{\"name\":%s,\"arguments\":{%s:%s}}}\n",
      $id, $j->encode($tool), $j->encode($key), $j->encode($val);
  ' "$1" "$2" "$3" "$4"
}

# Verify line N of RESP_FILE is a valid tools/call result with id=WANT_ID,
# strict isError flag (0 = absent, 1 = true), and write raw decoded text bytes
# to OUT_FILE. Returns 0 on match, non-zero with message on stderr.
s7u7_extract_text() {
  perl -MJSON::PP -e '
    my ($resp_file, $line_no, $want_id, $want_err, $out_file) = @ARGV;
    open my $fh, "<:raw", $resp_file or die "open $resp_file: $!\n";
    my $line;
    my $i = 0;
    while (<$fh>) {
      $i++;
      if ($i == $line_no) { $line = $_; last; }
    }
    close $fh;
    die "missing line $line_no\n" unless defined $line;
    my $obj = eval { JSON::PP->new->utf8(0)->decode($line) };
    die "invalid json on line $line_no: $@\n" if $@ || ref($obj) ne "HASH";
    die "bad jsonrpc\n" unless defined($obj->{jsonrpc}) && $obj->{jsonrpc} eq "2.0";
    die "bad id: got " . (defined $obj->{id} ? $obj->{id} : "undef") . " want $want_id\n"
      unless defined($obj->{id}) && "$obj->{id}" eq "$want_id";
    die "unexpected error object\n" if exists $obj->{error};
    my $res = $obj->{result};
    die "missing result object\n" unless ref($res) eq "HASH";
    if ($want_err) {
      die "missing isError:true\n"
        unless exists($res->{isError}) && JSON::PP::is_bool($res->{isError}) && $res->{isError};
    } else {
      die "unexpected isError key\n" if exists $res->{isError};
    }
    my $c = $res->{content};
    die "bad content array\n" unless ref($c) eq "ARRAY" && scalar(@$c) == 1 && ref($c->[0]) eq "HASH";
    die "bad content[0].type\n" unless defined($c->[0]{type}) && $c->[0]{type} eq "text";
    die "missing content[0].text\n" unless defined($c->[0]{text}) && !ref($c->[0]{text});
    open my $ofh, ">:raw", $out_file or die "write $out_file: $!\n";
    print $ofh $c->[0]{text};
    close $ofh or die "close $out_file: $!\n";
  ' "$1" "$2" "$3" "$4" "$5"
}

# Build deterministic fixture DB from test/mcp/fixture.lang (add + rename).
s7u7_db="$s7u7_dir/fixture.db"
if ! "$s7u7_bin" --db "$s7u7_db" add test/mcp/fixture.lang >"$s7u7_dir/add.out" 2>"$s7u7_dir/add.err" ||
   ! "$s7u7_bin" --db "$s7u7_db" rename pick choose >"$s7u7_dir/ren.out" 2>"$s7u7_dir/ren.err"; then
  echo "FAIL mcp setup: fixture db creation failed ($(head -n 1 "$s7u7_dir/add.err" "$s7u7_dir/ren.err" 2>/dev/null | tr '\n' ' '))"
  exit 1
fi
cp "$s7u7_db" "$s7u7_dir/fixture.keep"

s7u7_h_bit="15fd6b386ca39170418280f0937e2180a2549f9572a6a23ef9c77b103861e741"
s7u7_h_swap="0b6d7d73b23018e6af960c849d25346685612ecfde335d5c757a2a39d62b7bad"
s7u7_h_swap_up="0B6D7D73B23018E6AF960C849D25346685612ECFDE335D5C757A2A39D62B7BAD"
s7u7_h_flip2="18637422f2d687634466844d476ca6dc0e9717cfd192d4fc21a75628a7f1c253"
s7u7_h_zero="0000000000000000000000000000000000000000000000000000000000000000"

# Group A (checks 1-2): Full lifecycle deterministic session + DB read-only.
s7u7_rc=0
"$s7u7_bin" --db "$s7u7_db" mcp <test/mcp/session.jsonl >"$s7u7_dir/session.out" 2>"$s7u7_dir/session.err" || s7u7_rc=$?
if [ "$s7u7_rc" -eq 0 ] && [ ! -s "$s7u7_dir/session.err" ] && cmp -s "$s7u7_dir/session.out" test/mcp/session.expect.jsonl; then
  s7u7_pass
else
  s7u7_err "session-fixture" "rc=$s7u7_rc err=$(head -n 1 "$s7u7_dir/session.err") lines=$(wc -l <"$s7u7_dir/session.out" | tr -d ' ')"
fi

if cmp -s "$s7u7_db" "$s7u7_dir/fixture.keep"; then
  s7u7_pass
else
  s7u7_err "session-db-readonly" "fixture.db bytes changed during mcp session"
fi

# Group B (checks 3-27): Exact CLI byte-parity for all 8 query tools (25 cases on one server).
: >"$s7u7_dir/q_req.jsonl"
s7u7_q_idx=0
s7u7_q_add() {
  s7u7_q_lbl=$1
  s7u7_q_tool=$2
  s7u7_q_key=$3
  s7u7_q_form=$4
  s7u7_q_arg=$5
  s7u7_q_wrc=$6
  s7u7_q_idx=$((s7u7_q_idx + 1))
  s7u7_emit_req_str "$s7u7_q_idx" "$s7u7_q_tool" "$s7u7_q_key" "$s7u7_q_arg" >>"$s7u7_dir/q_req.jsonl"
  s7u7_crc=0
  "$s7u7_bin" --db "$s7u7_db" query "$s7u7_q_form" "$s7u7_q_arg" >"$s7u7_dir/q_cli_$s7u7_q_idx.out" 2>"$s7u7_dir/q_cli_$s7u7_q_idx.err" || s7u7_crc=$?
  printf '%s\t%s\t%s\t%s\n' "$s7u7_q_idx" "$s7u7_q_lbl" "$s7u7_q_wrc" "$s7u7_crc" >>"$s7u7_dir/q_meta.tsv"
}

: >"$s7u7_dir/q_meta.tsv"
s7u7_q_add "parity-name-ok"          name              name      name              "swap"            0
s7u7_q_add "parity-name-fault"       name              name      name              "nope"            1
s7u7_q_add "parity-hash-ok"          hash              hash      hash              "$s7u7_h_swap"    0
s7u7_q_add "parity-hash-upper"       hash              hash      hash              "$s7u7_h_swap_up" 0
s7u7_q_add "parity-hash-bad"         hash              hash      hash              "zz"              1
s7u7_q_add "parity-hash-nodef"       hash              hash      hash              "$s7u7_h_zero"    1
s7u7_q_add "parity-refs-ok"          refs              hash      refs              "$s7u7_h_swap"    0
s7u7_q_add "parity-refs-empty"       refs              hash      refs              "$s7u7_h_bit"     0
s7u7_q_add "parity-refs-fault"       refs              hash      refs              "$s7u7_h_zero"    1
s7u7_q_add "parity-dependents-ok"    dependents        hash      dependents        "$s7u7_h_swap"    0
s7u7_q_add "parity-dependents-empty" dependents        hash      dependents        "$s7u7_h_flip2"   0
s7u7_q_add "parity-dependents-fault" dependents        hash      dependents        "$s7u7_h_zero"    1
s7u7_q_add "parity-history-ok"       history           name      history           "pick"            0
s7u7_q_add "parity-history-empty"    history           name      history           "nope"            0
s7u7_q_add "parity-callers-name"     callers           target    callers           "swap"            0
s7u7_q_add "parity-callers-hash"     callers           target    callers           "$s7u7_h_swap"    0
s7u7_q_add "parity-callers-empty"    callers           target    callers           "flip2"           0
s7u7_q_add "parity-callers-fault"    callers           target    callers           "nope"            1
s7u7_q_add "parity-type-name"        type              target    type              "swap"            0
s7u7_q_add "parity-type-hash"        type              target    type              "$s7u7_h_swap"    0
s7u7_q_add "parity-type-fault"       type              target    type              "nope"            1
s7u7_q_add "parity-sig-ok"           find_by_signature signature find-by-signature "Bit -> Bit"      0
s7u7_q_add "parity-sig-empty"        find_by_signature signature find-by-signature "Unit"            0
s7u7_q_add "parity-sig-parse-fault"  find_by_signature signature find-by-signature "Bit ->"          1
s7u7_q_add "parity-sig-name-fault"   find_by_signature signature find-by-signature "NotAType"        1

s7u7_q_srv_rc=0
"$s7u7_bin" --db "$s7u7_db" mcp <"$s7u7_dir/q_req.jsonl" >"$s7u7_dir/q_resp.jsonl" 2>"$s7u7_dir/q_resp.err" || s7u7_q_srv_rc=$?
s7u7_q_lines=$(wc -l <"$s7u7_dir/q_resp.jsonl" | tr -d ' ')

while IFS='	' read -r s7u7_id s7u7_lbl s7u7_wrc s7u7_crc; do
  s7u7_werr=0
  [ "$s7u7_wrc" -ne 0 ] && s7u7_werr=1
  if [ "$s7u7_q_srv_rc" -ne 0 ] || [ -s "$s7u7_dir/q_resp.err" ] || [ "$s7u7_q_lines" -ne "$s7u7_q_idx" ]; then
    s7u7_err "$s7u7_lbl" "server rc=$s7u7_q_srv_rc lines=$s7u7_q_lines/$s7u7_q_idx err=$(head -n 1 "$s7u7_dir/q_resp.err")"
  elif [ "$s7u7_crc" -ne "$s7u7_wrc" ] || [ -s "$s7u7_dir/q_cli_$s7u7_id.err" ]; then
    s7u7_err "$s7u7_lbl" "cli rc=$s7u7_crc want=$s7u7_wrc cli_err=$(head -n 1 "$s7u7_dir/q_cli_$s7u7_id.err")"
  elif ! s7u7_xmsg=$(s7u7_extract_text "$s7u7_dir/q_resp.jsonl" "$s7u7_id" "$s7u7_id" "$s7u7_werr" "$s7u7_dir/q_mcp_$s7u7_id.txt" 2>&1); then
    s7u7_err "$s7u7_lbl" "envelope: $s7u7_xmsg"
  elif ! cmp -s "$s7u7_dir/q_mcp_$s7u7_id.txt" "$s7u7_dir/q_cli_$s7u7_id.out"; then
    s7u7_err "$s7u7_lbl" "byte mismatch between mcp text and cli stdout"
  else
    s7u7_pass
  fi
done <"$s7u7_dir/q_meta.tsv"

# Group C (checks 28-31): Exact CLI byte-parity for `check` tool.
mkdir -p "$s7u7_dir/src_dir"
printf 'def x : Nat := \n' >"$s7u7_dir/src_dir/source.lang"
printf 'def x : Nat := unit\n' >"$s7u7_dir/bad_type.lang"
printf 'def x : Nat := zero\n' >"$s7u7_dir/bad_name.lang"

s7u7_c1_rc=0
"$s7u7_bin" check test/check/serve-lines.lang >"$s7u7_dir/c1_cli.out" 2>"$s7u7_dir/c1_cli.err" || s7u7_c1_rc=$?
s7u7_c2_rc=0
(
  cd "$s7u7_dir/src_dir" || exit 99
  "$s7u7_bin" check source.lang
) >"$s7u7_dir/c2_cli.out" 2>"$s7u7_dir/c2_cli.err" || s7u7_c2_rc=$?
s7u7_c3_rc=0
"$s7u7_bin" check "$s7u7_dir/bad_type.lang" >"$s7u7_dir/c3_cli.out" 2>"$s7u7_dir/c3_cli.err" || s7u7_c3_rc=$?
s7u7_c4_rc=0
"$s7u7_bin" check "$s7u7_dir/bad_name.lang" >"$s7u7_dir/c4_cli.out" 2>"$s7u7_dir/c4_cli.err" || s7u7_c4_rc=$?

: >"$s7u7_dir/c_req.jsonl"
s7u7_emit_req_file 1 check source test/check/serve-lines.lang >>"$s7u7_dir/c_req.jsonl"
s7u7_emit_req_file 2 check source "$s7u7_dir/src_dir/source.lang" >>"$s7u7_dir/c_req.jsonl"
s7u7_emit_req_file 3 check source "$s7u7_dir/bad_type.lang" >>"$s7u7_dir/c_req.jsonl"
s7u7_emit_req_file 4 check source "$s7u7_dir/bad_name.lang" >>"$s7u7_dir/c_req.jsonl"

s7u7_c_srv_rc=0
"$s7u7_bin" --db "$s7u7_db" mcp <"$s7u7_dir/c_req.jsonl" >"$s7u7_dir/c_resp.jsonl" 2>"$s7u7_dir/c_resp.err" || s7u7_c_srv_rc=$?

# Check 28: serve-lines.lang (has entry + serve + ok).
if [ "$s7u7_c_srv_rc" -eq 0 ] && [ ! -s "$s7u7_dir/c_resp.err" ] &&
   [ "$s7u7_c1_rc" -eq 0 ] && [ ! -s "$s7u7_dir/c1_cli.err" ] &&
   rg -q '^entry ' "$s7u7_dir/c1_cli.out" &&
   rg -q '^serve ' "$s7u7_dir/c1_cli.out" &&
   rg -q '^ok$' "$s7u7_dir/c1_cli.out" &&
   s7u7_xmsg=$(s7u7_extract_text "$s7u7_dir/c_resp.jsonl" 1 1 0 "$s7u7_dir/c1_mcp.txt" 2>&1) &&
   cmp -s "$s7u7_dir/c1_mcp.txt" "$s7u7_dir/c1_cli.out"; then
  s7u7_pass
else
  s7u7_err "parity-check-entry-serve" "srv=$s7u7_c_srv_rc cli=$s7u7_c1_rc msg=$s7u7_xmsg"
fi

# Check 29: parse refusal (names source.lang).
if [ "$s7u7_c_srv_rc" -eq 0 ] && [ ! -s "$s7u7_dir/c_resp.err" ] &&
   [ "$s7u7_c2_rc" -eq 1 ] && [ ! -s "$s7u7_dir/c2_cli.out" ] &&
   rg -q 'source\.lang:' "$s7u7_dir/c2_cli.err" &&
   s7u7_xmsg=$(s7u7_extract_text "$s7u7_dir/c_resp.jsonl" 2 2 1 "$s7u7_dir/c2_mcp.txt" 2>&1) &&
   cmp -s "$s7u7_dir/c2_mcp.txt" "$s7u7_dir/c2_cli.err"; then
  s7u7_pass
else
  s7u7_err "parity-check-parse-refusal" "srv=$s7u7_c_srv_rc cli=$s7u7_c2_rc msg=$s7u7_xmsg"
fi

# Check 30: type refusal.
if [ "$s7u7_c_srv_rc" -eq 0 ] && [ ! -s "$s7u7_dir/c_resp.err" ] &&
   [ "$s7u7_c3_rc" -eq 1 ] && [ ! -s "$s7u7_dir/c3_cli.out" ] &&
   rg -q 'TYPE_MISMATCH' "$s7u7_dir/c3_cli.err" &&
   s7u7_xmsg=$(s7u7_extract_text "$s7u7_dir/c_resp.jsonl" 3 3 1 "$s7u7_dir/c3_mcp.txt" 2>&1) &&
   cmp -s "$s7u7_dir/c3_mcp.txt" "$s7u7_dir/c3_cli.err"; then
  s7u7_pass
else
  s7u7_err "parity-check-type-refusal" "srv=$s7u7_c_srv_rc cli=$s7u7_c3_rc msg=$s7u7_xmsg"
fi

# Check 31: unknown name refusal.
if [ "$s7u7_c_srv_rc" -eq 0 ] && [ ! -s "$s7u7_dir/c_resp.err" ] &&
   [ "$s7u7_c4_rc" -eq 1 ] && [ ! -s "$s7u7_dir/c4_cli.out" ] &&
   rg -q 'NAME_UNKNOWN' "$s7u7_dir/c4_cli.err" &&
   s7u7_xmsg=$(s7u7_extract_text "$s7u7_dir/c_resp.jsonl" 4 4 1 "$s7u7_dir/c4_mcp.txt" 2>&1) &&
   cmp -s "$s7u7_dir/c4_mcp.txt" "$s7u7_dir/c4_cli.err"; then
  s7u7_pass
else
  s7u7_err "parity-check-name-refusal" "srv=$s7u7_c_srv_rc cli=$s7u7_c4_rc msg=$s7u7_xmsg"
fi

# Group D (checks 32-35): Missing DB path (query fails with CLI stderr parity,
# while `check` on the SAME server succeeds without opening DB).
s7u7_miss="$s7u7_dir/missing/no-such.db"
s7u7_m1_rc=0
"$s7u7_bin" --db "$s7u7_miss" query name x >"$s7u7_dir/m1_cli.out" 2>"$s7u7_dir/m1_cli.err" || s7u7_m1_rc=$?
s7u7_m2_rc=0
"$s7u7_bin" --db "$s7u7_miss" query history x >"$s7u7_dir/m2_cli.out" 2>"$s7u7_dir/m2_cli.err" || s7u7_m2_rc=$?

: >"$s7u7_dir/m_req.jsonl"
s7u7_emit_req_str  1 name    name   "x" >>"$s7u7_dir/m_req.jsonl"
s7u7_emit_req_str  2 history name   "x" >>"$s7u7_dir/m_req.jsonl"
s7u7_emit_req_file 3 check   source test/check/serve-lines.lang >>"$s7u7_dir/m_req.jsonl"

s7u7_m_srv_rc=0
"$s7u7_bin" --db "$s7u7_miss" mcp <"$s7u7_dir/m_req.jsonl" >"$s7u7_dir/m_resp.jsonl" 2>"$s7u7_dir/m_resp.err" || s7u7_m_srv_rc=$?

if [ "$s7u7_m_srv_rc" -eq 0 ] && [ ! -s "$s7u7_dir/m_resp.err" ] &&
   [ "$s7u7_m1_rc" -eq 2 ] && [ ! -s "$s7u7_dir/m1_cli.out" ] &&
   s7u7_xmsg=$(s7u7_extract_text "$s7u7_dir/m_resp.jsonl" 1 1 1 "$s7u7_dir/m1_mcp.txt" 2>&1) &&
   cmp -s "$s7u7_dir/m1_mcp.txt" "$s7u7_dir/m1_cli.err"; then
  s7u7_pass
else
  s7u7_err "missing-db-name-parity" "srv=$s7u7_m_srv_rc cli=$s7u7_m1_rc msg=$s7u7_xmsg"
fi

if [ "$s7u7_m_srv_rc" -eq 0 ] && [ ! -s "$s7u7_dir/m_resp.err" ] &&
   [ "$s7u7_m2_rc" -eq 2 ] && [ ! -s "$s7u7_dir/m2_cli.out" ] &&
   s7u7_xmsg=$(s7u7_extract_text "$s7u7_dir/m_resp.jsonl" 2 2 1 "$s7u7_dir/m2_mcp.txt" 2>&1) &&
   cmp -s "$s7u7_dir/m2_mcp.txt" "$s7u7_dir/m2_cli.err"; then
  s7u7_pass
else
  s7u7_err "missing-db-history-parity" "srv=$s7u7_m_srv_rc cli=$s7u7_m2_rc msg=$s7u7_xmsg"
fi

if [ "$s7u7_m_srv_rc" -eq 0 ] && [ ! -s "$s7u7_dir/m_resp.err" ] &&
   s7u7_xmsg=$(s7u7_extract_text "$s7u7_dir/m_resp.jsonl" 3 3 0 "$s7u7_dir/m3_mcp.txt" 2>&1) &&
   cmp -s "$s7u7_dir/m3_mcp.txt" "$s7u7_dir/c1_cli.out"; then
  s7u7_pass
else
  s7u7_err "missing-db-check-succeeds" "srv=$s7u7_m_srv_rc msg=$s7u7_xmsg"
fi

if [ "$s7u7_m_srv_rc" -eq 0 ] && [ ! -s "$s7u7_dir/m_resp.err" ] && [ ! -e "$s7u7_miss" ]; then
  s7u7_pass
else
  s7u7_err "missing-db-not-created" "srv=$s7u7_m_srv_rc exists=$(test -e "$s7u7_miss" && echo yes || echo no)"
fi

# Group E (checks 36-39): CLI usage error rows (exit 2, empty stdout, USAGE on stderr).
s7u7_usage_chk() {
  s7u7_ulbl=$1
  shift
  s7u7_urc=0
  "$s7u7_bin" "$@" </dev/null >"$s7u7_dir/u_$s7u7_ulbl.out" 2>"$s7u7_dir/u_$s7u7_ulbl.err" || s7u7_urc=$?
  if [ "$s7u7_urc" -eq 2 ] && [ ! -s "$s7u7_dir/u_$s7u7_ulbl.out" ] && rg -q '^langc: USAGE:' "$s7u7_dir/u_$s7u7_ulbl.err"; then
    s7u7_pass
  else
    s7u7_err "usage-$s7u7_ulbl" "rc=$s7u7_urc out_bytes=$(wc -c <"$s7u7_dir/u_$s7u7_ulbl.out" | tr -d ' ') err=$(head -n 1 "$s7u7_dir/u_$s7u7_ulbl.err")"
  fi
}

s7u7_usage_chk "mcp-extra"  mcp extra
s7u7_usage_chk "kit-mcp"    --kit mcp
s7u7_usage_chk "engine-mcp" --engine eval mcp
s7u7_usage_chk "dup-db-mcp" --db a --db b mcp

# Group F (check 40): Default DB path (`langc mcp` without `--db` opens errand.db).
mkdir -p "$s7u7_dir/defcwd"
cp "$s7u7_db" "$s7u7_dir/defcwd/errand.db"
s7u7_emit_req_str 1 name name "swap" >"$s7u7_dir/def_req.jsonl"
s7u7_def_rc=0
(
  cd "$s7u7_dir/defcwd" || exit 99
  "$s7u7_bin" mcp
) <"$s7u7_dir/def_req.jsonl" >"$s7u7_dir/def_resp.jsonl" 2>"$s7u7_dir/def_resp.err" || s7u7_def_rc=$?
if [ "$s7u7_def_rc" -eq 0 ] && [ ! -s "$s7u7_dir/def_resp.err" ] &&
   s7u7_xmsg=$(s7u7_extract_text "$s7u7_dir/def_resp.jsonl" 1 1 0 "$s7u7_dir/def_mcp.txt" 2>&1) &&
   cmp -s "$s7u7_dir/def_mcp.txt" "$s7u7_dir/q_cli_1.out"; then
  s7u7_pass
else
  s7u7_err "default-db-errand" "rc=$s7u7_def_rc msg=$s7u7_xmsg"
fi

# Group G (checks 41-42): Step isolation across 64 calls (48 DB queries + 16 checks)
# on ONE server under `ulimit -n 32`, proving arena release and db_close per step.
: >"$s7u7_dir/iso_req.jsonl"
s7u7_iso_i=0
s7u7_iso_id=0
while [ "$s7u7_iso_i" -lt 16 ]; do
  s7u7_iso_i=$((s7u7_iso_i + 1))
  s7u7_iso_id=$((s7u7_iso_id + 1))
  s7u7_emit_req_str  "$s7u7_iso_id" name              name      "swap" >>"$s7u7_dir/iso_req.jsonl"
  s7u7_iso_id=$((s7u7_iso_id + 1))
  s7u7_emit_req_str  "$s7u7_iso_id" find_by_signature signature "Bit -> Bit" >>"$s7u7_dir/iso_req.jsonl"
  s7u7_iso_id=$((s7u7_iso_id + 1))
  s7u7_emit_req_str  "$s7u7_iso_id" hash              hash      "$s7u7_h_swap" >>"$s7u7_dir/iso_req.jsonl"
  s7u7_iso_id=$((s7u7_iso_id + 1))
  if [ $((s7u7_iso_i % 2)) -eq 1 ]; then
    s7u7_emit_req_file "$s7u7_iso_id" check source test/check/serve-lines.lang >>"$s7u7_dir/iso_req.jsonl"
  else
    s7u7_emit_req_file "$s7u7_iso_id" check source "$s7u7_dir/src_dir/source.lang" >>"$s7u7_dir/iso_req.jsonl"
  fi
done

s7u7_iso_rc=0
(
  ulimit -n 32 || exit 98
  "$s7u7_bin" --db "$s7u7_db" mcp
) <"$s7u7_dir/iso_req.jsonl" >"$s7u7_dir/iso_resp.jsonl" 2>"$s7u7_dir/iso_resp.err" || s7u7_iso_rc=$?

s7u7_iso_bad=""
if [ "$s7u7_iso_rc" -ne 0 ] || [ -s "$s7u7_dir/iso_resp.err" ]; then
  s7u7_iso_bad="rc=$s7u7_iso_rc err=$(head -n 1 "$s7u7_dir/iso_resp.err")"
else
  s7u7_iso_bad=$(perl -MJSON::PP -e '
    my ($resp, $f_name, $f_sig, $f_hash, $f_cok, $f_cbad) = @ARGV;
    sub slurp {
      open my $f, "<:raw", $_[0] or die "open $_[0]: $!";
      local $/;
      my $s = <$f>;
      close $f;
      return $s;
    }
    my $w_name = slurp($f_name);
    my $w_sig  = slurp($f_sig);
    my $w_hash = slurp($f_hash);
    my $w_cok  = slurp($f_cok);
    my $w_cbad = slurp($f_cbad);
    open my $fh, "<:raw", $resp or die "open $resp: $!";
    my @lines = <$fh>;
    close $fh;
    if (scalar(@lines) != 64) { print "want 64 lines got " . scalar(@lines); exit 0; }
    my $j = JSON::PP->new->utf8(0);
    for (my $idx = 0; $idx < 64; $idx++) {
      my $id = $idx + 1;
      my $o = eval { $j->decode($lines[$idx]) };
      if ($@ || ref($o) ne "HASH" || !defined($o->{id}) || "$o->{id}" ne "$id" || ref($o->{result}) ne "HASH") {
        print "bad envelope at step $id"; exit 0;
      }
      my $r = $o->{result};
      my $m = $idx % 4;
      my $cyc = int($idx / 4) + 1;
      my ($want_txt, $want_err);
      if ($m == 0) { $want_txt = $w_name; $want_err = 0; }
      elsif ($m == 1) { $want_txt = $w_sig; $want_err = 0; }
      elsif ($m == 2) { $want_txt = $w_hash; $want_err = 0; }
      elsif ($cyc % 2 == 1) { $want_txt = $w_cok; $want_err = 0; }
      else { $want_txt = $w_cbad; $want_err = 1; }
      if ($want_err) {
        if (!exists($r->{isError}) || !JSON::PP::is_bool($r->{isError}) || !$r->{isError}) {
          print "step $id missing isError:true"; exit 0;
        }
      } else {
        if (exists($r->{isError})) {
          print "step $id unexpected isError"; exit 0;
        }
      }
      my $c = $r->{content};
      if (ref($c) ne "ARRAY" || scalar(@$c) != 1 || ref($c->[0]) ne "HASH" || $c->[0]{text} ne $want_txt) {
        print "step $id text mismatch"; exit 0;
      }
    }
  ' "$s7u7_dir/iso_resp.jsonl" "$s7u7_dir/q_cli_1.out" "$s7u7_dir/q_cli_22.out" "$s7u7_dir/q_cli_3.out" "$s7u7_dir/c1_cli.out" "$s7u7_dir/c2_cli.err" 2>&1)
fi

if [ -z "$s7u7_iso_bad" ]; then
  s7u7_pass
else
  s7u7_err "isolation-64-steps" "$s7u7_iso_bad"
fi

if cmp -s "$s7u7_db" "$s7u7_dir/fixture.keep"; then
  s7u7_pass
else
  s7u7_err "isolation-db-readonly" "fixture.db bytes changed during isolation run"
fi

echo "mcp (S7 U7): $s7u7_ok/$s7u7_total checks passed"
[ "$s7u7_fail" -eq 0 ] && [ "$s7u7_total" -eq 42 ] && [ "$s7u7_ok" -eq 42 ]
