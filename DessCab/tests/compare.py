"""Cross-check both host renders against the current WAVs with one pad."""

import sys
from pathlib import Path

import numpy as np
import soundfile as sf
from scipy import signal

from audio_stats import stats, wav
from bank_files import NAMES, bank_dir


def phrase(y):
    clip = y[160320:419520].copy()
    fade = np.hanning(959)
    clip[:480] *= fade[:480]
    clip[-480:] *= fade[-480:]
    return clip


def run(work, outputs, src, names):
    # The host accepts a single-precision input. Use the same values for
    # the independent 64-bit reference, including the first 3.34 s of history.
    x, rate = sf.read(src, dtype="float32")
    assert rate == 48000 and x.ndim == 1 and len(x) >= 419520
    assert np.isfinite(x).all() and np.std(phrase(x)) > 1e-6
    x.astype("<f4").tofile(work / "head.f32")
    for name in names:
        for i, cab in enumerate(NAMES):
            h, rate = sf.read(bank_dir(outputs) / (cab + ".wav"))
            assert rate == 48000 and h.shape == (4096,)
            y = np.fromfile(work / f"{name}-{i}.f32", dtype="<f4").astype(float)
            assert len(y) == len(x) and np.isfinite(y).all()
            expected = signal.fftconvolve(x.astype(float), h)[: len(y)] * 0.1020224868894761
            err = np.linalg.norm(y - expected) / np.linalg.norm(expected)
            null = 20 * np.log10(max(1e-14, err))
            assert null < -114, (cab, null)
            lu, tp = stats(wav(phrase(y)))
            ref_lu, ref_tp = stats(wav(phrase(expected)))
            # The input is supplied by the tester. Only the original listening
            # master was levelled to -20 LUFS. Verify the actual gain here.
            assert abs(lu - ref_lu) < 0.11 and abs(tp - ref_tp) < 0.11
            assert np.max(abs(y)) < 1 and tp < 0, "Reduce the level of the pre-cab fixture."
            print(name, cab, f"IR residual {null:.2f} dB | {lu:.1f} LUFS | {tp:.1f} dBTP")


if __name__ == "__main__":
    run(*map(Path, sys.argv[1:4]), sys.argv[4:])
