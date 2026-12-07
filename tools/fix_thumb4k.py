#!/usr/bin/env python3
"""双拇指修复后处理器：把 check_thumb4k 报的硬违规修掉，不改原文件。

修复原则：保留模型选的音乐落点，只动排键。
- 长按未松 + 新键导致触点超限 → 优先**截短长按**到冲突时刻（先松后按，
  与检查器同一约定），按剩余时长升序截（损失小的先截）；
- 新键本身超过两个（三押等）→ **减键到双押**，保留与前一时刻实际
  保留列移动距离最小的组合（指法连贯优先），并列取列号字典序；
- 同轨长按期间出现同轨新键（物理不可按）→ 删除该新键。

修复后一定会用 check_thumb4k 的同一套扫描验证零硬违规。

用法：
    python tools/fix_thumb4k.py in.osu out.osu [--json fix_report.json]
"""

from __future__ import annotations

import argparse
import json
import sys
from dataclasses import dataclass
from itertools import combinations
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from check_thumb4k import Chart, Note, check, parse_osu  # noqa: E402

MIN_HOLD_MS = 80  # 截断后短于此值的长按直接转成点按，短延音没有按住的意义


@dataclass
class Fix:
    time: int
    kind: str  # shorten_hold / drop_note / drop_note_same_column
    column: int
    detail: str


def _pick_pair(columns: list[int], prev_cols: list[int]) -> tuple[int, int]:
    """从三押及以上的列里选两个：与前文列的移动总距离最小。"""
    if not prev_cols:
        # 没有前文时取最外侧两轨，双拇指最自然的分工
        return min(columns), max(columns)
    best = min(
        combinations(sorted(set(columns)), 2),
        key=lambda pair: (sum(min(abs(c - p) for p in prev_cols) for c in pair), pair),
    )
    return best


def fix_chart(chart: Chart, max_fingers: int = 2) -> tuple[list[Note], list[Fix]]:
    """返回修复后的音符列表和修改记录。输入的 chart 不被修改。"""
    notes = [Note(n.column, n.start, n.end) for n in chart.notes]
    starts: dict[int, list[Note]] = {}
    for n in notes:
        starts.setdefault(n.start, []).append(n)

    fixes: list[Fix] = []
    active: list[Note] = []
    prev_cols: list[int] = []
    dropped: set[int] = set()

    for t in sorted(starts):
        active = [h for h in active if h.end > t]
        new_notes = [n for n in starts[t] if id(n) not in dropped]

        # 1. 同轨长按未松又来同轨键：物理不可按，删新键
        held_cols = {h.column for h in active}
        kept = []
        for n in new_notes:
            if n.column in held_cols:
                dropped.add(id(n))
                fixes.append(Fix(t, "drop_note_same_column", n.column,
                                 "同轨长按未松，新键物理不可按"))
            else:
                kept.append(n)
        new_notes = kept

        def contacts() -> int:
            return len(active) + len(new_notes)

        # 2. 触点超限：先截短长按（剩余时间短的先截）
        while contacts() > max_fingers and active:
            victim = min(active, key=lambda h: h.end - t)
            old_end = victim.end
            victim.end = t
            if victim.end - victim.start < MIN_HOLD_MS:
                victim.end = victim.start  # 转成点按
                detail = (f"长按 {old_end - victim.start}ms → 点按"
                          f"（截后不足 {MIN_HOLD_MS}ms）")
            else:
                detail = f"长按尾 {old_end}ms → {t}ms（提前松 {old_end - t}ms）"
            active.remove(victim)
            fixes.append(Fix(t, "shorten_hold", victim.column, detail))

        # 3. 仍超限：新键减到上限
        while contacts() > max_fingers and len(new_notes) > max_fingers:
            allowed = max_fingers - len(active)
            if allowed == 2 and len(new_notes) > 2:
                keep_cols = set(_pick_pair([n.column for n in new_notes], prev_cols))
            else:
                # 只剩 1 个名额：选与前文最近的列
                keep_cols = {min(
                    (n.column for n in new_notes),
                    key=lambda c: (min((abs(c - p) for p in prev_cols), default=0), c),
                )} if allowed == 1 else set()
            for n in new_notes:
                if n.column not in keep_cols:
                    dropped.add(id(n))
                    fixes.append(Fix(t, "drop_note", n.column,
                                     f"超过 {max_fingers} 触点，保留轨 {sorted(keep_cols)}"))
            new_notes = [n for n in new_notes if id(n) not in dropped]

        if new_notes:
            prev_cols = sorted(n.column for n in new_notes)
        active.extend(n for n in new_notes if n.is_hold)

    result = [n for n in notes if id(n) not in dropped]
    result.sort(key=lambda n: (n.start, n.column))
    return result, fixes


def write_osu(src: Path, dst: Path, chart: Chart, notes: list[Note]) -> None:
    """基于原文件文本重写 HitObjects，其余段原样保留（含 BOM、元数据）。"""
    text = src.read_text(encoding="utf-8-sig", errors="replace")
    lines = text.splitlines()
    out: list[str] = []
    in_hitobjects = False
    for line in lines:
        stripped = line.strip()
        if stripped.startswith("["):
            in_hitobjects = stripped == "[HitObjects]"
            out.append(line)
            if in_hitobjects:
                for n in notes:
                    x = int(n.column * 512 / chart.keycount + 512 / chart.keycount / 2)
                    if n.is_hold:
                        out.append(f"{x},192,{n.start},128,0,{n.end}:0:0:0:0:")
                    else:
                        out.append(f"{x},192,{n.start},1,0,0:0:0:0:")
            continue
        if in_hitobjects:
            continue  # 旧音符全部丢弃，已在段首写入新音符
        out.append(line)
    dst.write_text("\n".join(out) + "\n", encoding="utf-8")


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="双拇指修复：消除超过两个触点的排键")
    ap.add_argument("src", type=Path)
    ap.add_argument("dst", type=Path)
    ap.add_argument("--json", type=Path, help="修改记录 JSON")
    ap.add_argument("--max-fingers", type=int, default=2)
    args = ap.parse_args(argv)

    chart = parse_osu(args.src)
    before = check(chart, max_fingers=args.max_fingers)
    notes, fixes = fix_chart(chart, max_fingers=args.max_fingers)
    write_osu(args.src, args.dst, chart, notes)

    # 用同一套检查器闭环验证修复结果
    after_chart = parse_osu(args.dst)
    after = check(after_chart, max_fingers=args.max_fingers)
    errors_after = [v for v in after if v.severity == "error"]

    dropped = sum(1 for f in fixes if f.kind.startswith("drop_note"))
    shortened = sum(1 for f in fixes if f.kind == "shorten_hold")
    print(f"{args.src.name}: {len(chart.notes)} 键 → {len(notes)} 键")
    print(f"截短长按 {shortened} 处，删键 {dropped} 个，"
          f"修复前违规 {len([v for v in before if v.severity == 'error'])} → "
          f"修复后 {len(errors_after)}")
    for f in fixes[:10]:
        print(f"  {f.time/1000:7.3f}s  {f.kind:22s} 轨{f.column}  {f.detail}")
    if len(fixes) > 10:
        print(f"  … 其余 {len(fixes) - 10} 条见 --json")

    if args.json:
        args.json.write_text(json.dumps(
            {"fixes": [f.__dict__ for f in fixes],
             "errors_before": len([v for v in before if v.severity == "error"]),
             "errors_after": len(errors_after)},
            ensure_ascii=False, indent=2), encoding="utf-8")

    return 1 if errors_after else 0


if __name__ == "__main__":
    sys.exit(main())
