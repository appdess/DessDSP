"""Three original 48 kHz pressure responses. All dimensions in metres."""

import math
from typing import NamedTuple

import numpy as np

fs = 48000
TAPS = 4096


def eq(f, f0, q, mode, g=0.0):
    w = 2 * np.pi * f0 / fs
    a = np.sin(w) / (2 * q)
    c = np.cos(w)
    z = np.exp(-2j * np.pi * f / fs)
    m = 1 - 2 * c * z + z * z
    n = a * (1 - z * z)
    if mode == "peak":
        u = 10 ** (g / 40)
        return (m + u * n) / (m + n / u)
    return ((1 + c) * 0.5 * (1 - z) ** 2 if mode == "hp" else (1 - c) * 0.5 * (1 + z) ** 2) / (m + n)


def three():
    """Low-tuned closed cabinet with overlapping cap and cone contributions."""
    n = 65536
    z = np.exp(-2j * np.pi * np.arange(n // 2 + 1) / n)

    def section(freq, q, kind="peak", gain=0):
        w = 2 * math.pi * freq / fs
        c, a = math.cos(w), math.sin(w) / (2 * q)
        if kind == "peak":
            s = 10 ** (gain / 40)
            b = (1 + a * s, -2 * c, 1 - a * s)
            d = (1 + a / s, -2 * c, 1 - a / s)
        else:
            sign = 1 if kind == "hp" else -1
            r = (1 + sign * c) * 0.5
            b, d = (r, -2 * sign * r, r), (1 + a, -2 * c, 1 - a)
        result = lambda p: p[0] + p[1] * z + p[2] * z * z
        return result(b) / result(d)

    h = section(67, 0.58, "hp") * section(52.93, 0.94, "hp")
    h *= section(6370, 0.55, "lp") * section(6624.8, 1.05, "lp")
    for f, q, g in [
        (123, 1.1, 3.3),
        (365, 0.86, -1.6),
        (1040, 1.65, -2.85),
        (2190, 0.75, 2.5),
        (1435, 5.6, 1.458),
        (1775, 8.7, -0.9936),
        (2370, 7.82, 1.242),
        (2810, 9, -1.7928),
        (3190, 6.9, 1.242),
        (3530, 10.2, -1.8576),
        (4115, 9.3, 1.674),
        (4550, 9.6, -1.458),
        (5175, 11.6, 2.214),
        (5860, 11.1, -1.674),
        (7080, 6.5, 2.376),
        (86, 1.4, -1),
        (114, 1.4, 7.48),
        (153, 1.4, 3.85),
        (206, 2.32, 5.39),
        (270, 2.32, 3.49),
        (334, 2.32, 4.13),
        (409, 3.828, 4.03),
        (505, 2.32, -2.4),
        (627, 2.32, 7.06),
        (785, 2.32, 8.45),
        (1008, 3.828, -0.89),
        (1274, 2.32, 4.01),
        (1660, 2.32, 1.72),
        (2070, 2.32, 6.84),
        (2560, 3.828, 1.13),
        (3225, 2.32, 7.05),
        (4120, 2.32, 2.57),
        (5300, 2.32, 3.4),
        (6710, 2.32, -6.75),
    ]:
        h *= section(f, q, gain=g)
    h *= 0.866 + 0.134 * z**8 * section(5370, 0.70, "lp")
    room = np.ones_like(z)
    for lag, gain, hz in [(26, 0.089, 4700), (60, -0.118, 3910), (101, 0.026, 5630), (208, 0.045, 2910)]:
        room += gain * z**lag * section(hz, 0.76, "lp")
    y = np.fft.irfft(h * room)[:TAPS].copy()
    y[-320:] *= np.cos(np.linspace(0, np.pi / 2, 320)) ** 2
    return y * 10 ** (2.98116 / 20)


def basalt():
    """Sum the near field of a central dome and three concentric rings."""
    x, gap, cap, tune, cutoff, mass, bite, air, seed = (0.046, 0.051, 0.565, 92, 4950, 4.9, 1.65, 1.0, 971)
    rng = np.random.default_rng(seed)
    n = 16384
    f = np.fft.rfftfreq(n, 1 / fs)
    delay = lambda seconds: np.exp(-2j * np.pi * f * seconds)
    lp = lambda hz, q=0.707: eq(f, hz, q, "lp")
    peak = lambda hz, q, g: eq(f, hz, q, "peak", g)
    # Four short paths through a shallow cone. Use the local tweeter-like
    # breakup zone as a reference and retain differential path lengths.
    path0 = np.hypot(gap + 0.018, x)
    wave = 0j
    for radius, depth, count, w in [
        (0, 0.018, 1, cap),
        (0.041, 0.021, 12, 0.54 * (1 - cap)),
        (0.078, 0.013, 16, 0.31 * (1 - cap)),
        (0.112, 0.003, 20, 0.15 * (1 - cap)),
    ]:
        for a in 2 * np.pi * (np.arange(count) + 0.21) / count:
            d = np.sqrt((x - radius * np.cos(a)) ** 2 + (radius * np.sin(a)) ** 2 + (gap + depth) ** 2)
            wave += (
                w
                / count
                * (0.48 + 0.52 * (gap + depth) / d)
                * path0
                / d
                * delay(0.000095 + (d - path0) / 343)
            )
    # Sealed bass alignment, cone loss and local drive.
    h = wave * eq(f, tune, 0.84, "hp") * eq(f, tune * 0.90, 0.78, "hp")
    h *= peak(tune * 1.48, 1.04, mass) * peak(225, 0.84, 2.1) * peak(545, 2.5, -2.6)
    h *= peak(765, 3.8, 1.8) * peak(1075, 2.3, -4.5) * peak(1480, 2.8, -1.7)
    h *= peak(2380, 1.55, bite) * peak(3090, 4.0, -1.4) * peak(3780, 2.7, bite * 0.57)
    h *= lp(cutoff, 0.65) * lp(cutoff, 1.05) * lp(cutoff * 1.13, 0.77)
    # Signed, damped modes of the baffle and cone. Nonuniform bandwidth
    # makes the low mid resonances persist slightly longer than treble.
    modes = [
        (264, 4, -2),
        (410, 8, 2),
        (510, 7, -4),
        (720, 5, 2),
        (965, 8, -3.5),
        (1380, 4, 2),
        (1910, 4, -2),
        (2240, 6, 2.6),
        (3530, 4, 1.3),
    ]
    for hz, q, g in modes:
        h *= peak(hz, q, g)
    for low, high, step, width, amount in [
        (185, 490, 49, 26, 3.4),
        (490, 1280, 56, 31, 4.0),
        (1280, 2830, 83, 52, 2.6),
        (2830, 5900, 126, 91, 1.65),
    ]:
        for i, hz in enumerate(np.arange(low, high, step)):
            center = hz + rng.uniform(-0.35, 0.35) * step
            q = center / (width * rng.uniform(0.63, 1.35))
            sign = (-1) ** i
            h *= peak(center, q, sign * amount * rng.uniform(0.45, 1.45) * air)
    # Adjacent drivers, internal bounce and a diffuse rear return.
    bounce = 0j
    for length, w in [(0.287, 0.132), (0.397, 0.083), (0.548, -0.114), (0.717, 0.072), (0.881, -0.05)]:
        bounce += w * delay((length - x * 0.45) / 343)
    diffuse = np.zeros(n)
    t = np.arange(1200) / fs
    diffuse[52:1252] = rng.normal(size=t.size) * np.exp(-t / 0.0065)
    diffuse *= 0.128 / np.linalg.norm(diffuse)
    h *= 1 + air * (bounce * lp(2730) + np.fft.rfft(diffuse) * lp(3560))
    y = np.fft.irfft(h)[:4096].copy()
    y[-640:] *= 0.5 + 0.5 * np.cos(np.linspace(0, np.pi, 640))
    return y / np.linalg.norm(y) * 0.25


class Box(NamedTuple):
    name: str
    shell: tuple  # Internal width, height, depth and damping
    driver: tuple  # Two acoustic HP corners, sealed Q, LP corner, cone delay mix
    body: tuple  # Manually voiced resonances, Hz / Q / dB
    breakup: tuple  # Additional cone modes, Hz / Q / dB
    scatter: tuple  # Baffle return, breakup roughness, seed
    gain: float  # Constant scalar at the WAV bank's reference level


def grove():
    """Contributions of the direct cone, other drivers and cabinet modes."""
    c = Box(
        "Grove 412",
        (0.683, 0.786, 0.304, 0.77),
        (67, 86, 0.75, 5570, 0.22),
        (
            (151, 1.34, 4.7),
            (329, 2.2, -1.25),
            (546, 3.55, -1.25),
            (740, 3.2, 0.7),
            (1020, 1.38, -2.5),
            (1610, 2.2, -1.2),
            (2010, 2.2, 1.45),
            (3460, 1.28, 1.8),
            (4210, 2.6, 2.1),
        ),
        (
            (231, 5, -1.8),
            (315, 5, 1.2),
            (490, 6, 1.4),
            (861, 6, -1.7),
            (1280, 4, 0.85),
            (1910, 7, -2.6),
            (2650, 5, -3.1),
            (3090, 6, 1.6),
            (3870, 6, 1.8),
            (5070, 5, -1.6),
        ),
        (1.05, 1.15, 2089),
        1.75412,
    )
    # Evaluate causal digital filters, with generous zero padding. z is a unit delay.
    size = 16384
    z = np.exp(-2j * np.pi * np.arange(1 + size // 2) / size)
    z2 = z * z

    def delay(metres):
        samples = metres * fs / 343
        k = int(samples)
        return z**k * (1.0 + (samples - k) * (z - 1.0))

    def section(freq, q, gain=0, mode="bell"):
        theta = 2 * np.pi * freq / fs
        a = np.sin(theta) / (2 * q)
        cosine = np.cos(theta)
        den = 1.0 - 2 * cosine * z + z2
        diff = a * (1.0 - z2)
        if mode == "lp":
            return (1.0 - cosine) * 0.5 * (1 + z) ** 2 / (den + diff)
        if mode == "hp":
            return (1.0 + cosine) * 0.5 * (1 - z) ** 2 / (den + diff)
        A = 10 ** (gain / 40.0)
        return (den + A * diff) / (den + diff / A)

    width, height, depth, damping = c.shell
    pole, corner, q, roll, cone = c.driver
    reflected, rough, seed = c.scatter
    rng = np.random.default_rng(seed)
    h = section(pole, 0.62, mode="hp") * section(corner, q, mode="hp")
    h *= section(roll * 0.91, 0.77, mode="lp") * section(roll * 1.12, 0.68, mode="lp")
    h *= (
        section(roll, 0.64, mode="lp")
        * section(roll * 1.04, 1.31, mode="lp")
        * section(roll * 1.17, 0.73, mode="lp")
    )
    for f, bw, g in c.body + c.breakup:
        h *= section(f, bw, g)

    # Staggered cone breakup and local flex modes. Higher modes have
    # broader losses. Fixed signs and seeds make every release reproducible.
    for a, b, n, bw, level in [
        (170, 500, 7, 38, 1.8),
        (520, 1380, 13, 57, 2.1),
        (1400, 3200, 18, 104, 1.85),
        (3250, 6500, 21, 146, 1.7),
    ]:
        for i in range(n):
            hz = a + (b - a) * (i + rng.uniform(0.15, 0.85)) / n
            strength = (1.0 - 2 * (i % 2)) * level * rough * rng.uniform(0.56, 1.38)
            h *= section(hz, hz / (bw * rng.uniform(0.7, 1.45)), strength)
    # A primary cap wave and two delayed rings, with their own losses.
    h *= (
        1
        - cone
        + cone
        * (
            0.66 * delay(0.022 + depth * 0.031) * section(5500, 0.76, mode="lp")
            + 0.34 * delay(0.069 + height * 0.021) * section(2560, 0.78, mode="lp")
        )
    )
    # Other cones and internal returns, referenced to the first arrival.
    paths = [
        (0.5 * width - 0.04, 0.116),
        (0.5 * height + 0.016, 0.092),
        (0.5 * np.hypot(width, height), -0.072),
        (2 * depth, -0.135),
        (2 * np.hypot(depth, width * 0.37), 0.089),
        (height + depth, 0.055),
    ]
    cabinet = sum(g * delay(d) * section(4050 - 1260 * d, 0.72, mode="lp") for d, g in paths)
    # Damped, coupled cavity modes. Mix only a small portion of the pressure
    # leaking through the cone. The dry incident wave is always present.
    for i, span in enumerate((width, height, depth)):
        for mode in (1, 2, 3):
            resonance = 343 * mode / (2 * span)
            h *= section(resonance, 4 + 2 * damping + mode, (-1) ** (mode + i) * 0.94 * (1.75 - damping))
    t = np.arange(1380) / fs
    scatter = np.zeros(size)
    scatter[61 : 61 + len(t)] = rng.normal(size=len(t)) * np.exp(-t / (0.0051 / damping))
    scatter *= 0.093 / np.linalg.norm(scatter)
    h *= 1.0 + reflected * (cabinet + np.fft.rfft(scatter) * section(3940, 0.84, mode="lp"))
    y = np.fft.irfft(h)
    assert np.max(abs(y[-128:])) < 1e-8
    ir = y[:4096].copy()
    ir[-512:] *= np.cos(np.linspace(0, np.pi / 2, 512)) ** 2
    return ir / np.linalg.norm(ir) * c.gain
