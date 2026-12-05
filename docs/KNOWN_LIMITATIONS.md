# Known limitations and open obligations

- The compiler targets Linux x86-64 with one tested backend family. Linkage of other targets and toolchain versions remains outside the verified environment.
- Syntax recovery scans for a plausible next top-level function definition and reports up to eight errors. It can miss additional errors within a malformed function. Semantic analysis stops at the first error.
- The documented input limits are 1 MiB and 128 active parser recursion levels. The latter is an implementation count, so the enclosing statement and expression consume levels too. Each external backend command has a 15-second timeout; verification bounds individual compiler and executable invocations to five seconds.
- The language defines no execution result for signed overflow, invalid division or uninitialized reads. The compiler does not diagnose all such executions.
- Technical validation is separate from student review of expected results, personal implementation, independent inspection and the ownership walkthrough. Final acceptance and archive creation are pending.
