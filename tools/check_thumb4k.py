#!/usr/bin/env python3
"""双拇指 4K 谱面冲突检查器。

读 .osu（mania），按「任何时刻占用的触点不超过 2 个」检查谱面，
列出违规位置和可回听的时间点。只报告，不修改原谱。

触点模型（与实验计划一致）：
- 点按：在按下瞬间占 1 个触点；
- 长按：从按下到松开占 1 个触点；
- 同一时刻「长按结束」先于「新键按下」处理——长按尾接点按不算第三指；
- 同一时刻需要 3 个及以上触点（三押、未松长按+双押、三长按）即违规。

另报一类物理上打不了的谱：同轨长按未松时同轨又来新键（同一根手指
没法在按住的同时再按一次），级别为 warning，不计入硬违规。

用法：
    python tools/check_thumb4k.py chart.osu [--json report.json] [--max-report 50]

退出码：0 无硬违规；1 有硬违规；2 文件解析失败。
"""

from __future__ import annotations

import argparse
import json
import sys
from dataclasses import dataclass, field
from pathlib import Path

HOLD_FLAG = 128  # .osu HitObject type 的第 7 位：mania 长按
CIRCLE_FLAG = 1


@dataclass
class Note:
    column: int
    start: int  # ms
    end: int  # ms；点按等于 start

    @property
    def is_hold(self) -> bool:
        return self.end > self.start


@dataclass
class Violation:
    time: int  # ms
    kind: str  # chord_too_wide / hold_plus_notes / same_column_during_hold
    columns: list[int]  # 该时刻新按下的轨
    active_hold_columns: list[int]  # 该时刻仍按住的长高轨
    contacts_needed: int
    severity: str = "error"  # error=硬违规（超过两个触点），warning=物理别扭

    def fmt_time(self) -> str:
        m, s = divmod(self.time / 1000, 60)
        return f"{int(m):02d}:{s:06.3f}"


@dataclass
class Chart:
    keycount: int
    notes: list[Note]
    title: str = ""
    version: str = ""


def parse_osu(path: Path) -> Chart:
    """最小 .osu 解析：只取 CircleSize 和 HitObjects，够检查用。"""
    text = path.read_text(encoding="utf-8-sig", errors="replace")
    section = ""
    keycount = None
    notes: list[Note] = []
    title = version = ""

    for raw in text.splitlines():
        line = raw.strip()
        if not line or line.startswith("//"):
            continue
        if line.startswith("["):
            section = line.strip("[]")
            continue
        if section == "Difficulty" and line.startswith("CircleSize:"):
            keycount = int(float(line.split(":", 1)[1]))
        elif section == "Metadata":
            if line.startswith("Title:"):
                title = line.split(":", 1)[1].strip()
            elif line.startswith("Version:"):
                version = line.split(":", 1)[1].strip()
        elif section == "HitObjects":
            parts = line.split(",")
            if len(parts) < 4:
                continue
            x, time_ms, type_flags = int(parts[0]), int(parts[2]), int(parts[3])
            is_hold = bool(type_flags & HOLD_FLAG)
            is_circle = bool(type_flags & CIRCLE_FLAG)
            if not (is_hold or is_circle):
                continue  # slider/spinner 不属于 mania，跳过
            end = time_ms
            if is_hold and len(parts) >= 6:
                try:
                    end = int(parts[5].split(":")[0])
                except (ValueError, IndexError):
                    end = time_ms
            if keycount is None:
                raise ValueError("缺少 CircleSize（[Difficulty] 段），无法确定键数")
            column = min(max(x * keycount // 512, 0), keycount - 1)
            notes.append(Note(column=column, start=time_ms, end=max(end, time_ms)))

    if keycount is None:
        raise ValueError("缺少 CircleSize（[Difficulty] 段），无法确定键数")
    notes.sort(key=lambda n: (n.start, n.column))
    return Chart(keycount=keycount, notes=notes, title=title, version=version)


def check(chart: Chart, max_fingers: int = 2) -> list[Violation]:
    """按时间扫描，返回全部违规。同一时刻先松后按。"""
    # 聚合成 时刻 -> 该时刻开始的音符
    starts: dict[int, list[Note]] = {}
    for n in chart.notes:
        starts.setdefault(n.start, []).append(n)

    violations: list[Violation] = []
    active: list[Note] = []  # 未松的长按

    for t in sorted(starts):
        # 1. 先松开所有在 t 或之前结束的长按（长按尾接点按 = 先松后按）
        active = [h for h in active if h.end > t]

        new_notes = starts[t]
        new_columns = [n.column for n in new_notes]
        contacts = len(active) + len(new_notes)

        # 2. 同轨长按未松又出同轨新键：物理上打不了（warning）
        for n in new_notes:
            if n.column in {h.column for h in active}:
                violations.append(Violation(
                    time=t, kind="same_column_during_hold",
                    columns=[n.column],
                    active_hold_columns=sorted(h.column for h in active),
                    contacts_needed=contacts, severity="warning",
                ))

        # 3. 触点总数超过手指上限：硬违规
        if contacts > max_fingers:
            kind = "chord_too_wide" if not active else "hold_plus_notes"
            violations.append(Violation(
                time=t, kind=kind,
                columns=sorted(new_columns),
                active_hold_columns=sorted(h.column for h in active),
                contacts_needed=contacts,
            ))

        # 4. 该时刻起按下的长按进入按住状态
        active.extend(n for n in new_notes if n.is_hold)

    return violations


def summarize(chart: Chart, violations: list[Violation]) -> dict:
    errors = [v for v in violations if v.severity == "error"]
    warnings = [v for v in violations if v.severity == "warning"]
    return {
        "title": chart.title,
        "version": chart.version,
        "keycount": chart.keycount,
        "note_count": len(chart.notes),
        "hold_count": sum(1 for n in chart.notes if n.is_hold),
        "error_count": len(errors),
        "warning_count": len(warnings),
        "violations": [
            {
                "time_ms": v.time,
                "time": v.fmt_time(),
                "kind": v.kind,
                "severity": v.severity,
                "columns": v.columns,
                "active_hold_columns": v.active_hold_columns,
                "contacts_needed": v.contacts_needed,
            }
            for v in violations
        ],
    }


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="双拇指 4K 谱面冲突检查")
    ap.add_argument("osu", type=Path, help=".osu 谱面文件")
    ap.add_argument("--json", type=Path, help="把报告写成 JSON")
    ap.add_argument("--max-report", type=int, default=50,
                    help="终端最多打印多少条违规（默认 50）")
    ap.add_argument("--max-fingers", type=int, default=2,
                    help="可用触点数上限（默认 2，双拇指）")
    args = ap.parse_args(argv)

    try:
        chart = parse_osu(args.osu)
    except (ValueError, OSError) as e:
        print(f"解析失败: {e}", file=sys.stderr)
        return 2

    violations = check(chart, max_fingers=args.max_fingers)
    report = summarize(chart, violations)

    errors = report["error_count"]
    warnings = report["warning_count"]
    print(f"{args.osu.name}  [{report['title']} / {report['version']}]  "
          f"{report['keycount']}K  {report['note_count']} 键 "
          f"({report['hold_count']} 长按)")
    if not violations:
        print(f"OK：两个触点以内可以打完。")
    else:
        print(f"硬违规 {errors} 处，警告 {warnings} 处：")
        shown = 0
        for v in violations:
            if shown >= args.max_report:
                print(f"  … 其余 {len(violations) - shown} 条见 --json 输出")
                break
            tag = "ERROR" if v.severity == "error" else "warn "
            holds = f" 按住轨{tuple(v.active_hold_columns)}" if v.active_hold_columns else ""
            print(f"  [{tag}] {v.fmt_time()}  按下轨{tuple(v.columns)}{holds} "
                  f"需 {v.contacts_needed} 触点 ({v.kind})")
            shown += 1

    if args.json:
        args.json.write_text(json.dumps(report, ensure_ascii=False, indent=2),
                             encoding="utf-8")
        print(f"报告已写入 {args.json}")

    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
