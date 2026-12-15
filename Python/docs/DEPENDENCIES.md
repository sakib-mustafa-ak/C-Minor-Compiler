# Dependencies and licenses

The verified environment is Linux x86-64 on Ubuntu 24.04 with the installed host startup/linking facilities. These are observed versions of the existing tools, not instructions to downgrade or replace a working host.

| Tool | Verified version | Role and upstream source |
|---|---|---|
| Python | 3.12.3 | Compiler and tests; standard library only. PSF license. [Release](https://www.python.org/downloads/release/python-3123/) |
| LLVM llc | Ubuntu LLVM 18.1.3 | Textual LLVM IR to assembly; Apache 2.0 with LLVM exceptions. [LLVM releases](https://releases.llvm.org/) |
| GCC | 13.3.0 | Assembly and object inputs for native verification; GPLv3 or later, with runtime exceptions where applicable. [GCC releases](https://gcc.gnu.org/releases.html) |
| GNU Binutils | 2.42 | Assembly validation, ELF inspection and linking; GNU package licensing. [Binutils](https://www.gnu.org/software/binutils/) |
| GNU Make | 4.3 | Build and test targets; GPLv3 or later. [GNU Make](https://www.gnu.org/software/make/) |
| file | 5.45 | Executable inspection; BSD-style package license. [Upstream](https://www.darwinsys.com/file/) |
| libseccomp | Host library `libseccomp.so.2` | Only for the optional isolation procedure; LGPL 2.1. [Upstream](https://github.com/seccomp/libseccomp) |

Obtain prebuilt system packages from the Ubuntu package repositories or the upstream sources above. On Ubuntu, install the matching `python3`, `llvm-18`, `gcc-13`, `binutils`, `make`, and `file` packages and ensure `llc` and `gcc` on PATH select the intended versions. The verification takes the actual installed version from `llc --version`. Ubuntu package copyright notices are installed under `/usr/share/doc/<package>/copyright`. The submission stages the compiler and generated evidence. It does not bundle these tool packages. Program linking uses ordinary system startup and libc, and introduces no project-specific runtime. [Observed versions](../evidence/m5/environment.txt) · [Offline Make and backend versions](../evidence/m6/clean-copy.txt)

Appendix B examples are course-provided test fixtures. The course specification remains local and is excluded from staging. See [AI assistance](AI_ASSISTANCE.md) for assisted work.
