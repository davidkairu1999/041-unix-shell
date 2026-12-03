# Verification evidence

Executed on 2026-12-02 using Apple Clang 21.0.0, Darwin arm64 and Python 3.10.11 in the confirmed local clean-archive run.
Machine-readable measurements are in [verification.json](verification.json);
the compiler's source report is in [coverage.txt](coverage.txt).

| Executed check | Observed result |
| --- | --- |
| `make all debug test` | Strict C17 normal/debug builds passed; 83 parser assertions, 51 executor assertions and 37 Python integration tests passed |
| `make asan` | Same assertions and integration tests passed with AddressSanitizer |
| `make ubsan` | Same suite passed with UndefinedBehaviorSanitizer and recovery disabled |
| `make coverage` | Same suite passed; 325/389 source lines (83.55%) and 274/369 branch outcomes (74.25%) covered |
| `make demo` | Actual pipeline and redirection demonstration passed; existing output remained unchanged |

The integration suite includes 20 repeated process-group interrupt trials,
parent-only interrupt relay, interactive idle interrupts, 100 repeated pipelines
under a 32-descriptor limit, large pipe output, missing executables, script EOF,
NUL and oversized lines, quoted arguments and output symlinks. Fault tests force
first/second fork failure, pipe failure, open failure and parent/child dup2 failure;
they assert descriptor counts and absence of unreaped children. Deliberate error
diagnostics during these tests are expected. Subprocess deadlines and a fault-test
alarm bound regressions.

Coverage aggregates the executable, parser harness and test-only instrumented
executor. Tests and helper source are excluded from the reported source totals.
Forked children that replace their image with exec or terminate through `_exit`
do not necessarily flush LLVM profiles; executable assertions independently test
those paths. Coverage is a measured observation, not a claim of full behavior
coverage. Sanitizers cover these synthetic executions only. macOS ASan is not
a separate LeakSanitizer run. ThreadSanitizer is not applicable because this
project creates processes and has no threads. There are no third-party runtime
dependencies to audit; no C dependency vulnerability audit is claimed.

The checked-in GitHub Actions workflow repeats normal/debug, tests, ASan, UBSan,
coverage and demo from clean checkouts on Ubuntu 24.04. Local macOS verification
also repeats these checks from a clean Git archive. Hosted macOS jobs were queued
without starting, so they are not claimed as passing evidence. Successful
remote results and the exact published commit are verified separately at release
and recorded in the consolidated Project 100 batch report. A workflow file alone
is not evidence of a passing remote run.

Personal documentation review, walkthrough and independent implementation remain
pending. The reserved append-redirection challenge is not implemented.
