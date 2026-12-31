"""Compare every exported IR and two cycles of each private audition loop."""

from pathlib import Path
import sys
import numpy as np
from scipy import signal
import soundfile as sf

from audio_stats import stats, wav
from bank_files import NAMES, bank_dir


def run(q, out):
    grid = np.fromfile(q / "AU-grid.f32", dtype="<f4").reshape((len(NAMES), 5, 6, -1))
    custom, sr = sf.read(q / "moved.wav")
    assert sr == 48000 and sf.info(q / "moved.wav").subtype == "PCM_24"
    error = np.max(abs(custom * 0.1020224868894761 - grid[1, 3, 4, :4096]))
    assert error < 1e-7
    print("Custom export vs real AU, absolute error", error)
    dry = np.fromfile(q / "head.f32", dtype="<f4")[160320:419520]
    assert len(dry) == 259200 and np.isfinite(dry).all()
    fade = np.hanning(959).astype("float32")
    for i, title in enumerate(NAMES):
        name = title + ".wav"
        assert (q / name).read_bytes() == (bank_dir(out) / name).read_bytes()
        kernel, sr = sf.read(q / name)
        assert sr == 48000 and kernel.shape == (4096,)
        for loop, (start, end) in enumerate([(0, 259200), (48000, 124800), (125760, 256320)]):
            n = end - start
            x = np.fromfile(q / f"listen-{i}-{loop}.f32", dtype="<f4").astype(float)
            assert x.shape == (2 * n,) and np.isfinite(x).all() and abs(x).max() < 0.89
            # The player fades the dry guitar, then runs the cab continuously.
            # The previous pass's tail must carry into the start of pass two.
            riff = dry[start:end].copy()
            riff[:480] *= fade[:480]
            riff[-480:] *= fade[-480:]
            expected = signal.fftconvolve(np.tile(riff, 2).astype(float), kernel)[:2*n] * 0.1020224868894761
            energy = np.linalg.norm(expected)
            assert energy > 1e-7, "Provide a phrase with audio in all three loops"
            residual = 20 * np.log10(max(1e-14, np.linalg.norm(x - expected) / energy))
            boundary = abs(x[n] - x[n - 1])
            assert boundary < 0.01 and residual < -114, (title, loop, boundary, residual)
            level, peak = stats(wav(x[:n]))
            reference = stats(wav(expected[:n]))
            assert abs(level - reference[0]) < 0.11 and abs(peak - reference[1]) < 0.11 and peak < 0
            print(name, f"loop {loop} boundary {boundary:.6f}, residual {residual:.2f} dB, {level:.1f} LUFS, {peak:.1f} dBTP")


if __name__ == "__main__":
    run(*map(Path, sys.argv[1:]))
