"""Close cabinet designs for DessAmp. Inputs are the three original mathematical
drivers from this project, before quantization. No recordings are used here.
"""

from typing import NamedTuple

import numpy as np


class Cabinet(NamedTuple):
    # Three lengths are inside dimensions (m). The direct cone and the
    # off-axis zone have different delays, losses and breakup modes.
    shell: tuple
    # Outer-zone energy, path difference (m), damping corner (Hz).
    cone: tuple
    # Signed secondary paths, baffle mode Q, diffuse energy, decay, seed.
    returns: tuple
    # Residual modes of each driver, in Hz, Q, dB.
    modes: tuple
    level: float


def breakup(seed, amount):
    """Small flex modes. Higher modes overlap as damping increases."""
    rng = np.random.default_rng(seed)
    result = []
    for lo, hi, step, width, influence in [
        (370, 960, 79, 49, 0.68),
        (980, 2300, 91, 46, 0.93),
        (2300, 3980, 129, 75, 1.0),
        (4000, 6440, 165, 104, 0.82),
    ]:
        for i, hz in enumerate(np.arange(lo, hi, step)):
            center = hz + rng.uniform(-0.24, 0.24) * step
            q = center / (width * rng.uniform(0.85, 1.3))
            result.append((center, q, (-1.0) ** i * amount * influence * rng.uniform(0.57, 1.32)))
    return tuple(result)


designs = {
    # Quick attack with room for open chords in the low mids.
    "Three 412": Cabinet(
        (0.714, 0.767, 0.343),
        (0.027, 0.018, 5100),
        (0.044, -0.035, 0.035, 4.7, 0.109, 0.018, 17077),
        (
            (88, 3.95, 4.52),
            (110, 4.12, -4.2),
            (185, 2, -1.47),
            (330, 1.2, 1.13),
            (471, 3.3, 1.28),
            (620, 4.3, 1.3),
            (1020, 3.5, 0.51),
            (1460, 4.8, -1.74),
            (1670, 5.2, 0.46),
            (1960, 6.0, -4.92),
            (2310, 5.6, 4.63),
            (2590, 4, 0.83),
            (2970, 6.5, -3.7),
            (3520, 4.4, 3.8),
            (3930, 6, -0.35),
            (4760, 6, 0.45),
            (6160, 3.3, 8.49),
            (7220, 3.45, -6.9),
            (1170, 6.0, 0.94),
            (3020, 10.0, -1.6),
            (2650, 6.0, 0.44),
            (200, 5.6, -0.83),
            (1100, 7, 0.54),
            (2980, 8, -0.52),
            (5480, 6, -0.21),
            (246, 6.0, -0.86),
            (305, 4.0, 1.02),
            (1370, 7.0, -0.81),
            (1780, 5.0, 0.53),
            (2620, 7.0, 0.95),
            (4300, 5.0, -0.72),
            (5100, 7.0, -0.64),
        )
        + breakup(12122, 1.63),
        -0.045,
    ),
    # Deep braced box, with a tighter upper edge on palm mutes.
    "BASALT": Cabinet(
        (0.71, 0.72, 0.358),
        (0.055, 0.024, 4850),
        (0.072, -0.07, 0.041, 6.8, 0.206, 0.0146, 9331),
        (
            (90, 1.75, -1.81),
            (174, 4.2, -3.15),
            (235, 3.1, 1.97),
            (318, 2.2, 0.3),
            (496, 2.42, 2.52),
            (650, 2.9, 0.8),
            (924, 2.4, 1.01),
            (1400, 4.1, -1.15),
            (1720, 3, -0.39),
            (2190, 3.6, -4.17),
            (2700, 5.1, 2.1),
            (3060, 7.0, -1.6),
            (3540, 3, 0.54),
            (4280, 3.4, 0.51),
            (5230, 2.45, 2.02),
            (7080, 2.2, -4.04),
            (253, 3.8, 1.08),
            (738, 7, -0.85),
            (1190, 5.6, 1.29),
            (3525, 9.0, 0.47),
            (274, 6, -0.65),
            (519, 9.0, 1.5),
            (592, 5.0, -0.6),
            (2401, 7.0, 0.37),
            (5150, 6.0, 0.25),
            (245, 5.0, 1.27),
            (277, 6.0, -0.73),
            (360, 7.0, -0.77),
            (416, 7.0, 1.21),
            (471, 7.0, 1.52),
            (690, 6, -0.54),
            (1070, 4.6, -0.73),
            (1465, 5.5, 0.83),
            (1900, 6, 0.76),
            (2530, 7.0, -0.36),
            (4520, 6, 0.74),
        ),
        0.02,
    ),
    # Lighter cone with a rounder upper midrange and wider bass resonance.
    "Grove 412": Cabinet(
        (0.678, 0.695, 0.302),
        (0.071, 0.024, 4700),
        (-0.06, 0.051, -0.028, 5.2, 0.093, 0.0145, 22181),
        (
            (71, 1.57, 7.88),
            (159, 1.94, -2.36),
            (232, 3.1, -1.31),
            (295, 2.4, 0.01),
            (551, 3.16, 1.67),
            (755, 4.55, 0.61),
            (925, 2.6, -1.1),
            (1390, 2.1, -0.82),
            (1720, 4.1, 0.07),
            (2220, 4.0, 3.69),
            (2870, 4.21, -0.68),
            (3260, 3.6, -1.37),
            (3840, 5, 1.36),
            (4410, 4, 1.06),
            (6000, 2.59, -7.2),
            (7600, 2.52, -2.15),
            (102, 3.0, -0.53),
            (445, 4.0, 1.24),
            (678, 4.2, -1.0),
            (1070, 4, 0.5),
            (1275, 7, 1.15),
            (2135, 6.6, 1.16),
            (2710, 7.0, 0.5),
            (4650, 4.65, 0.42),
            (101, 3.0, -0.53),
            (249, 5.3, -1.05),
            (389, 4.0, 0.77),
            (487, 7.0, -1.35),
            (678, 4.4, -0.54),
            (950, 4.0, 0.29),
            (1360, 4, 0.79),
            (1690, 6.0, -0.86),
            (2140, 4.0, 0.48),
            (2720, 8.0, 1.35),
            (3650, 7.0, -0.7),
            (5570, 5.0, 0.53),
        )
        + breakup(62211, 1.38),
        0.41,
    ),
}


def voicing(flavor, motor):
    """Set the fixed bass, cone and treble response in the IR itself.

    The playback microphone then controls only movement relative to neutral.
    """
    if flavor == "Three 412":
        return motor
    n = 32768
    z = np.exp(-2j * np.pi * np.arange(1 + n // 2) / n)

    def shelf(hz, q, db, high=False):
        amp = 10.0 ** (db / 40.0)
        g = np.tan(np.pi * hz / 48000.0) * (np.sqrt(amp) if high else 1.0 / np.sqrt(amp))
        a = 1.0 - z
        b = g * (1.0 + z)
        lo, hi = (1.0, amp * amp) if high else (amp * amp, 1.0)
        return (hi * a * a + amp * a * b / q + lo * b * b) / (a * a + a * b / q + b * b)

    def bell(hz, q, db):
        amp = 10.0 ** (db / 40.0)
        a = 1.0 - z
        b = np.tan(np.pi * hz / 48000.0) * (1.0 + z)
        return (a * a + amp * a * b / q + b * b) / (a * a + a * b / (q * amp) + b * b)

    if flavor == "BASALT":
        low, body, mid, edge, peak, air, level, shift = -2.40, -1.35, 1.30, 1.55, 0.25, 3.65, 0.32, 1.0
    else:
        low, body, mid, edge, peak, air, level, shift = -0.65, -0.50, 0.95, 0.38, -0.95, 1.95, 0.10, 1.11
    h = shelf(156, 0.71, low) * bell(211, 1.1, body) * bell(1215 * shift, 2.1, mid)
    h *= (
        shelf(1870 * shift, 0.68, edge, True)
        * bell(3665 * shift, 4.1, peak)
        * shelf(4650 * shift, 0.77, air, True)
    )
    y = np.fft.irfft(h * np.fft.rfft(motor, n))
    assert max(abs(y[-64:])) < 1e-10
    return y[:4096] * 10.0 ** (level / 20.0)


def radiate(name, driver):
    """Combine the two zones, cavity returns and decaying panel vibration
    into a single causal 48 kHz impulse. No runtime convolution is added.
    """
    sr, size = 48000, 32768
    c = designs[name]
    driver = voicing(name, driver)
    z = np.exp((-2j * np.pi / size) * np.arange(1 + size // 2))

    def delay(metres):
        samples = metres * sr / 343.0
        integer = int(samples)
        return z**integer * (1.0 + (samples - integer) * (z - 1.0))

    def resonance(hz, q, db=None):
        theta = 2 * np.pi * hz / sr
        middle = 1.0 - 2.0 * np.cos(theta) * z + z * z
        side = np.sin(theta) / (2.0 * q) * (1.0 - z * z)
        if db is None:
            return 0.5 * (1.0 - np.cos(theta)) * (1.0 + z) ** 2 / (middle + side)
        a = 10.0 ** (db / 40.0)
        return (middle + a * side) / (middle + side / a)

    x, y, d = c.shell
    mix, path, corner = c.cone
    side, back, floor, q, diffuse, decay, seed = c.returns
    # Different paths within one motor, then the adjacent drivers coupled
    # through the baffle. Delay is relative to the first arrival.
    cone = (1.0 - mix) + mix * delay(path) * resonance(corner, 0.684)
    baffle = (
        1.0
        + side * delay(x * 0.41) * resonance(3900.0, 0.71)
        + back * delay(d * 2.0) * resonance(2110.0, 0.62)
        + floor * delay(y * 0.54) * resonance(2750.0, 0.65)
    )
    for hz, band, gain in c.modes:
        cone *= resonance(hz, band, gain)
    for i, span in enumerate((x, y, d)):
        for mode, level in enumerate((0.39, -0.27, 0.13), 1):
            baffle *= resonance(343.0 * mode / (2.0 * span), q + mode, level * (-1) ** i)
    # A quiet, damped return from the shell. Low modes ring longer than the
    # broken-up cone. The seed fixes the directions and spacing of the paths.
    rng = np.random.default_rng(seed)
    cloud = np.zeros(size)
    for decay_scale, level, offset in ((1.0, 1.0, 0.0019), (0.62, 0.54, 0.00084)):
        count = int(sr * 0.069)
        noise = rng.normal(size=count)
        noise *= np.exp(-np.arange(count) / (sr * decay * decay_scale))
        start = int(offset * sr)
        cloud[start : start + count] += (level * diffuse / np.linalg.norm(noise)) * noise
    baffle += np.fft.rfft(cloud) * resonance(3100.0, 0.61)
    h = np.fft.rfft(driver, size) * cone * baffle
    y = np.fft.irfft(h)
    assert np.max(np.abs(y[-64:])) < 1.0e-9
    y = y[:4096].copy()
    y[-384:] *= np.cos(np.linspace(0, np.pi / 2, 384)) ** 2
    return y * 10.0 ** (c.level / 20.0)
