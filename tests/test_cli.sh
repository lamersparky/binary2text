#!/bin/sh
set -eu

program=${1:?usage: test_cli.sh /path/to/binary2text}
work=$(mktemp -d "${TMPDIR:-/tmp}/binary2text-tests.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

fail() {
    printf 'FAIL: %s\n' "$1" >&2
    exit 1
}

# Help and version must exit without running a decode operation.
"$program" --help >"$work/help.txt"
grep -q -- '--stdout' "$work/help.txt" || fail 'help does not document --stdout'
grep -q -- '--clipboard' "$work/help.txt" || fail 'help does not document --clipboard'

"$program" --version >"$work/version.txt"
grep -q '^binary2text 1.0.0 ---- 01100010 01110101 01100100 01100100 01111001$' \
    "$work/version.txt" || fail 'version does not contain Buddy binary mark after version'

# Whitespace-separated, continuous, and separately supplied byte groups.
"$program" '01101000 01100001 01101110 01101110 01100001 01101000' \
    >"$work/normal.txt"
grep -q '^hannah$' "$work/normal.txt" || fail 'separated binary did not decode to hannah'

"$program" 01101000 01100001 01101110 01101110 01100001 01101000 \
    >"$work/separate-args.txt"
grep -q '^hannah$' "$work/separate-args.txt" || fail 'separate byte arguments did not decode'

"$program" 011010000110000101101110011011100110000101101000 \
    >"$work/continuous.txt"
grep -q '^hannah$' "$work/continuous.txt" || fail 'continuous binary did not decode'

# --stdout must consume stdin and emit only decoded bytes, without the banner.
printf '%s' '01101000 01101001' | "$program" --stdout >"$work/stdout.txt"
printf 'hi' >"$work/expected.txt"
cmp "$work/expected.txt" "$work/stdout.txt" || fail '--stdout output is not pipe-clean'

# Validate malformed input, incomplete bytes, empty input, and option conflicts.
if "$program" '0110100x' >"$work/invalid.out" 2>"$work/invalid.err"; then
    fail 'invalid character was accepted'
fi
grep -q 'invalid character' "$work/invalid.err" || fail 'invalid input error was not actionable'

if "$program" '000000000' >"$work/long.out" 2>"$work/long.err"; then
    fail 'nine-bit group was accepted'
fi
grep -q 'contains 9 bit(s)' "$work/long.err" || fail 'overlong byte group error was not reported'

if "$program" '0110100' >"$work/short.out" 2>"$work/short.err"; then
    fail 'seven-bit byte was accepted'
fi
grep -q 'contains 7 bit(s)' "$work/short.err" || fail 'short byte error was not reported'

if "$program" '' >"$work/empty.out" 2>"$work/empty.err"; then
    fail 'empty input was accepted'
fi

if "$program" --stdout '01101000' >"$work/conflict.out" 2>"$work/conflict.err"; then
    fail '--stdout plus positional input was accepted'
fi

# Exercise clipboard success using a controlled fake wl-copy executable.
mkdir "$work/fakebin"
cat >"$work/fakebin/wl-copy" <<'FAKE'
#!/bin/sh
cat > "$CLIPBOARD_CAPTURE"
FAKE
chmod +x "$work/fakebin/wl-copy"
CLIPBOARD_CAPTURE="$work/clipboard.txt" WAYLAND_DISPLAY=test \
    PATH="$work/fakebin:/usr/bin:/bin" \
    "$program" --clipboard '01101000 01101001' >"$work/clipboard-display.txt"
printf 'hi' >"$work/clipboard-expected.txt"
cmp "$work/clipboard-expected.txt" "$work/clipboard.txt" || fail 'clipboard payload differs'
grep -q '^hi$' "$work/clipboard-display.txt" || fail '--clipboard did not also display decoded text'

# Clipboard mode can also read a pipe while retaining its terminal interface.
CLIPBOARD_CAPTURE="$work/clipboard-pipe.txt" WAYLAND_DISPLAY=test \
    PATH="$work/fakebin:/usr/bin:/bin" \
    sh -c "printf '%s' '01101000 01101001' | '$program' --clipboard" \
    >"$work/clipboard-pipe-display.txt"
cmp "$work/clipboard-expected.txt" "$work/clipboard-pipe.txt" || fail 'piped clipboard payload differs'
grep -q '^hi$' "$work/clipboard-pipe-display.txt" || fail 'piped clipboard mode did not display text'

# --stdout and --clipboard may be combined without contaminating pipe output.
CLIPBOARD_CAPTURE="$work/clipboard-stdout.txt" WAYLAND_DISPLAY=test \
    PATH="$work/fakebin:/usr/bin:/bin" \
    sh -c "printf '%s' '01101000 01101001' | '$program' --stdout --clipboard" \
    >"$work/combined-stdout.txt"
cmp "$work/expected.txt" "$work/combined-stdout.txt" || fail 'combined --stdout output was decorated'
cmp "$work/clipboard-expected.txt" "$work/clipboard-stdout.txt" || fail 'combined clipboard payload differs'

# Missing clipboard helpers must fail cleanly, not pretend to have copied.
mkdir "$work/emptybin"
if PATH="$work/emptybin" "$program" --clipboard '01101000' \
    >"$work/no-clipboard.out" 2>"$work/no-clipboard.err"; then
    fail 'missing clipboard helper was treated as success'
fi
grep -q 'no supported clipboard utility' "$work/no-clipboard.err" || \
    fail 'missing clipboard helper error was not actionable'

# A helper that exits unsuccessfully must not be reported as a successful copy.
cat >"$work/fakebin/wl-copy" <<'FAKE_FAIL'
#!/bin/sh
cat >/dev/null
exit 9
FAKE_FAIL
chmod +x "$work/fakebin/wl-copy"
if WAYLAND_DISPLAY=test PATH="$work/fakebin:/usr/bin:/bin" \
    "$program" --clipboard '01101000' >"$work/clipboard-fail.out" 2>"$work/clipboard-fail.err"; then
    fail 'clipboard helper failure was treated as success'
fi
grep -q 'clipboard utility reported failure' "$work/clipboard-fail.err" || \
    fail 'clipboard helper failure was not reported'

printf 'All binary2text CLI tests passed.\n'
