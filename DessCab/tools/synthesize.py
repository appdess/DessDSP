"""Write the original DessCab bank and the bit-identical C++ representation.

The input consists of physical dimensions, acoustic filter parameters and
fixed seeds. No recordings, comparison files or training data are required.
"""

import argparse
import hashlib
import io
import wave
from pathlib import Path

import numpy as np
from drivers import TAPS, basalt, grove, three
from drivers import fs as RATE
from radiation import designs, radiate

# The standalone DessCab engine embeds its bank pad. DessAmp loads the WAV
# at its own established IR level and applies its usual gain exactly once.
PAD = 0.1020224868894761
BASALT_MATCH = 0.6195546539228832 / PAD


def kernels():
    # Keep one release bank. This generator takes no external IR inputs.
    drivers = {
        "Three 412": three(),
        "BASALT": basalt() * BASALT_MATCH,
        "Grove 412": grove(),
    }
    assert tuple(drivers) == tuple(designs)
    for name, driver in drivers.items():
        y = radiate(name, driver)
        assert len(y) == TAPS and np.isfinite(y).all() and max(abs(y)) < 0.96
        yield name, np.rint(y * 8388608).astype("<i4")


def write_wav(destination, pcm):
    buf = io.BytesIO()
    with wave.open(buf, "wb") as w:
        w.setparams((1, 3, RATE, 0, "NONE", "not compressed"))
        w.writeframes(pcm.view("u1").reshape(-1, 4)[:, :3].copy().tobytes())
    if not destination.exists():
        with destination.open("xb") as f:
            f.write(buf.getvalue())
    if destination.read_bytes() != buf.getvalue():
        raise ValueError(f"Preserving different existing file {destination}")
    print(hashlib.sha256(buf.getvalue()).hexdigest(), destination)


if __name__ == "__main__":
    p = argparse.ArgumentParser()
    p.add_argument("--wav", type=Path)
    p.add_argument("--header", type=Path)
    args = p.parse_args()
    if args.wav:
        args.wav.mkdir(parents=True, exist_ok=True)
    data = list(kernels())
    if args.wav:
        for name, pcm in data:
            write_wav(args.wav / (name + ".wav"), pcm)
    if args.header:
        with args.header.open("w") as f:
            f.write("#pragma once\n#include <cstdint>\nnamespace dc {\n")
            f.write(f"inline constexpr double bankPad = {PAD:.17g};\n")
            f.write(f"inline constexpr int32_t design[{len(data)}][4096] = {{\n")
            for _, pcm in data:
                f.write("{")
                for i in range(0, len(pcm), 16):
                    f.write(",".join(map(str, pcm[i : i + 16])) + ",\n")
                f.write("},\n")
            f.write("};\n}\n")
