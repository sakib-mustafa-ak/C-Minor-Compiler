# Dependencies, Toolchain & Licenses

Verified environment: Ubuntu 24.04 Linux x86-64.

| Component | Verified Version | Role & Upstream License |
|---|---|---|
| GCC (`gcc`) | 13.3.0 | Compiles the C17 compiler (`-std=c17`) and assembles/links `.s`/`.o` outputs; GPLv3+ with runtime exceptions |
| LLVM `llc` | Ubuntu LLVM 18.1.3 | Lowers generated LLVM IR (`.ll`) to x86-64 assembly (`-O0 -mtriple=x86_64-pc-linux-gnu -filetype=asm`); Apache 2.0 with LLVM exceptions |
| GNU Binutils (`as`, `readelf`) | 2.42 | Preflight `as --64` assembly validation and ELF inspection; GPLv3+ |
| GNU Make (`make`) | 4.3 | Build and verification orchestration; GPLv3+ |
| `file` | 5.45 | ELF executable inspection; BSD-style |
| Python (`python3`) | 3.12.3 | Test runners, release staging, clean-copy harness, and optional Studio HTTP UI only (**not** used by `cminorcc` at runtime); PSF license |
| `libseccomp` (`libseccomp.so.2`) | Host system library | Optional offline network-denial filter (`C/scripts/without_network.py`); LGPL 2.1 |

## Runtime Independence

- `ldd C/build/cminorcc` and `ldd C/build/cminor-studio-inspect` show zero `libpython` linkage (only `libc.so.6` and Linux dynamic loader).
- Compiled C Minor programs link only against standard Linux CRT startup and `libc.so.6`, with no project-specific runtime library.
- The local SRS documents (`SRS.txt`, `C_Minor_Compiler_SRS_v1_0.pdf`) are excluded from Git and release archives.
