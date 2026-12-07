#!/usr/bin/env python3
"""生成冒烟测试音频：已知真值的合成鼓点，不涉及任何歌曲版权。

默认 30 秒、120 BPM：每拍底鼓、反拍踩镲、2/4 拍军鼓。
真值拍点 = 500ms 整数倍（首拍在 0ms），生成的谱面可以直接对照拍点偏移。

用法：
    python tools/make_test_audio.py out.wav [--bpm 120] [--seconds 30]
"""

import argparse
import math
import random
import struct
import wave

SR = 44100


def envelope(t: float, decay: float) -> float:
    return math.exp(-t / decay)


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("out", help="输出 wav 路径")
    ap.add_argument("--bpm", type=float, default=120.0)
    ap.add_argument("--seconds", type=float, default=30.0)
    args = ap.parse_args()

    beat = 60.0 / args.bpm
    n_samples = int(args.seconds * SR)
    samples = [0.0] * n_samples
    rng = random.Random(42)

    def add(start_s: float, dur_s: float, fn) -> None:
        start = int(start_s * SR)
        for i in range(int(dur_s * SR)):
            if start + i < n_samples:
                samples[start + i] += fn(i / SR)

    n_beats = int(args.seconds / beat)
    for b in range(n_beats):
        t0 = b * beat
        # 底鼓：每拍，60Hz 衰减正弦
        add(t0, 0.15, lambda t: 0.9 * envelope(t, 0.04) * math.sin(2 * math.pi * 60 * t))
        # 军鼓：2、4 拍，噪声 + 200Hz
        if b % 4 in (1, 3):
            add(t0, 0.12, lambda t: 0.5 * envelope(t, 0.03)
                * (rng.uniform(-1, 1) + 0.5 * math.sin(2 * math.pi * 200 * t)))
        # 踩镲：反拍，高频噪声短促
        add(t0 + beat / 2, 0.05,
            lambda t: 0.25 * envelope(t, 0.008) * rng.uniform(-1, 1))

    # 归一化 + 16bit PCM 立体声
    peak = max(abs(s) for s in samples) or 1.0
    pcm = b"".join(
        struct.pack("<hh", int(32000 * s / peak), int(32000 * s / peak))
        for s in samples
    )
    with wave.open(args.out, "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(pcm)
    print(f"已生成 {args.out}: {args.seconds}s, {args.bpm} BPM, "
          f"首拍 0ms, 拍长 {beat * 1000:.0f}ms")


if __name__ == "__main__":
    main()
