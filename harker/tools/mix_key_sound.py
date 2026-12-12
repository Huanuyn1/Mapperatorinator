"""Mixes several recordings into one key sound.

    python3 tools/mix_key_sound.py OUT.wav LAYER [LAYER ...]
                                 [--peak 0.9] [--max-ms 180] [--fade-ms 30] [--drive 1.6]

Each LAYER is

    FILE | FILE:GAIN_DB | FILE:GAIN_DB:OFFSET_MS | FILE:GAIN_DB:OFFSET_MS:HIGHPASS_HZ

What it does: every layer is mixed to mono, its leading silence is cut (a
key sound that starts late is a key sound that is heard late) and its peak
is brought to 1; the layers are then added at their gains, the sum is cut
where it has died away, and a soft saturation makes it denser, so that it
sounds louder at the same peak. The result is brought to --peak.

The file is written at the rate of the first layer; the game decodes it
itself. Only 16-bit PCM WAV is read.
"""
import argparse
import array
import math
import wave


def read_mono(path):
    with wave.open(path, "rb") as w:
        rate = w.getframerate()
        channels = w.getnchannels()
        width = w.getsampwidth()
        raw = w.readframes(w.getnframes())
    if width != 2:
        raise SystemExit(f"{path}: only 16-bit PCM is read, this is {width * 8}-bit")
    samples = array.array("h")
    samples.frombytes(raw)
    if channels == 1:
        return rate, array.array("f", samples)
    return rate, array.array(
        "f", [sum(samples[i:i + channels]) / channels for i in range(0, len(samples), channels)]
    )


def write_mono(path, rate, samples):
    pcm = array.array("h", samples)
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(pcm.tobytes())


def peak_of(x):
    return max((abs(v) for v in x), default=0.0)


def trim_onset(x, rate):
    """Cuts the silence before the sound, keeping a third of a millisecond."""
    peak = peak_of(x)
    if peak <= 0.0:
        return x
    threshold = peak * 10 ** (-34.0 / 20.0)
    start = next(i for i, v in enumerate(x) if abs(v) >= threshold)
    return x[max(0, start - int(rate * 0.0003)):]


def highpass(x, rate, hz):
    """A one-pole high-pass: takes out rumble and DC below `hz`."""
    rc = 1.0 / (2.0 * math.pi * hz)
    a = rc / (rc + 1.0 / rate)
    out = array.array("f", bytes(4 * len(x)))
    y = 0.0
    previous = 0.0
    for i, v in enumerate(x):
        y = a * (y + v - previous)
        previous = v
        out[i] = y
    return out


def resample(x, from_rate, to_rate):
    if from_rate == to_rate:
        return x
    count = int(len(x) * to_rate / from_rate)
    out = array.array("f", bytes(4 * count))
    for i in range(count):
        pos = i * from_rate / to_rate
        at = int(pos)
        frac = pos - at
        a = x[at]
        b = x[at + 1] if at + 1 < len(x) else 0.0
        out[i] = a + (b - a) * frac
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("out")
    parser.add_argument("layers", nargs="+")
    parser.add_argument("--peak", type=float, default=0.9, help="the level of the loudest sample")
    parser.add_argument("--max-ms", type=float, default=180.0, help="the longest the sound may be")
    parser.add_argument("--fade-ms", type=float, default=30.0, help="how long the end fades out")
    parser.add_argument("--drive", type=float, default=1.6, help="how hard the sum is saturated; 1 is none")
    args = parser.parse_args()

    mix = None
    rate = 0
    for spec in args.layers:
        parts = spec.split(":")
        path = parts[0]
        gain_db = float(parts[1]) if len(parts) > 1 else 0.0
        offset_ms = float(parts[2]) if len(parts) > 2 else 0.0
        highpass_hz = float(parts[3]) if len(parts) > 3 else 0.0
        layer_rate, x = read_mono(path)
        if mix is None:
            rate = layer_rate
            mix = array.array("f", bytes(4 * int(args.max_ms / 1000.0 * rate) + 4))
        x = resample(x, layer_rate, rate)
        x = trim_onset(x, rate)
        if highpass_hz > 0.0:
            x = highpass(x, rate, highpass_hz)
        peak = peak_of(x)
        if peak <= 0.0:
            raise SystemExit(f"{path}: silent")
        gain = 10 ** (gain_db / 20.0) / peak
        start = int(rate * offset_ms / 1000.0)
        if start + len(x) > len(mix):
            mix.extend(bytes(4 * (start + len(x) - len(mix))))
        for i, v in enumerate(x):
            mix[start + i] += v * gain

    x = highpass(mix, rate, 60.0)
    peak = peak_of(x)
    end = min(len(x), int(rate * args.max_ms / 1000.0))
    quiet = peak * 10 ** (-50.0 / 20.0)
    loud = [i for i, v in enumerate(x[:end]) if abs(v) >= quiet]
    if loud:
        end = min(end, loud[-1] + int(rate * 0.002))
    x = x[:end]
    fade = min(int(rate * args.fade_ms / 1000.0), len(x))
    for i in range(fade):
        x[len(x) - 1 - i] *= i / fade

    # Denser at the same peak: a soft saturation of the whole sound.
    peak = peak_of(x)
    if args.drive > 1.0:
        norm = math.tanh(args.drive)
        x = array.array("f", (math.tanh(args.drive * v / peak) / norm for v in x))
        peak = peak_of(x)
    scale = args.peak / peak * 32767.0
    pcm = array.array("h", (max(-32768, min(32767, int(round(v * scale)))) for v in x))
    write_mono(args.out, rate, pcm)
    rms = math.sqrt(sum(v * v for v in pcm) / max(len(pcm), 1)) / 32767.0
    print(f"{args.out}: {len(pcm) / rate * 1000.0:.0f} ms at {rate} Hz, peak {args.peak:.2f}, rms {rms:.3f}")


main()
