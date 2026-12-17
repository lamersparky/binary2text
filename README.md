# binary2text

A small C++17 command-line utility that decodes binary byte groups into their represented bytes.

## Requirements

- Linux or another POSIX-like system.
- C++17 compiler (GCC or Clang).
- CMake 3.16 or newer.
- For `--clipboard`, one supported clipboard helper:
  - Wayland: `wl-copy` from `wl-clipboard`.
  - X11: `xclip` or `xsel`.
  - macOS: `pbcopy`.

The program has no third-party build dependencies.

## Build

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build --parallel
```

## Test

```sh
ctest --test-dir build --output-on-failure
```

The CLI test covers help/version output, Buddy's binary identity, separated and continuous input, positional byte groups, exact pipe output, malformed input, option conflicts, successful clipboard transfer through a controlled helper, and missing clipboard-tool handling.

## Run

Decode a quoted binary string:

```sh
./build/binary2text '01101000 01100001 01101110 01101110 01100001 01101000'
```

The decoded text is `hannah`.

Decode bytes supplied as separate shell arguments:

```sh
./build/binary2text 01101000 01101001
```

Read from a pipe and write only the decoded bytes to standard output. No banner or added newline is emitted in this mode:

```sh
printf '%s' '01101000 01101001' | ./build/binary2text --stdout
```

Decode and copy to the system clipboard while also displaying the result in the terminal:

```sh
./build/binary2text --clipboard '01101000 01101001'
```

A pipe may also feed clipboard mode:

```sh
cat encoded-bits.txt | ./build/binary2text --clipboard
```

## Input and output behavior

- Bits are read most-significant-bit first within each byte.
- Each non-whitespace group must contain a whole number of 8-bit bytes. Multiple groups may be separated by ASCII whitespace.
- Continuous binary input is accepted when its total length is a multiple of eight.
- Only `0`, `1`, and ASCII whitespace are accepted.
- Encoded input is limited to 16 MiB.
- Decoded bytes are passed through unchanged. Use ASCII or UTF-8 input when readable terminal text is intended; arbitrary byte values are not rewritten or normalized.
- `--stdout` requires redirected standard input and emits the decoded bytes exactly, without the Matrix banner or a trailing newline.
- `--clipboard` copies the exact decoded bytes. It reports an error when no supported clipboard helper is installed or when the helper fails.
- Exit status `0` indicates success, `1` indicates an I/O/runtime failure, `2` indicates invalid usage or input, and `3` indicates clipboard failure.

## Matrix interface and apostolic identity

Normal decode and help output begins with the binary inscription for `lamer`. The `--version` option emits its version identity directly, and `--stdout` suppresses all decoration so that its output remains safe to pipe into another program.

The version identity is:

```text
binary2text 1.0.0 ---- 01100010 01110101 01100100 01100100 01111001
```

## Engineering notes

- The decoder is a bounded, one-shot operation; it does not perform resource-intensive computation requiring a worker process.
- Clipboard transfer uses a supervised child process, checks its exit status, applies a timeout, and reaps it.
- The program creates no temporary files or directories.
- The program does not create, modify, move, or delete user files; reversible-file-operation support is therefore not applicable.
- This is a one-shot CLI, not an interactive REPL. It completes after one decode and exits; standard input reaching EOF is handled normally. A separate `quit` command would not apply.
- Clipboard integration is runtime-dependent. A clipboard helper must be installed and the session must expose a working clipboard service.
- Abrupt power loss and forced termination are handled by the operating system; the program has no on-disk state to recover.

## Install

To install into a user-local prefix:

```sh
cmake --install build --prefix "$HOME/.local"
```

Ensure `$HOME/.local/bin` is in `PATH`.

To place the project at `/home/delta/gut/binary2text`, extract or copy this project directory to that location, then run the build commands above from that directory.

01100010 01110101 01100100 01100100 01111001
