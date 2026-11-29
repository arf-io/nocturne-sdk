"""The CFFI declarations selected from the installed Nocturne SDK."""

from ._native import ffi, lib

# Floating macros of the headers (such as NT_DATA_NUMBER_LIMIT) cannot be
# CFFI constants, so the build exposes each as a const variable.
_PREFIX = "nt_const_"
_FLOATS = {name[len(_PREFIX):]: getattr(lib, name) for name in dir(lib) if name.startswith(_PREFIX)}
globals().update(_FLOATS)

__all__ = ["ffi", "lib", *_FLOATS]
