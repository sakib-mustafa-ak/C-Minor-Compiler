"""Run a command under an inherited Linux seccomp socket-denial filter."""

import ctypes
import errno
import os
import sys


def restrict_network():
    library = ctypes.CDLL("libseccomp.so.2")
    library.seccomp_init.argtypes = [ctypes.c_uint32]
    library.seccomp_init.restype = ctypes.c_void_p
    library.seccomp_rule_add.argtypes = [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_int, ctypes.c_uint]
    library.seccomp_load.argtypes = [ctypes.c_void_p]
    library.seccomp_release.argtypes = [ctypes.c_void_p]
    library.seccomp_syscall_resolve_name.argtypes = [ctypes.c_char_p]
    allow = 0x7FFF0000
    deny = 0x00050000 | errno.EPERM
    context = library.seccomp_init(allow)
    if not context:
        raise RuntimeError("seccomp initialization failed")
    try:
        for name in (
            b"socket", b"socketpair", b"connect", b"bind", b"listen", b"accept",
            b"accept4", b"sendto", b"sendmsg", b"sendmmsg", b"io_uring_setup",
        ):
            number = library.seccomp_syscall_resolve_name(name)
            if number < 0 or library.seccomp_rule_add(context, deny, number, 0) != 0:
                raise RuntimeError(f"cannot deny syscall {name!r}")
        if library.seccomp_load(context) != 0:
            raise RuntimeError("cannot load seccomp filter")
    finally:
        library.seccomp_release(context)


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit("usage: python3 scripts/without_network.py COMMAND [ARG...]")
    restrict_network()
    os.execvp(sys.argv[1], sys.argv[1:])
