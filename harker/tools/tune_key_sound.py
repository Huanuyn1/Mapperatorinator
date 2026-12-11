"""Tunes a key sound for the game.

    python3 tools/tune_key_sound.py SRC.wav DST.wav [--peak 0.5] [--max-ms 70]
                                 [--fade-ms 12] [--highpass 80]

What it does, in order: mixes the file to mono; cuts the silence before the
sound (a key sound that starts late is a key sound that is heard late); cuts
the tail where the sound has died away, or after --max-ms, with a short fade;
takes out rumble and DC below --highpass Hz; and brings the peak to --peak.

The game decodes the file itself (mono, at the device's rate), so the file
keeps its own sample rate. Only 16-bit PCM WAV is read.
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


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("src")
    parser.add_argument("dst")
    parser.add_argument("--peak", type=float, default=0.5, help="the level of the loudest sample")
    parser.add_argument("--max-ms", type=float, default=70.0, help="the longest the sound may be")
    parser.add_argument("--fade-ms", type=float, default=12.0, help="how long the end fades out")
    parser.add_argument("--highpass", type=float, default=80.0, help="rumble below this is removed; 0 keeps it")
    args = parser.parse_args()

    rate, x = read_mono(args.src)
    peak = max((abs(v) for v in x), default=0.0)
    if peak <= 0.0:
        raise SystemExit(f"{args.src}: silent")
    before = len(x) / rate * 1000.0

    # The onset: the first sample within 34 dB of the peak, a third of a
    # millisecond early so that the attack is whole.
    threshold = peak * 10 ** (-34.0 / 20.0)
    start = next(i for i, v in enumerate(x) if abs(v) >= threshold)
    start = max(0, start - int(rate * 0.0003))
    x = x[start:]

    # The tail: the last sample within 48 dB of the peak, two milliseconds
    # later, and never further than --max-ms.
    end = min(len(x), int(rate * args.max_ms / 1000.0))
    quiet = peak * 10 ** (-48.0 / 20.0)
    loud = [i for i, v in enumerate(x[:end]) if abs(v) >= quiet]
    if loud:
        end = min(end, loud[-1] + int(rate * 0.002))
    x = x[:end]

    # Rumble and DC: a one-pole high-pass.
    if args.highpass > 0.0:
        rc = 1.0 / (2.0 * math.pi * args.highpass)
        a = rc / (rc + 1.0 / rate)
        out = array.array("f", bytes(4 * len(x)))
        y = 0.0
        previous = 0.0
        for i, v in enumerate(x):
            y = a * (y + v - previous)
            previous = v
            out[i] = y
        x = out

    # The end fades out instead of stopping.
    fade = min(int(rate * args.fade_ms / 1000.0), len(x))
    for i in range(fade):
        x[len(x) - 1 - i] *= i / fade

    # The level.
    peak = max((abs(v) for v in x), default=0.0)
    scale = args.peak / peak * 32767.0
    pcm = array.array("h", (max(-32768, min(32767, int(round(v * scale)))) for v in x))
    write_mono(args.dst, rate, pcm)
    print(
        f"{args.dst}: {before:.0f} ms -> {len(pcm) / rate * 1000.0:.0f} ms at {rate} Hz, "
        f"onset cut {start / rate * 1000.0:.1f} ms, peak {args.peak:.2f}"
    )


main()
