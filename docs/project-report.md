# Project 041 — Unix Shell: implementation report

## Scope

The application is a bounded foreground POSIX command interpreter written in C17.
It demonstrates command tokenization, quote and escape handling, builtins,
external execution, pipelines, explicit redirection and child collection. It
uses `fork`, `execvp`, `pipe`, `dup2` and `waitpid`; the implementation does not wrap
another complete shell to provide these features.

## Architecture and engineering decisions

The input loop, parser and executor are separate modules. A pipeline owns a
fixed-size string buffer; argument and redirection pointers borrow from it.
Limits bound lines, tokens, arguments and pipeline stages. The parser validates
the whole line before execution.

Every successfully created child is tracked for collection. Unused descriptors
must be closed in parent and child processes so downstream commands can observe
EOF. Output redirection exclusively creates new files and refuses existing paths.
The final stage's exit status represents a pipeline, while collection still
covers every child.

This limited grammar deliberately avoids expansion, substitution, background
jobs and job-control complexity. The tradeoff is a smaller, readable mechanism
whose unsupported syntax can be described and tested precisely.

## Verification and release evidence

The authoritative measured results, compiler versions, sanitizer scope and
coverage are in [verification](verification.md). The actual synthetic terminal
demonstration is [demo.txt](demo.txt). Test counts, coverage percentages and
publication success must be taken from those executed checks, not inferred from
the presence of test files or workflow configuration.

The public source destination is
[davidkairu1999/041-unix-shell](https://github.com/davidkairu1999/041-unix-shell).
The exact published SHA and matching successful GitHub Actions run are recorded
in the consolidated batch release report after remote verification. Local
verification passed 83 parser assertions, 51 executor fault assertions and 37
integration tests in normal, ASan and UBSan configurations. LLVM measured 83.55%
line coverage and 74.25% branch coverage; see the scope limits in verification.

## Limitations

The shell is educational and runs external commands with the invoking account's
permissions. It is not a sandbox, production shell or complete POSIX shell.
External commands may have side effects and may run indefinitely; the verification
harness applies deadlines to its owned synthetic subprocesses. No public service
deployment is involved. Sanitizer success is bounded evidence, not proof that
every possible defect is absent.

## Learning and independent work

Personal documentation review, code walkthrough and independently implemented
change remain pending. The reserved challenge is explicitly opted-in append
redirection with regular-file checks and focused tests. It remains unimplemented.
The [learning guide](learning-guide.md) provides reading order, explanations,
prediction/debugging exercises and interview questions.

## Draft résumé evidence

Evidence-based draft, subject to confirmed publication:

> Built a bounded C17 foreground shell with deterministic quote parsing, builtins,
> POSIX process pipelines, exclusive output creation and child cleanup; verified
> parser boundaries and executable behavior with automated tests, sanitizers and
> measured source coverage.

This is an implementation evidence draft. It does not establish personal mastery,
independent learner completion or production suitability.
