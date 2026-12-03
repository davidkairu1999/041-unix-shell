# Architecture

## Ownership and data flow

`main.c` accepts bounded input and coordinates the read/parse/execute loop.
`parser.c` converts one line into a `ShPipeline`. `execute.c` handles builtins,
redirections, pipes, child creation and collection. `include/shell.h` defines the
shared contract and the limits.

```text
bounded line -> tokenization -> validated pipeline -> execution -> last status
                                      |
                             owned fixed-size storage
```

The parser uses fixed-size token and command arrays. Each argument and filename
points into the owning pipeline's `storage` buffer. A parsed pipeline must not be
copied by value: doing so would leave its pointers referring to the original
object. Its storage must remain alive throughout execution. `argv` arrays are
null-terminated for `execvp`.

The parser checks the original line length before tokenization, token count before
adding a token, storage capacity before adding data, argument count before adding
an argument, and command count before adding a pipeline stage. Parse failures do
not execute any prefix of the input.

## Syntax decisions

There are four token kinds: word, pipe, input redirection and output redirection.
An operator outside quotes is recognized even without surrounding spaces.
Quotes are removed from the stored argument; quote contents are not expanded.
Backslash consumes exactly one following character outside single quotes,
including inside double quotes. This intentionally differs from a complete POSIX
shell's more elaborate double-quote rules.

Single and double quote fragments can concatenate with ordinary text. For
example, `a' b'"c"` is the single argument `a bc`. Empty quoted strings remain
arguments. Redirection requires a nonempty filename, and a command cannot have
duplicate input or duplicate output redirections. Redirections can appear among
arguments. A stage must contain a command even if it has redirections.

`||`, `>>`, `<<`, unquoted control operators and expansion markers are not
implemented. The parser rejects unsupported syntax instead of partially
implementing its conventional shell meaning. Literal `*`, `?`, `~` and `#` do not
trigger globbing, home expansion or comments.

## Process and descriptor invariants

A sole builtin runs in the shell process, allowing `cd` to update its working
directory and `exit` to terminate its input loop. Its redirected streams are
saved and restored around the builtin. Pipeline builtins run in children; their
directory and exit state cannot change the parent. `cd` requires exactly one
directory, `pwd` and `help` accept no arguments, and `exit` accepts an optional
decimal 0–255 status, defaulting to the previous status.

The executor opens all redirections before creating children, then creates all
needed pipes. A pipe has a read end and a write end. Children connect the required
ends to standard input or standard output
with `dup2`. A child must close every inherited pipe descriptor after wiring its
standard streams. The parent also closes its copies before collecting children.
Otherwise a surviving write end can prevent the next command from observing EOF.

Owned descriptors are moved above 2 and marked close-on-exec so descriptor setup
does not accidentally invalidate one when standard streams were initially closed.
The explicit script file descriptor is also close-on-exec. A child launched from
`--script` inherits standard input, not the script file as standard input.

Explicit command redirections override that command's pipeline stream connection.
Output files are opened with exclusive creation and requested permissions 0600
(subject to the process umask): refusal to overwrite is enforced
by the filesystem operation, not by a separate existence check. Failed execution
can leave a newly created empty output file; no rollback of external-command
effects is promised.

Each successfully launched child belongs to one execution call. The shell records
its PID and reaps every recorded child, including partial-launch failure paths.
`waitpid` interruptions are retried. A failed launch cannot safely be handled by
waiting indefinitely for a producer whose pipeline consumer was never created;
the cleanup path must terminate and collect owned children.

Child processes run foreground commands with inherited environment and account
permissions. There is no background job table, remote execution or privilege
elevation. Programs invoked by the user may themselves spawn children or perform
arbitrary account-authorized operations; the educational shell does not isolate
those programs.

## Interrupts and errors

Signal handling uses `sig_atomic_t` state, with substantive work performed outside
the handler. The parent ignores SIGQUIT and SIGPIPE and records SIGINT; children
restore the default dispositions. SIGINT and SIGCHLD remain blocked during launch and collection. The loop checks
`waitpid(..., WNOHANG)` and then uses `sigsuspend` to atomically unblock signals
while sleeping, avoiding a check-then-sleep race. It restores the previous SIGCHLD
disposition and signal mask after collection. The collection loop relays a
pending interrupt to owned, unreaped children. The shell keeps its inherited
foreground process group; it does not create or manage terminal job-control
groups. Process and signal tests operate on groups owned by the test harness.

The final pipeline stage determines the pipeline's status: its ordinary exit
code, or 128 plus its terminating signal number. Missing executables return 127;
other exec or child descriptor-setup failures return 126. Syntax and builtin
usage errors return 2; ordinary shell operation failures return 1. Invalid `exit`
arguments report an error without requesting shell termination.

Syntax errors and launch/redirection failures are reported to standard error.
A failed external
command must not leave unreaped owned children or an open descriptor that keeps
the pipeline alive. Script input rejects NUL and unsupported control bytes,
consumes an entire oversized line before continuing, and accepts a final line
without a newline. Noninteractive input permits at most 10,000 lines. A malformed
line reports an error and later script lines can still execute. EOF returns the
last command status; blank lines preserve it. Interactive prompting is enabled
only when standard input is a terminal. `-c` handles exactly one parsed line,
with embedded newlines treated as whitespace, not separators. Exact executable
behavior is verified in the integration suite and recorded in
[verification](verification.md).

## Scope and limitations

The workload is bounded by parser limits, not by the time taken by external
programs. Production execution has no automatic command deadline; tests impose
subprocess deadlines. The shell does not implement job control, background jobs,
expansion, substitution, environment assignment syntax or the reserved append
feature. It is intended for foreground POSIX examples on Linux and macOS.

Sanitizers detect particular classes of defects on exercised paths. Passing them
does not establish that all inputs, signals or external programs are safe. C
runtime and POSIX system libraries do not have an application lockfile to audit;
this project must not claim a fabricated third-party dependency vulnerability
audit.
