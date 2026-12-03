# Learning guide

Implementation evidence is separate from your learning evidence. Documentation
review, a personal walkthrough and an independent change remain pending until you
actually perform them.

## Read in this order

1. `include/shell.h`: identify limits, the pipeline object and pointer ownership.
2. `src/parser.c`: follow a quoted word, an operator and a malformed line.
3. `src/execute.c`: trace builtin dispatch, descriptor setup, fork/exec and wait.
4. `src/main.c`: connect input boundaries, status, EOF and interrupts.
5. `tests/test_shell.c` and the integration tests: compare an invariant with its
   executable test, then inspect the recorded verification and demonstration.

## Concepts to explain in your own words

**Parsing is separate from execution.** Parsing first means malformed input cannot
silently run an accepted prefix. A token is a piece of syntax; an argument is a
string passed to a command. Redirection filenames are tokens but are not arguments
to the external executable.

**An address has an owner.** The arguments point into the pipeline's own storage.
The strings need no individual frees, but the pipeline must outlive their use.
Copying the structure does not retarget its pointers automatically.

**`fork` and `execvp` do different jobs.** Fork creates a child with inherited
descriptors. Exec replaces that child's program while preserving appropriate open
descriptors. An exec failure returns to the child; successful exec does not.

**A descriptor is a process-local handle.** Two handles can refer to the same
underlying pipe. `dup2` changes what a standard stream refers to; closing the
original handle afterwards does not undo the duplicate. EOF depends on every
writer closing its handle, not only the writer you expected to matter.

**A pipeline has several statuses.** Every child needs collection even though only
the final stage supplies the reported pipeline status. A signaled process requires
different interpretation from an ordinary exit.

**Exclusive creation prevents a race.** Checking whether a file exists and then
opening it for ordinary writing leaves a gap. Exclusive creation asks the kernel
to make the existence decision and creation one operation.

## Prediction exercises

Before running these in an owned scratch directory, write down the parsed
arguments, expected output and status:

- `printf '%s\\n' a'b c'"d"`
- `printf '%s\\n' '' '|'`
- `printf '%s\\n' hello | wc -c`
- `missing-project100-command | cat`
- `printf '%s\\n' hello > already-existing.txt`
- `printf '%s\\n' hello >> output.txt`
- An empty line, EOF after a final line without a newline, and an unterminated
  quote.

Explain why a quoted dollar sign is data and why an unquoted dollar sign is
rejected. Predict whether a quoted `*` and an unquoted `*` differ in this shell.
Compare your predictions with this implementation, not assumptions from Bash.

## Debugging exercises

- Draw the descriptor table of `printf x | cat | wc -c` immediately after fork,
  after `dup2`, and after closing unused ends. Identify one forgotten descriptor
  that would prevent EOF.
- In a temporary learner branch, remove one necessary close and run the bounded
  pipeline test. Observe the timeout, restore the close, and explain the cause.
- Set a debugger breakpoint on the parser's error path. Try a duplicate
  redirection and inspect why execution is never reached.
- Trace a missing executable: identify which process prints the diagnostic,
  which process collects it, and which status the user sees.
- Compare ASan and UBSan output formats using an isolated throwaway example,
  without adding intentional undefined behavior to this project's tests.
- Read the line/branch coverage report and choose one uncovered failure path.
  Explain whether a deterministic test requires a fixture, syscall injection or
  a platform-specific restriction.

## Interview questions

1. Why must both the parent and child close unused pipe ends?
2. Why is `waitpid` required even for a failed executable?
3. Why does `cd` need special treatment compared with an external program?
4. What does `O_EXCL` protect against, and what does it not protect against?
5. How do you avoid out-of-bounds writes while removing quotes in-place?
6. Why is a fixed parser limit useful even if system argument limits are larger?
7. What operations belong outside a signal handler?
8. Why does a clean sanitizer run not prove correctness for every possible input?
9. How should a partially created pipeline be cleaned up if another fork fails?
10. Which assumptions in this educational shell prevent calling it POSIX-complete?

## Reserved independent coding challenge — unimplemented

Add **explicitly opted-in append redirection**. Define the opt-in interface and
syntax before writing code. Require appropriate regular-file checks, preserve
ordinary no-clobber `>` behavior, and add focused tests for permitted append,
missing files, symlinks, non-regular files, failed opens and descriptor cleanup.

Explain the filesystem race model and any remaining restrictions. Keep your
change bounded and reviewable. Record the tests you actually run and personally
walk through the final source. The current implementation deliberately does not
contain this feature.
