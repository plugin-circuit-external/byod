#!/usr/bin/env python3
"""Writes the impulse responses of "Amp IRs" and "LoFi IRs" into res/amp_irs and res/lofi_irs, calculated from a few filters.

They stand in for the original's, which are recordings nobody is named for. These are neither recordings nor made from any:
every value below was chosen by hand. Filters are the ones of the Audio EQ Cookbook, 96 kHz, mono, 24 bit.
The plugin gives each response the same energy, so the level isn't set here.
"""
import math
from pathlib import Path
import struct

RATE = 96000
LENGTH = 8192

# Each entry: filters as (type, frequency in Hz, Q, gain in dB), then echoes as (delay in ms, gain): sound from the back of an open
# cabinet, from a case or a second speaker. All of them are filtered.
AMP = {
    # Light and clear, with a soft bass: the back is open and cancels part of it
    "Open Back": ([("highpass", 75, 0.8, 0), ("peak", 150, 0.8, 6.0), ("peak", 650, 0.8, -3.0), ("peak", 2300, 1.0, 2.5),
                   ("peak", 3600, 2.0, 3.0), ("lowpass", 5800, 0.8, 0), ("lowpass", 7000, 0.7, 0)], [(1.35, -0.22)]),
    # Punchy, with a strong upper middle
    "Closed Back": ([("highpass", 80, 1.1, 0), ("peak", 130, 1.4, 4.5), ("peak", 480, 1.0, -4.0), ("peak", 1700, 1.1, 3.0),
                     ("peak", 2900, 1.6, 5.5), ("peak", 4100, 3.5, -4.0), ("lowpass", 4900, 1.0, 0), ("lowpass", 5400, 0.7, 0)], [(0.42, 0.18)]),
    # Large and dark: deep resonance, scooped middle
    "Dark Closed Back": ([("highpass", 62, 1.2, 0), ("peak", 95, 1.3, 6.0), ("peak", 420, 0.7, -9.0), ("peak", 1250, 1.2, 2.0),
                          ("peak", 2200, 1.8, 3.0), ("lowpass", 3700, 0.9, 0), ("lowpass", 4300, 0.7, 0)], [(0.61, 0.22), (1.05, -0.10)]),
    # Several small speakers for a bass guitar
    "Bass": ([("highpass", 42, 0.9, 0), ("peak", 75, 0.9, 3.0), ("peak", 700, 0.8, 5.5),
              ("peak", 1900, 1.3, 1.5), ("lowpass", 2800, 0.7, 0), ("lowpass", 4600, 0.7, 0)], [(0.33, 0.15)]),
}

LOFI = {
    # Tiny speaker in a flat case, nothing but middle
    "Mini Keys 1": ([("highpass", 420, 0.9, 0), ("highpass", 300, 0.7, 0), ("peak", 1150, 3.0, 9.0), ("peak", 2600, 4.0, 6.0), ("lowpass", 5200, 0.9, 0)], [(0.21, 0.35)]),
    # The same idea, brighter and hollow
    "Mini Keys 2": ([("highpass", 260, 0.8, 0), ("peak", 700, 2.5, -8.0), ("peak", 1900, 3.0, 7.0), ("peak", 4600, 3.5, 8.0), ("lowpass", 8500, 0.8, 0)], [(0.38, -0.40)]),
    # Round, dull, with a boxy resonance
    "Cassette Speaker": ([("highpass", 170, 1.3, 0), ("peak", 330, 2.2, 7.0), ("peak", 1400, 1.0, -4.0), ("lowpass", 3400, 0.9, 0), ("lowpass", 4200, 0.7, 0)], [(0.55, 0.25)]),
    # Thin and ringing, like a signal through a cheap transformer
    "Toy Circuits": ([("highpass", 900, 1.0, 0), ("highpass", 700, 0.7, 0), ("peak", 3100, 9.0, 16.0), ("peak", 6200, 6.0, 9.0), ("lowpass", 10000, 0.7, 0)], []),
    # A small microphone behind a grille: a nasal band
    "Toy Mic": ([("highpass", 550, 0.8, 0), ("highpass", 550, 0.8, 0), ("peak", 1600, 1.5, 8.0), ("lowpass", 3000, 1.2, 0), ("lowpass", 3300, 0.7, 0)], [(0.13, 0.5)]),
    # A paper cone that rattles in two places
    "Toy Speaker": ([("highpass", 350, 1.5, 0), ("peak", 860, 7.0, 12.0), ("peak", 2050, 8.0, 11.0), ("peak", 1300, 2.0, -6.0), ("lowpass", 6000, 0.8, 0)], [(0.30, 0.30), (0.74, -0.20)]),
    # Built-in speakers of larger keyboards: fuller, each with another case
    "Keyboard 1": ([("highpass", 140, 0.9, 0), ("peak", 240, 1.5, 4.0), ("peak", 3000, 1.0, 3.0), ("lowpass", 9500, 0.7, 0)], [(0.90, 0.30)]),
    "Keyboard 2": ([("highpass", 200, 1.1, 0), ("peak", 520, 1.8, 6.0), ("peak", 1500, 1.2, -5.0), ("peak", 5200, 1.8, 5.0), ("lowpass", 8000, 0.8, 0)], [(1.60, 0.42), (3.10, 0.20)]),
    "Keyboard 3": ([("highpass", 110, 0.8, 0), ("peak", 180, 2.0, 4.0), ("peak", 950, 1.2, 9.0), ("lowpass", 5200, 0.7, 0)], [(2.30, -0.45), (4.70, 0.25)]),
    "Keyboard 4": ([("highpass", 280, 0.9, 0), ("peak", 1000, 2.0, -7.0), ("peak", 2400, 2.2, 7.0), ("peak", 7000, 2.0, 4.0), ("lowpass", 11000, 0.7, 0)], [(1.10, -0.35), (5.20, 0.30), (7.90, -0.18)]),
}


def coefficients(kind, frequency, q, gain):
    w = 2 * math.pi * frequency / RATE
    c, alpha, a = math.cos(w), math.sin(w) / (2 * q), 10 ** (gain / 40)
    if kind == "peak":
        b, d = (1 + alpha * a, -2 * c, 1 - alpha * a), (1 + alpha / a, -2 * c, 1 - alpha / a)
    elif kind == "lowpass":
        b, d = ((1 - c) / 2, 1 - c, (1 - c) / 2), (1 + alpha, -2 * c, 1 - alpha)
    else:
        b, d = ((1 + c) / 2, -(1 + c), (1 + c) / 2), (1 + alpha, -2 * c, 1 - alpha)
    return [x / d[0] for x in b], [x / d[0] for x in d]


def response(filters, echoes):
    signal = [1.0] + [0.0] * (LENGTH - 1)
    for delay, gain in echoes:
        signal[round(delay * RATE / 1000)] += gain
    for parameters in filters:
        b, a = coefficients(*parameters)
        x1 = x2 = y1 = y2 = 0.0
        for i, x in enumerate(signal):
            y = b[0] * x + b[1] * x1 + b[2] * x2 - a[1] * y1 - a[2] * y2
            x2, x1, y2, y1 = x1, x, y1, y
            signal[i] = y
    fade = LENGTH // 4
    for i in range(fade):
        signal[LENGTH - fade + i] *= 0.5 + 0.5 * math.cos(math.pi * i / fade)
    peak = max(abs(x) for x in signal)
    return [x / peak * 0.9 for x in signal]


for folder, responses in (("amp_irs", AMP), ("lofi_irs", LOFI)):
    out = Path(__file__).resolve().parents[2] / "res" / folder
    out.mkdir(exist_ok=True)
    for name, design in responses.items():
        data = b"".join(round(x * 8388607).to_bytes(3, "little", signed=True) for x in response(*design))
        header = b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, RATE, RATE * 3, 3, 24) + b"data" + struct.pack("<I", len(data))
        (out / f"{name}.wav").write_bytes(b"RIFF" + struct.pack("<I", len(header) + len(data)) + header + data)
