"""In-process generation adapter; no compiler or game bytes are shipped by this file.

This accepts only the already verified original library from the existing intake.
It deliberately does not change the APK reader, audio runtime, or module trust gate.
The C sources produced here are private player-local build products.
"""
from __future__ import annotations
import hashlib
import pathlib
import sys

LIB_BYTES = 598572
LIB_SHA256 = "c0d7622282531b771668b7700f9f0241128f557f94cb109aa2a73b93133e3245"

def generate(verified_library: pathlib.Path, fresh_output: pathlib.Path, lifter_dir: pathlib.Path):
    verified_library = verified_library.resolve(strict=True)
    if verified_library.stat().st_size != LIB_BYTES:
        raise ValueError("Unsupported input size")
    if hashlib.sha256(verified_library.read_bytes()).hexdigest() != LIB_SHA256:
        raise ValueError("Unsupported input identity")
    if fresh_output.exists():
        raise FileExistsError("Choose a new private output directory")
    fresh_output.mkdir()
    sys.path.insert(0, str(lifter_dir.resolve(strict=True)))
    try:
        import capstone
        if capstone.__version__ != "5.0.7":
            raise RuntimeError("Unsupported disassembler version")
        from lift import Lifter
        Lifter(str(verified_library)).run(str(fresh_output))
    finally:
        sys.path.pop(0)
    names = sorted(p.name for p in fresh_output.iterdir() if p.is_file())
    if len(names) != 22 or "funcs.inc" not in names:
        raise RuntimeError("Incomplete generation output")
    return {name: hashlib.sha256((fresh_output / name).read_bytes()).hexdigest() for name in names}