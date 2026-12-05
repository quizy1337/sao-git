# Copyright quizy. Сценарий: скилл-выпад (10 м) и LOD1 на 35 м.
#
# Что доказывает:
#   * заряд в слоте (RightShoulder) доходит до «Скилл заряжен»;
#   * быстрый выход из слота запускает выпад, персонаж реально пролетает
#     ~1000 см (было 500 — quizy просил «в 2 раза»), и это НЕ телепорт:
#     время полёта >= ожидаемого при 4800 см/с (1000/4800 = 0.208 с);
#   * LOD1 включается на 35 м: `[SaoLod.Status] expectedDistanceM` ~35 м
#     (r.StaticMeshLODDistanceScale = 20/35 = 0.5714).
#
# Команды/строки: `[SaoCombat.Equip] hand=Right grabbed=1`, `Заряд начат`,
# `Скилл заряжен`, `ВЫПАД: ... см за ... с (... см/с)`, `[SaoLod.Status] ...`.
#
# Запуск:
#   cd Tools\playtest
#   .\run_script.ps1 -Script scenarios\skills_lunge.py -TimeoutSec 600

import datetime
import re
import time

import api
import _rig

LOG_TS_RE = re.compile(
    r"\[(?P<y>\d{4})\.(?P<m>\d{2})\.(?P<d>\d{2})-"
    r"(?P<H>\d{2})\.(?P<M>\d{2})\.(?P<S>\d{2}):(?P<ms>\d{3})\]")

LUNGE_RE = re.compile(
    r"ВЫПАД: (?P<distance>[\d.]+) см за (?P<duration>[\d.]+) с "
    r"\((?P<speed>[\d.]+) см/с\), хитбокс x(?P<hitbox>[\d.]+)")

LOD_RE = re.compile(
    r"\[SaoLod\.Status\] r\.StaticMeshLODDistanceScale=(?P<scale>[\d.]+) "
    r"baselineDistanceM=(?P<baseline>[\d.]+) expectedDistanceM=(?P<expected>[\d.]+)")

# Ожидания из ТЗ quizy 2026-11-18 и Config/DefaultGame.ini ([SaoVR.Skills]).
EXPECTED_DISTANCE_CM = 1000.0
EXPECTED_SPEED_CM_S = 4800.0
MIN_FLIGHT_SECONDS = 0.8 * EXPECTED_DISTANCE_CM / EXPECTED_SPEED_CM_S  # 0.167 с
LOD1_DISTANCE_M = 35.0


def strafe_right(min_cm=250.0):
    """
    Уйти вправо от взгляда, чтобы 10-метровый выпад не упёрся в стол с мечом.

    Стол лежит в (RestSwordX/RestSwordY) = 7435/7820 — это ~1.8 м прямо перед
    стартом, и именно в него упирался прошлый прогон (измерено 105 см вместо 1000).
    """
    start = api.player_location()
    moved = 0.0
    for _ in range(8):
        api.stick("L", x=1.0)
        api.wait(0.25)
        api.stick("L", x=0.0)
        api.wait(0.1)
        moved = _rig.horizontal_distance_cm(start, api.player_location())
        if moved >= min_cm:
            break
    api.log("стрейф вправо перед выпадом: %.0f см" % moved)
    return moved


def _parse_log_time(line):
    m = LOG_TS_RE.search(line or "")
    if m is None:
        return None
    return datetime.datetime(
        int(m.group("y")), int(m.group("m")), int(m.group("d")),
        int(m.group("H")), int(m.group("M")), int(m.group("S")),
        int(m.group("ms")) * 1000)


def _measure_charge_seconds(started, armed, t_start, t_end):
    ts_start = _parse_log_time(started)
    ts_end = _parse_log_time(armed)
    if ts_start is not None and ts_end is not None:
        return (ts_end - ts_start).total_seconds()
    if t_start is not None and t_end is not None:
        return t_end - t_start
    return None


def _wait_charge_and_ready(ready_pattern, timeout=2.5):
    """
    Ждать пару `Заряд начат` -> `ready_pattern` без потери второй строки,
    если обе попали в один кусок _read_log().
    """
    rx_start = re.compile(r"Заряд начат")
    rx_ready = re.compile(ready_pattern)
    reader = getattr(api, "_read_log", None)
    if reader is None:
        started = api.wait_for(rx_start.pattern, timeout)
        t_start = time.time()
        if started is None:
            return None, None, None
        armed = api.wait_for(rx_ready.pattern, timeout)
        t_end = time.time()
        return started, armed, _measure_charge_seconds(started, armed, t_start, t_end)

    started = None
    armed = None
    t_start = None
    deadline = time.time() + float(timeout)
    while time.time() < deadline:
        for line in reader():
            if started is None and rx_start.search(line):
                started = line
                t_start = time.time()
            elif started is not None and rx_ready.search(line):
                armed = line
                t_end = time.time()
                return started, armed, _measure_charge_seconds(started, armed, t_start, t_end)
        time.sleep(0.03)
    return started, armed, None


def charge_and_lunge():
    """Предохранитель курком, заряд в правом слоте RightUpper (-49.5, 49.5, 135) и выпад."""
    strafed = strafe_right()
    api.check("перед выпадом есть свободная дистанция (стрейф вправо от стола)",
              strafed >= 200.0, "сместились на %.0f см вправо" % strafed)

    api.log("--- проверка предохранителя: вход в RightUpper без курка ---")
    api.trigger("R", 0.0)
    api.hand("R", 30, 0, 140, pitch=-10)
    api.wait(0.25)
    reader = getattr(api, "_read_log", None)
    if reader is not None:
        reader()

    api.hand("R", -49.5, 49.5, 135, pitch=-10)
    no_trigger_lines = api.read_lines(0.45)
    no_charge = not any("Заряд начат" in ln for ln in no_trigger_lines)
    api.check("без зажатого курка заряд в слоте НЕ начинается", no_charge,
              str([ln for ln in no_trigger_lines if "Заряд" in ln or "trigger" in ln]))

    api.log("--- дожим курка внутри слота RightUpper -> заряд Выпада ---")
    api.trigger("R", 1.0)
    started, armed, charge_elapsed = _wait_charge_and_ready(r"Скилл заряжен", 2.5)
    api.check("заряд начался при дожиме курка в слоте", started is not None,
              started or "нет `Заряд начат` в RightUpper (-49.5,49.5,135)")
    if started is None:
        api.trigger("R", 0.0)
        return None

    api.check("заряд дошёл до готовности", armed is not None,
              armed or "нет `Скилл заряжен` за 2.5 с (ChargeDuration=0.5)")
    if armed is None:
        api.trigger("R", 0.0)
        return None

    api.check("время заряда ~0.5 с (ChargeDuration=0.5)",
              charge_elapsed is not None and 0.25 <= charge_elapsed <= 1.1,
              "%.3f с (ожидание 0.25..1.10 с)" % charge_elapsed if charge_elapsed is not None else "не измерено")

    # Быстрый выход из слота с зажатым курком: рукой вперёд.
    start = api.player_location()
    api.hand("R", 15, 25, 125, pitch=-40)
    t_start = time.time()

    # Полёт длится 0.208 с — меряем позиции каждым кадром, а не «до/после».
    samples = []
    deadline = t_start + 1.2
    while time.time() < deadline:
        samples.append((time.time(), api.player_location()))
        api.wait(0.01)

    line, match = _rig.wait_match(LUNGE_RE.pattern, 2.5)
    api.check("выпад запустился (строка ВЫПАД)", match is not None,
              line or "нет `ВЫПАД: ... см за ... с (... см/с)` — быстрый выход не сработал"
              " или крестовый удар перехватил взмах (заряд был в Overhead?)")
    if match is None:
        return None

    log_distance = float(match.group("distance"))
    log_duration = float(match.group("duration"))
    log_speed = float(match.group("speed"))
    api.check("выпад по логу = 10 м (было 5)", abs(log_distance - EXPECTED_DISTANCE_CM) <= 100.0,
              "%.0f см" % log_distance)
    api.check("скорость выпада 4800 см/с (−20%% от 6000)",
              abs(log_speed - EXPECTED_SPEED_CM_S) <= 300.0,
              "%.0f см/с" % log_speed)
    api.check("время выпада по логу = дистанция/скорость",
              abs(log_duration - log_distance / max(log_speed, 1.0)) <= 0.03,
              "%.3f с при %.0f см и %.0f см/с" % (log_duration, log_distance, log_speed))

    # Реальный полёт: первая и последняя точка, где персонаж сдвинулся.
    end = samples[-1][1]
    moved = _rig.horizontal_distance_cm(start, end)
    api.check("персонаж реально пролетел ~10 м", 800.0 <= moved <= 1200.0,
              "%.0f см от старта" % moved)

    moved_points = [(t, loc) for t, loc in samples
                    if _rig.horizontal_distance_cm(start, loc) > 5.0]
    measured = 0.0
    if len(moved_points) >= 2:
        measured = moved_points[-1][0] - moved_points[0][0]
    api.check("полёт не телепорт: время >= 80%% ожидаемого (%.3f с)" % MIN_FLIGHT_SECONDS,
              measured >= MIN_FLIGHT_SECONDS,
              "измерено %.3f с по %d кадрам" % (measured, len(moved_points)))

    api.shot("lunge_after")
    return {
        "charge_seconds": charge_elapsed,
        "log_distance": log_distance, "log_duration": log_duration,
        "log_speed": log_speed, "moved": moved, "measured_seconds": measured,
    }


def check_lod():
    api.log("--- LOD1 на 35 м ---")
    api.exec_command("SaoLod.Status")
    line, match = _rig.wait_match(LOD_RE.pattern, 2.0)
    api.check("SaoLod.Status читается", match is not None,
              line or "нет `[SaoLod.Status] r.StaticMeshLODDistanceScale=... expectedDistanceM=...`")
    if match is None:
        return None

    scale = float(match.group("scale"))
    expected = float(match.group("expected"))
    api.check("LOD1 включается на 35 м", abs(expected - LOD1_DISTANCE_M) <= 1.0,
              "expectedDistanceM=%.2f (r.StaticMeshLODDistanceScale=%.4f; нужно 20/35=0.5714)"
              % (expected, scale))
    api.check("LOD-масштаб не дефолтный 1.0 (иначе LOD1 на 20 м)", abs(scale - 1.0) > 0.01,
              "scale=%.4f" % scale)
    # Контекст: масштаб не должен быть экстремальным (иначе LOD скачет по всему городу).
    api.check("LOD-масштаб в разумных пределах 0.3..1.0", 0.3 <= scale <= 1.0,
              "scale=%.4f" % scale)
    return {"scale": scale, "expected_m": expected}


def main():
    api.log("=== skills_lunge: выпад 10 м + LOD1 на 35 м ===")
    api.head(0, 0, 160, 0, 0, 0)
    api.wait(0.8)

    grabbed, detail = _rig.grab_sword("R")
    api.check("меч в руке (SaoCombat.Equip R)", grabbed, detail)

    lunge = charge_and_lunge() if grabbed else None
    api.trigger("R", 0.0)
    lod = check_lod()
    _rig.save_json("skills_lunge", {"lunge": lunge, "lod": lod})


_rig.run(main)