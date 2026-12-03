# 041 — Unix Shell

A small C17 foreground command interpreter for studying parsing, process creation,
pipes, file descriptors and child status. This is an educational POSIX program,
not a replacement for a general-purpose shell.

## Build and run

Requirements: Clang or GCC, Make, a POSIX host, and Python 3 for the integration
tests and coverage driver. Linux and macOS are the intended platforms. The
runtime uses the C and POSIX libraries; there are no third-party C dependencies.

```sh
make
./build/p100sh
./build/p100sh -c "printf '%s\\n' hello | wc -c"
./build/p100sh --script path/to/owned-script.txt
```

Use explicit script files containing benign commands you understand. External
commands execute with your own account's permissions and inherited environment.
The interpreter is not a sandbox. Verification uses synthetic commands and
isolated temporary directories.

```sh
make debug
make test
make asan
make ubsan
make coverage
make demo
```

`make debug` writes `build/debug/p100sh`. AddressSanitizer and
UndefinedBehaviorSanitizer have separate build directories and exercise the
actual executable as well as parser tests. `make coverage` measures instrumented
source coverage; see [verification](docs/verification.md) for exact tool versions,
scope, measured counts and platform restrictions. `make CC=gcc` selects GCC for a
normal build; coverage uses the LLVM tools documented by its driver. `make clean`
removes generated build outputs.

## Language and bounds

The syntax is deliberately small and deterministic:

- Words are separated by spaces or tabs. Single and double quotes group text;
  adjacent quoted and unquoted fragments form one word. Empty quotes form an
  empty argument.
- Single quotes preserve their contents literally. Outside single quotes, a
  backslash quotes the next character. Quotes and escapes do not perform expansion.
- `|` connects foreground commands. `< file` supplies input, and `> file` creates
  a new output file exclusively. Existing output paths are refused, including
  symbolic links. Each command accepts at most one redirection of each kind.
- `cd`, `pwd`, `exit` and `help` are built in. Other command names are passed to
  `execvp` using the inherited `PATH`.
- Limits are 4,096 input bytes per line, excluding its script newline, 128 tokens,
  eight pipeline commands and 32 arguments per command, including its executable
  name. Noninteractive input is limited to 10,000 lines.

Unterminated quotes, dangling escapes, empty pipeline stages, missing redirection
filenames and exceeded limits are errors. Unquoted `;`, `&`, `$` and backticks are
rejected. Quoted versions are literal text. There is no expansion, command
substitution, wildcard matching, background execution or append redirection.
There is no special comment syntax: `#` is ordinary text. Read the
[architecture](docs/architecture.md) for process and error semantics.

`-c` parses one command line; embedded newlines are whitespace rather than command
separators. Use `--script` for a sequence of lines. Script syntax errors report
status 2 and allow later lines to run. EOF returns the last status. A sole builtin
runs in the parent; a builtin in a pipeline runs in a child, so `cd` there cannot
change the parent directory and `exit` there cannot end the parent shell.

`cd` requires exactly one directory. `pwd` and `help` accept no arguments. `exit`
accepts zero or one decimal status in 0–255; without a status it uses the previous
command's status. An invalid `exit` leaves the shell running. Builtins support
the same input and output redirection syntax as external commands.

## Evidence and learning

- [Architecture and invariants](docs/architecture.md)
- [Measured verification](docs/verification.md)
- [Actual synthetic demonstration](docs/demo.txt)
- [Learning guide and exercises](docs/learning-guide.md)
- [Structured project report](docs/project-report.md)

Personal documentation review, a code walkthrough and an independently
implemented change remain pending. The reserved challenge is opted-in append
redirection with regular-file checks and focused tests; it is intentionally
unimplemented.
