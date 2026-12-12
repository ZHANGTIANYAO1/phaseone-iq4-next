"""Build and call the offline uint16 moments backends, including packing cost.

The C entry points accept packed native-endian uint16 planes.  Every callable
returned by build_native() validates the input and uses numpy.require to get
an aligned C-contiguous view.  Continuous aligned input is used directly;
CFA slices, transposed/reversed views, and unaligned byte-stride input are
explicitly copied.  Benchmarking this callable includes this packing work.
No camera or other process is accessed.
"""
import ctypes
import hashlib
import os
from pathlib import Path
import platform
import shutil
import subprocess
import tempfile

import numpy as np

MAX_HH2 = (8 * 65535) ** 2
MAX_CENTERS = ((1 << 63) - 1) // MAX_HH2


def _wrap(library, symbol, backend):
    function = getattr(library, symbol)
    function.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_size_t,
                         ctypes.POINTER(ctypes.c_uint64), ctypes.POINTER(ctypes.c_uint64)]
    function.restype = ctypes.c_int

    def moments(plane):
        if not isinstance(plane, np.ndarray) or plane.ndim != 2 or plane.dtype != np.dtype(np.uint16):
            raise ValueError("native moments require a native-endian 2D uint16 ndarray")
        height, width = plane.shape
        if min(height, width) < 3:
            return 0, 0  # No valid centers, matching the numpy reference.
        if (height - 2) * (width - 2) > MAX_CENTERS:
            raise ValueError("moments would exceed the supported signed 64-bit bound")
        packed = np.require(plane, requirements=["C", "A"])
        gradient, high = ctypes.c_uint64(), ctypes.c_uint64()
        if function(packed.ctypes.data, height, width, ctypes.byref(gradient), ctypes.byref(high)):
            raise ValueError("native moments rejected the plane dimensions")
        return gradient.value, high.value

    moments.__name__ = "moments_" + backend
    moments.backend = backend
    moments.library = library  # Keep the loaded library alive with the callable.
    moments.packing = "aligned C-contiguous uint16; strided or unaligned inputs are copied"
    return moments


def build_native(output_directory):
    """Compile locally and return {'scalar': callable, 'neon': callable if built}.

    Build products, compiler diagnostics and transient object files remain under
    output_directory.  The filename is keyed by source/compiler/options.  This
    builds only for the current host; it neither cross-executes nor installs.
    """
    output = Path(output_directory).resolve()
    output.mkdir(parents=True, exist_ok=True)
    source = Path(__file__).with_name("moments.c")
    compiler = shutil.which("cc")
    if compiler is None:
        raise RuntimeError("a local C compiler is required for the optional native backend")
    system = platform.system()
    shared = ["-dynamiclib"] if system == "Darwin" else ["-shared", "-fPIC"]
    identity = subprocess.run([compiler, "--version"], check=True, stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, text=True).stdout
    # Keep the scalar backend scalar; explicit NEON intrinsics remain enabled.
    scalar_flags = (["-fno-vectorize", "-fno-slp-vectorize"] if "clang" in identity.lower()
                    else ["-fno-tree-vectorize", "-fno-tree-slp-vectorize"])
    flags = ["-O3", "-std=c11", "-Wall", "-Wextra", "-Werror"] + scalar_flags + shared
    key = hashlib.sha256(source.read_bytes() + identity.encode() +
                         repr((flags, platform.machine())).encode()).hexdigest()[:20]
    target = output / ("moments-" + key + (".dylib" if system == "Darwin" else ".so"))
    if not target.is_file():
        # TMPDIR also contains any compiler-created intermediates in this directory.
        with tempfile.TemporaryDirectory(prefix="compile-", dir=str(output)) as temporary:
            built = Path(temporary) / target.name
            env = os.environ.copy()
            env["TMPDIR"] = temporary
            run = subprocess.run([compiler] + flags + [str(source), "-o", str(built)],
                                 check=False, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                 text=True, env=env)
            (output / ("compile-" + key + ".log")).write_text(run.stdout, encoding="utf-8")
            if run.returncode:
                raise RuntimeError("native backend build failed; see " + str(output / ("compile-" + key + ".log")))
            os.replace(str(built), str(target))
    library = ctypes.CDLL(str(target))
    result = {"scalar": _wrap(library, "iq4af_moments_scalar", "scalar")}
    library.iq4af_has_neon.argtypes = []
    library.iq4af_has_neon.restype = ctypes.c_int
    if library.iq4af_has_neon():
        result["neon"] = _wrap(library, "iq4af_moments_neon", "neon")
    return result
