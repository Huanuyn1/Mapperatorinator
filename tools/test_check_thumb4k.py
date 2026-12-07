#!/usr/bin/env python3
"""check_thumb4k 的四个计划验例 + 两个补充例。

直接运行（无第三方依赖）：
    python tools/test_check_thumb4k.py
也兼容 pytest。
"""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from check_thumb4k import Chart, Note, check  # noqa: E402

KC = 4


def errors_of(notes: list[Note]):
    return [v for v in check(Chart(keycount=KC, notes=notes)) if v.severity == "error"]


def tap(column: int, t: int) -> Note:
    return Note(column=column, start=t, end=t)


def hold(column: int, t: int, end: int) -> Note:
    return Note(column=column, start=t, end=end)


def test_normal_chord_passes():
    """验例 1：普通双押通过。"""
    notes = [tap(0, 1000), tap(3, 1000), tap(1, 1500), tap(2, 1500)]
    assert errors_of(notes) == []


def test_triple_chord_alarms():
    """验例 2：三押报警。"""
    notes = [tap(0, 1000), tap(1, 1000), tap(3, 1000)]
    errs = errors_of(notes)
    assert len(errs) == 1
    assert errs[0].kind == "chord_too_wide"
    assert errs[0].time == 1000
    assert errs[0].contacts_needed == 3


def test_hold_plus_chord_alarms():
    """验例 3：一根未松长按 + 双押报警。"""
    notes = [hold(0, 1000, 2000), tap(2, 1500), tap(3, 1500)]
    errs = errors_of(notes)
    assert len(errs) == 1
    assert errs[0].kind == "hold_plus_notes"
    assert errs[0].time == 1500
    assert errs[0].active_hold_columns == [0]
    assert errs[0].contacts_needed == 3


def test_hold_tail_tap_no_false_positive():
    """验例 4：长按尾接点按按先松后按处理，不报第三指。"""
    notes = [hold(0, 1000, 2000), tap(1, 2000), tap(2, 2000)]
    assert errors_of(notes) == []


def test_same_column_during_hold_is_warning():
    """补充：同轨长按未松又出同轨键 → warning，不算硬违规。"""
    notes = [hold(0, 1000, 2000), tap(0, 1500)]
    vs = check(Chart(keycount=KC, notes=notes))
    assert [v.severity for v in vs] == ["warning"]
    assert vs[0].kind == "same_column_during_hold"


def test_three_simultaneous_holds_alarm():
    """补充：三长按同起 → 硬违规。"""
    notes = [hold(0, 1000, 2000), hold(1, 1000, 2500), hold(2, 1000, 3000)]
    errs = errors_of(notes)
    assert len(errs) == 1 and errs[0].contacts_needed == 3


def test_two_holds_then_tap_alarms():
    """补充：双长按按住期间来任何新键都要第三指。"""
    notes = [hold(0, 1000, 3000), hold(1, 1000, 3000), tap(3, 2000)]
    errs = errors_of(notes)
    assert len(errs) == 1 and errs[0].kind == "hold_plus_notes"


if __name__ == "__main__":
    tests = [(name, fn) for name, fn in sorted(globals().items())
             if name.startswith("test_")]
    failed = 0
    for name, fn in tests:
        try:
            fn()
            print(f"PASS {name}")
        except AssertionError as e:
            failed += 1
            print(f"FAIL {name}: {e}")
    print(f"\n{len(tests) - failed}/{len(tests)} 通过")
    sys.exit(1 if failed else 0)
