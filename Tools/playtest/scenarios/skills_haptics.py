# Проверка переделанной вибрации при активации скилла:
#   * вход в слот -> старт вибрации на 10 % (0.10);
#   * каждые 100 мс мощность ступенчато растёт до 50 % (0.10 -> 0.20 -> 0.30 -> 0.40 -> 0.50);
#   * при завершении заряда (0.5 с) -> резкий скачок на 100 % (1.00) и чистая остановка;
#   * ранний выход из слота до завершения заряда останавливает вибрацию без 100 % пика.

import datetime
import re

import api
import _rig

LOG_TS_RE = re.compile(
    r"\[(?P<y>\d{4})\.(?P<m>\d{2})\.(?P<d>\d{2})-"
    r"(?P<H>\d{2})\.(?P<M>\d{2})\.(?P<S>\d{2}):(?P<ms>\d{3})\]")

HAPTIC_RE = re.compile(r"PlaytestRig: haptic side=(\w+) amplitude=([0-9.]+)")


def parse_ts(line):
    m = LOG_TS_RE.search(line or "")
    if m is None:
        return None
    return datetime.datetime(
        int(m.group("y")), int(m.group("m")), int(m.group("d")),
        int(m.group("H")), int(m.group("M")), int(m.group("S")),
        int(m.group("ms")) * 1000)


def extract_right_haptics(lines):
    events = []
    for line in lines:
        m = HAPTIC_RE.search(line)
        if m is None:
            continue
        side = m.group(1).lower()
        amp = round(float(m.group(2)), 2)
        if side == "right":
            events.append((parse_ts(line), amp, line))
    return events


def distinct_levels(events):
    levels = []
    for ts, amp, _ in events:
        if not levels or abs(levels[-1][1] - amp) >= 0.01:
            levels.append((ts, amp))
    return levels


def flush_log():
    reader = getattr(api, "_read_log", None)
    if reader is not None:
        reader()


def main():
    api.log("=== skills_haptics: пошаговая вибрация заряда 10->50% и резкие 100% ===")
    api.head(0, 0, 160, 0, 0, 0)
    api.hand("R", 30, 0, 140, pitch=-10)
    api.wait(0.5)

    grabbed, detail = _rig.grab_sword("R")
    api.check("меч взят в правую руку", grabbed, detail)
    if not grabbed:
        _rig.save_json("skills_haptics", {"error": detail})
        return

    # Паркуем руку вне всех 4 задних слотов перед началом замера и зажимаем курок (предохранитель).
    api.hand("R", 30, 0, 140, pitch=-10)
    api.trigger("R", 1.0)
    api.wait(0.4)
    flush_log()

    # 1. Полный заряд в слоте RightUpper (-49.5, 49.5, 135).
    api.log("--- тест 1: полный заряд в RightUpper с зажатым курком ---")
    api.hand("R", -49.5, 49.5, 135, pitch=-10)
    lines_full = api.read_lines(1.3)

    charge_started = any("Заряд начат" in l for l in lines_full)
    charge_ready = next((l for l in lines_full if "Скилл заряжен" in l), None)
    api.check("заряд начался при входе в слот", charge_started)
    api.check("заряд дошёл до готовности", charge_ready is not None)

    events_full = extract_right_haptics(lines_full)
    levels = distinct_levels(events_full)
    amps_only = [amp for _, amp in levels]
    api.log("ступени амплитуды (правая рука): %s (всего кадров хаптики: %d)" % (amps_only, len(events_full)))

    expected = [0.10, 0.20, 0.30, 0.40, 0.50, 1.00]
    api.check("первая вибрация при попадании в слот = 10% (0.10)",
              len(amps_only) > 0 and abs(amps_only[0] - 0.10) <= 0.01,
              "получено: %s" % amps_only)
    api.check("ступени 10% -> 20% -> 30% -> 40% -> 50% -> 100% присутствуют по порядку",
              amps_only == expected,
              "ожидалось %s, получено %s" % (expected, amps_only))

    if len(levels) >= 5 and all(ts is not None for ts, _ in levels[:5]):
        step_deltas = [
            (levels[i + 1][0] - levels[i][0]).total_seconds()
            for i in range(4)
        ]
        api.log("интервалы между ступенями (сек): %s" % [round(d, 3) for d in step_deltas])
        api.check("шаги повышения мощности идут примерно каждые 100 мс (0.06..0.16 с)",
                  all(0.06 <= d <= 0.16 for d in step_deltas),
                  "дельта=%s" % [round(d, 3) for d in step_deltas])

    # После резкого 100% импульса (0.12 с) вибрация должна полностью затихнуть.
    tail_events = extract_right_haptics(api.read_lines(0.4))
    api.check("после 100% импульса готовности вибрация остановилась",
              len(tail_events) == 0,
              "лишних кадров в хвосте: %d" % len(tail_events))

    # 2. Медленно выходим из слота, чтобы отменить заряд без выпада, затем проверяем раннюю отмену.
    api.curve("R", (30, 0, 140), duration=0.5, steps=15, pitch=-10)
    api.wait(0.5)
    flush_log()

    api.log("--- тест 2: прерванный заряд (ранний выход до 0.5 с) ---")
    api.trigger("R", 1.0)
    api.hand("R", -49.5, 49.5, 135, pitch=-10)
    api.wait(0.24)
    api.hand("R", 30, 0, 140, pitch=-10)
    lines_cancel = api.read_lines(0.6)
    tail_cancel = extract_right_haptics(api.read_lines(0.35))
    api.trigger("R", 0.0)

    cancel_started = any("Заряд начат" in l for l in lines_cancel)
    cancel_aborted = any("отмена заряда" in l for l in lines_cancel)
    cancel_ready = any("Скилл заряжен" in l for l in lines_cancel)
    events_cancel = extract_right_haptics(lines_cancel)
    max_cancel_amp = max((amp for _, amp, _ in events_cancel), default=0.0)

    api.check("во втором тесте заряд начался и отменился до готовности",
              cancel_started and cancel_aborted and not cancel_ready,
              "started=%s aborted=%s ready=%s" % (cancel_started, cancel_aborted, cancel_ready))
    api.check("при отмене вибрация не доходит до 100% и реально шла до отмены",
              0.09 <= max_cancel_amp <= 0.51,
              "max_amp=%.2f кадров=%d" % (max_cancel_amp, len(events_cancel)))
    api.check("после отмены заряда вибрация полностью остановлена",
              len(tail_cancel) == 0,
              "лишних кадров после отмены: %d" % len(tail_cancel))

    _rig.save_json("skills_haptics", {
        "full_steps": amps_only,
        "full_frames": len(events_full),
        "tail_full_frames": len(tail_events),
        "cancel_max_amp": max_cancel_amp,
        "tail_cancel_frames": len(tail_cancel),
    })


_rig.run(main)
