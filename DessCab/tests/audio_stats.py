"""Loudness and true peak of a 48 kHz mono probe, evaluated offline."""

import io
import re
import subprocess

import soundfile as sf


def wav(x):
    buf = io.BytesIO()
    sf.write(buf, x, 48000, format="WAV", subtype="PCM_24")
    return buf.getvalue()


def stats(data):
    proc = subprocess.run(
        [
            "ffmpeg", "-hide_banner", "-nostats", "-threads", "1",
            "-filter_threads", "1", "-i", "pipe:0",
            "-af", "ebur128=peak=true:framelog=verbose", "-f", "null", "-",
        ],
        input=data, capture_output=True, check=True,
    )
    summary = proc.stderr.decode().split("Summary:")[-1]
    return [float(re.search(key + r":\s+([-\d.]+)", summary)[1]) for key in ("I", "Peak")]
