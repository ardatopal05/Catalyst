"""Kristal Vadisi'nin sesleri: efektler ve döngüsel müzik (sentezlenir; 22.05 kHz mono 16 bit WAV)."""
import math
import os
import wave

import numpy as np
from scipy import signal

SR = 22050


def write_wav(path, samples, peak=0.89):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    samples = np.asarray(samples, dtype=np.float64)
    m = np.max(np.abs(samples))
    if m > 0:
        samples = samples / m * peak
    data = (np.clip(samples, -1, 1) * 32767).astype("<i2")
    with wave.open(path, "wb") as f:
        f.setnchannels(1)
        f.setsampwidth(2)
        f.setframerate(SR)
        f.writeframes(data.tobytes())


def t_axis(seconds):
    return np.arange(int(seconds * SR)) / SR


def osc(freq, shape="sine"):
    """freq: Hz dizisi (zamana göre değişebilir)."""
    phase = 2 * np.pi * np.cumsum(freq) / SR
    if shape == "sine":
        return np.sin(phase)
    if shape == "triangle":
        return 2 / np.pi * np.arcsin(np.sin(phase))
    if shape == "square":
        return np.tanh(np.sin(phase) * 4.0)
    if shape == "saw":
        return 2 * ((phase / (2 * np.pi)) % 1.0) - 1
    raise ValueError(shape)


def env(n, attack, decay, sustain=0.0, release=0.0, hold=0.0):
    """Saniye cinsinden ADSR; n örnek uzunluğunda."""
    out = np.zeros(n)
    a, h, d, r = (int(x * SR) for x in (attack, hold, decay, release))
    i = 0
    seg = min(a, n)
    out[:seg] = np.linspace(0, 1, a, endpoint=False)[:seg] if a else 1.0
    i = seg
    seg = min(h, n - i)
    out[i:i + seg] = 1.0
    i += seg
    seg = min(d, n - i)
    if seg > 0:
        out[i:i + seg] = sustain + (1 - sustain) * np.exp(-5.0 * np.arange(seg) / max(d, 1))
    i += seg
    rest = n - i
    if rest > 0:
        if r > 0:
            out[i:] = sustain * np.exp(-5.0 * np.arange(rest) / r)
        else:
            out[i:] = sustain
    return out


def midi(note):
    return 440.0 * 2 ** ((note - 69) / 12.0)


def bell(freq, seconds, brightness=0.4, decay=4.0):
    t = t_axis(seconds)
    e = np.exp(-decay * t) * (1 - np.exp(-t * 900))
    return (np.sin(2 * np.pi * freq * t) + brightness * np.sin(2 * np.pi * freq * 2.76 * t) * np.exp(-decay * 2 * t)
            + 0.2 * brightness * np.sin(2 * np.pi * freq * 5.4 * t) * np.exp(-decay * 4 * t)) * e


def pluck(freq, seconds, damping=0.996, brightness=0.5, seed=0):
    """Karplus-Strong telli çalgı sesi."""
    n = int(seconds * SR)
    period = max(int(SR / freq), 2)
    rng = np.random.default_rng(seed)
    buf = rng.uniform(-1, 1, period)
    buf = signal.lfilter([brightness, 1 - brightness], [1], buf)
    out = np.zeros(n)
    for i in range(n):
        out[i] = buf[i % period]
        buf[i % period] = damping * 0.5 * (buf[i % period] + buf[(i + 1) % period])
    return out * (1 - np.exp(-np.arange(n) / (SR * 0.002)))


def noise(seconds, seed=0):
    return np.random.default_rng(seed).uniform(-1, 1, int(seconds * SR))


def band(x, low, high, order=2):
    nyq = SR / 2
    b, a = signal.butter(order, [max(low / nyq, 1e-4), min(high / nyq, 0.999)], "band")
    return signal.lfilter(b, a, x)


def lowpass(x, cutoff, order=2):
    b, a = signal.butter(order, min(cutoff / (SR / 2), 0.999), "low")
    return signal.lfilter(b, a, x)


def highpass(x, cutoff, order=2):
    b, a = signal.butter(order, min(cutoff / (SR / 2), 0.999), "high")
    return signal.lfilter(b, a, x)


def place(target, sound, at_seconds, gain=1.0, wrap=False):
    start = int(at_seconds * SR)
    n = len(sound)
    if wrap:
        idx = (np.arange(n) + start) % len(target)
        np.add.at(target, idx, sound * gain)
    else:
        end = min(start + n, len(target))
        target[start:end] += sound[:end - start] * gain


def reverb_ir(seconds=1.4, seed=5):
    t = t_axis(seconds)
    ir = np.random.default_rng(seed).standard_normal(len(t)) * np.exp(-t * 4.2)
    ir = lowpass(ir, 5000)
    ir[0] = 0
    return ir / np.sqrt(np.sum(ir ** 2))


def add_reverb(x, amount=0.18, circular=False, seconds=1.2):
    ir = reverb_ir(seconds)
    if circular:
        n = len(x)
        padded = np.zeros(n)
        padded[:min(len(ir), n)] = ir[:n]
        wet = np.real(np.fft.ifft(np.fft.fft(x) * np.fft.fft(padded)))
        return x + amount * wet
    wet = signal.fftconvolve(x, ir)[:len(x) + len(ir)]
    out = np.zeros(len(wet))
    out[:len(x)] += x
    return out + amount * wet


def fade_tail(x, seconds=0.03):
    n = min(int(seconds * SR), len(x))
    x = x.copy()
    x[-n:] *= np.linspace(1, 0, n)
    return x


# --- Efektler ---

def sfx_crystal():
    out = np.zeros(int(0.9 * SR))
    for i, note in enumerate([88, 95, 100]):   # E6 B6 E7
        place(out, bell(midi(note), 0.6, 0.35, 6.0), i * 0.055, 0.8 - i * 0.12)
    sparkle = highpass(noise(0.25, 3), 6000) * np.exp(-t_axis(0.25) * 18)
    place(out, sparkle, 0.0, 0.25)
    return fade_tail(add_reverb(out, 0.12)[:int(0.9 * SR)])


def sfx_jump():
    t = t_axis(0.18)
    f = 260 * (620 / 260) ** (t / 0.18)
    tone = osc(f, "triangle") * env(len(t), 0.004, 0.16)
    whoosh = band(noise(0.18, 4), 800, 3000) * env(len(t), 0.02, 0.12) * 0.3
    return fade_tail(tone * 0.7 + whoosh)


def sfx_land():
    t = t_axis(0.14)
    f = 110 * (55 / 110) ** (t / 0.14)
    thump = osc(f) * env(len(t), 0.002, 0.1)
    dust = lowpass(noise(0.14, 5), 900) * env(len(t), 0.002, 0.07) * 0.8
    return fade_tail(thump + dust)


def sfx_bounce():
    t = t_axis(0.55)
    base = 150 * (520 / 150) ** np.clip(t / 0.3, 0, 1)
    wobble = 1 + 0.12 * np.sin(2 * np.pi * 16 * t) * np.exp(-t * 6)
    tone = osc(base * wobble) + 0.3 * osc(base * wobble * 2)
    return fade_tail(tone * env(len(t), 0.005, 0.5, 0.0) * 0.8)


def sfx_hurt():
    t = t_axis(0.38)
    f = 420 * (140 / 420) ** (t / 0.38)
    tone = osc(f, "square") * 0.5 + osc(f * 1.5, "saw") * 0.15
    tone = lowpass(tone, 2500)
    grit = band(noise(0.38, 6), 300, 1500) * 0.25
    return fade_tail((tone + grit) * env(len(t), 0.003, 0.34))


def sfx_fall():
    t = t_axis(0.8)
    out = np.zeros(len(t))
    n = noise(0.8, 7)
    # merkezi inen bant geçiren gürültü (parça parça)
    chunk = int(0.04 * SR)
    for i in range(0, len(t), chunk):
        center = 1600 * (280 / 1600) ** (i / len(t))
        out[i:i + chunk] = band(n[max(i - 400, 0):i + chunk], center * 0.6, center * 1.6)[-len(out[i:i + chunk]):]
    tone = osc(700 * (200 / 700) ** (t / 0.8), "sine") * 0.25
    return fade_tail((out + tone) * env(len(t), 0.03, 0.75, 0.0))


def sfx_checkpoint():
    out = np.zeros(int(1.2 * SR))
    for i, note in enumerate([72, 76, 79, 84]):
        place(out, pluck(midi(note), 0.7, 0.995, 0.6, seed=i), i * 0.085, 0.7)
        place(out, bell(midi(note + 12), 0.5, 0.2, 7.0), i * 0.085, 0.18)
    return fade_tail(add_reverb(out, 0.15)[:len(out)])


def sfx_hover():
    t = t_axis(0.05)
    return fade_tail(osc(np.full(len(t), 1650.0)) * env(len(t), 0.002, 0.04) * 0.5)


def sfx_click():
    t = t_axis(0.09)
    f = 950 * (420 / 950) ** (t / 0.09)
    pop = osc(f) * env(len(t), 0.001, 0.08)
    click = highpass(noise(0.09, 9), 3000) * env(len(t), 0.0005, 0.01) * 0.4
    return fade_tail(pop + click)


def sfx_win():
    out = np.zeros(int(2.4 * SR))
    for i, note in enumerate([67, 72, 76, 79]):
        place(out, pluck(midi(note), 0.5, 0.994, 0.6, seed=10 + i), i * 0.09, 0.6)
    for note in [72, 76, 79, 84]:
        place(out, pluck(midi(note), 1.8, 0.9975, 0.55, seed=note), 0.42, 0.45)
        place(out, bell(midi(note + 12), 1.4, 0.25, 3.0), 0.42, 0.15)
    sparkle = highpass(noise(1.0, 11), 5500) * np.exp(-t_axis(1.0) * 5) * 0.12
    place(out, sparkle, 0.42)
    return fade_tail(add_reverb(out, 0.18)[:len(out)], 0.2)


def sfx_lose():
    out = np.zeros(int(1.8 * SR))
    for i, (note, length) in enumerate([(67, 0.32), (66, 0.32), (65, 0.32), (64, 0.9)]):
        t = t_axis(length)
        f = midi(note) * (1 + 0.012 * np.sin(2 * np.pi * 5.5 * t) * (t > 0.15))
        tone = osc(f, "triangle") * 0.6 + osc(f * 2, "sine") * 0.15
        place(out, tone * env(len(t), 0.01, length, 0.0), i * 0.3, 0.7)
    return fade_tail(add_reverb(out, 0.15)[:len(out)], 0.2)


def sfx_star():
    out = np.zeros(int(0.8 * SR))
    place(out, bell(midi(93), 0.7, 0.4, 5.0), 0.0, 0.8)
    place(out, bell(midi(100), 0.5, 0.3, 7.0), 0.04, 0.35)
    sparkle = highpass(noise(0.3, 12), 6500) * np.exp(-t_axis(0.3) * 14) * 0.3
    place(out, sparkle, 0.0)
    return fade_tail(add_reverb(out, 0.12)[:len(out)])


def sfx_tick():
    t = t_axis(0.06)
    wood = (osc(np.full(len(t), 1250.0)) + 0.5 * osc(np.full(len(t), 2600.0))) * env(len(t), 0.0008, 0.035)
    return fade_tail(wood + highpass(noise(0.06, 13), 2500) * env(len(t), 0.0005, 0.008) * 0.3)


def wind_loop(seconds=8.0):
    n = int(seconds * SR)
    rng = np.random.default_rng(21)
    spectrum = np.fft.rfft(rng.standard_normal(n))
    freqs = np.fft.rfftfreq(n, 1 / SR)
    shape = np.exp(-((np.log(np.maximum(freqs, 1) / 380.0)) ** 2) / 0.6)
    x = np.fft.irfft(spectrum * shape, n)            # periyodik: döngü dikişsiz
    t = np.arange(n) / SR
    gust = 0.55 + 0.3 * np.sin(2 * np.pi * t / seconds) + 0.15 * np.sin(2 * np.pi * 3 * t / seconds + 1.0)
    return x * gust


# --- Müzik: 8 ölçü, 116 BPM, Do majör; döngü dikişsiz (yankı dairesel) ---

def music_loop():
    bpm = 116
    beat = 60.0 / bpm
    bars = 8
    total = bars * 4 * beat
    out = np.zeros(int(round(total * SR)))
    chords = [(48, [60, 64, 67]), (45, [57, 60, 64]), (41, [57, 60, 65]), (43, [55, 59, 62]),
              (48, [60, 64, 67]), (45, [57, 60, 64]), (41, [57, 60, 65]), (48, [55, 60, 64])]
    melody = [
        (0, 1, 76), (1, 0.5, 79), (1.5, 0.5, 81), (2, 1, 79), (3, 1, 76),
        (4, 0.5, 72), (4.5, 0.5, 74), (5, 1, 76), (6, 1.5, 69),
        (8, 1, 72), (9, 0.5, 69), (9.5, 0.5, 72), (10, 1, 74), (11, 1, 72),
        (12, 1, 74), (13, 1, 79), (14, 0.5, 74), (14.5, 0.5, 76), (15, 1, 74),
        (16, 1, 76), (17, 0.5, 79), (17.5, 0.5, 81), (18, 1, 84), (19, 1, 81),
        (20, 0.5, 79), (20.5, 0.5, 81), (21, 1, 79), (22, 1, 76), (23, 1, 72),
        (24, 0.5, 69), (24.5, 0.5, 72), (25, 1, 74), (26, 0.5, 74), (26.5, 0.5, 76), (27, 1, 79),
        (28, 1.5, 76), (29.5, 0.5, 74), (30, 2, 72),
    ]
    for i, (start, length, note) in enumerate(melody):
        seconds = max(length * beat + 0.35, 0.5)
        tone = pluck(midi(note), seconds, 0.9965, 0.55, seed=100 + i) * 0.55
        tone += bell(midi(note + 12), seconds, 0.15, 5.5) * 0.12
        place(out, tone * env(len(tone), 0.002, seconds, 0.0, hold=length * beat * 0.6), start * beat, 1.0, wrap=True)
    # 7. ölçünün ikinci yarısında G akoru
    for bar, (root, triad) in enumerate(chords):
        bar_start = bar * 4 * beat
        roots = [(0, root), (2, root + 7)] if bar != 6 else [(0, root), (2, 43)]
        for k, (b_, r) in enumerate(roots + [(3.5, root)]):
            seconds = beat * (1.4 if b_ != 3.5 else 0.45)
            t = t_axis(seconds)
            f = midi(r)
            bass = (osc(np.full(len(t), f)) + 0.25 * osc(np.full(len(t), f * 2), "triangle")) * env(len(t), 0.006, seconds, 0.0)
            place(out, bass * 0.5, bar_start + b_ * beat, wrap=True)
        current = triad if bar != 6 else triad
        for b_ in (1, 3) if bar != 6 else (1,):
            for note in current:
                place(out, bell(midi(note), beat * 0.9, 0.3, 7.0) * 0.12, bar_start + b_ * beat + 0.01, wrap=True)
        if bar == 6:
            for note in [55, 59, 62]:
                place(out, bell(midi(note), beat * 0.9, 0.3, 7.0) * 0.12, bar_start + 3 * beat + 0.01, wrap=True)
        # davul
        for b_ in (0, 2):
            t = t_axis(0.16)
            kick = osc(120 * (45 / 120) ** (t / 0.16)) * env(len(t), 0.001, 0.14)
            place(out, kick * 0.55, bar_start + b_ * beat, wrap=True)
        for b_ in (1, 3):
            snare = band(noise(0.15, 30 + bar * 4 + b_), 900, 4500) * env(int(0.15 * SR), 0.001, 0.1) * 0.22
            place(out, snare, bar_start + b_ * beat, wrap=True)
        for k in range(8):
            shaker = highpass(noise(0.05, 50 + bar * 8 + k), 6000) * env(int(0.05 * SR), 0.004, 0.035) * (0.09 if k % 2 else 0.05)
            place(out, shaker, bar_start + k * beat / 2, wrap=True)
    out = add_reverb(out, 0.22, circular=True)
    return np.tanh(out / np.max(np.abs(out)) * 1.2)


def generate(sounds_dir, music_dir):
    effects = {
        "Kristal.wav": sfx_crystal(), "Zipla.wav": sfx_jump(), "Konma.wav": sfx_land(), "Sicrama.wav": sfx_bounce(),
        "Hasar.wav": sfx_hurt(), "Dusme.wav": sfx_fall(), "KontrolNoktasi.wav": sfx_checkpoint(),
        "ButonUstu.wav": sfx_hover(), "ButonTik.wav": sfx_click(), "Kazandin.wav": sfx_win(), "Kaybettin.wav": sfx_lose(),
        "Yildiz.wav": sfx_star(), "Tik.wav": sfx_tick(),
    }
    for name, samples in effects.items():
        write_wav(os.path.join(sounds_dir, name), samples)
    write_wav(os.path.join(sounds_dir, "Ruzgar.wav"), wind_loop(), peak=0.6)
    write_wav(os.path.join(music_dir, "Muzik.wav"), music_loop(), peak=0.8)
