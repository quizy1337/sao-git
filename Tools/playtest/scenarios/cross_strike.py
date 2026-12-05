# Сценарий приёмки новой архитектуры 2-го скилла (Двойной удар):
#   * слот LeftUpper (-49.5, -49.5, 135), куб 0.5x0.5x0.5 м, обязательный курок;
#   * отказ без курка, отказ на коротком взмахе < 0.7 м, отказ на двух незеркальных взмахах;
#   * успешная пара отзеркаленных диагональных взмахов сверху вниз (ход кончика >= 0.7 м каждый);
#   * 2 закруглённые полоски Niagara (NS_SaoSlashWave): полоска 1 сразу (0 мс), полоска 2 через ~300 мс;
#   * урон 150% от основного урона меча КАЖДОЙ волной через UGameplayStatics::ApplyDamage.

import datetime
import re
import time

import api
import _rig

LOG_TS_RE = re.compile(
    r"\[(?P<y>\d{4})\.(?P<m>\d{2})\.(?P<d>\d{2})-"
    r"(?P<H>\d{2})\.(?P<M>\d{2})\.(?P<S>\d{2}):(?P<ms>\d{3})\]")

SWING1_RE = re.compile(r"Двойной удар взмах 1/2: путь=(?P<path>[\d.]+) см")
SWING2_RE = re.compile(r"Двойной удар взмах 2/2 \(отзеркален\): путь=(?P<path>[\d.]+) см")
WAVE_SPAWN_RE = re.compile(r"Волна (?P<idx>\d)/2 \((?P<vis>[^)]+)\):.*?урон (?P<base>[\d.]+) x(?P<mult>[\d.]+) = (?P<boosted>[\d.]+)")
WAVE_HIT_RE = re.compile(r"Крест \(волна (?P<idx>\d)/2\): '(?P<target>[^']*)'.*?урон (?P<final>[\d.]+) \(150%\), снято (?P<applied>[\d.]+)")
GLOW_RE = re.compile(
    r"\[SaoCombat\.Glow\] ignition=(?P<ignition>[\d.]+) "
    r"color=\((?P<r>[\d.]+) (?P<g>[\d.]+) (?P<b>[\d.]+)\)")


def parse_ts(line):
    m = LOG_TS_RE.search(line or "")
    if m is None:
        return None
    return datetime.datetime(
        int(m.group("y")), int(m.group("m")), int(m.group("d")),
        int(m.group("H")), int(m.group("M")), int(m.group("S")),
        int(m.group("ms")) * 1000)


def flush_log():
    reader = getattr(api, "_read_log", None)
    if reader is not None:
        reader()


def spawn_target(distance_cm):
    api.exec_command("SaoTarget.Spawn %.0f 0" % distance_cm)
    line = api.wait_for(r"SaoTarget: spawned (\S+) at", 3.0)
    if line is None:
        return None
    return re.search(r"SaoTarget: spawned (\S+) at", line).group(1)


def arm_cross_strike(check_trigger_gate=False):
    api.hand("R", 30, 0, 140, pitch=-10)
    api.wait(0.25)

    if check_trigger_gate:
        api.trigger("R", 0.0)
        flush_log()
        api.hand("R", -49.5, -49.5, 135, pitch=-10)
        lines_no_trig = api.read_lines(0.45)
        blocked_ok = not any("Заряд начат" in l for l in lines_no_trig)
        api.check("вход в LeftUpper без курка НЕ начинает заряд", blocked_ok,
                  str([l for l in lines_no_trig if "Заряд" in l or "trigger" in l]))
        flush_log()
        api.trigger("R", 1.0)
    else:
        flush_log()
        api.trigger("R", 1.0)
        api.hand("R", -49.5, -49.5, 135, pitch=-10)

    armed_line = api.wait_for(r"Двойной удар взведён", 2.8)
    api.check("заряд в LeftUpper с курком взвёл Двойной удар", armed_line is not None,
              armed_line or "нет `Двойной удар взведён`")
    return armed_line is not None


def test_rejections():
    api.log("--- проверки отказов (короткий взмах <0.7м, одинаковые диагонали, отпуск курка) ---")
    if not arm_cross_strike(check_trigger_gate=True):
        return

    # 1) Короткий диагональный взмах ~40 см (< 0.7 м) — волна не должна вылететь.
    api.hand("R", 45, 22, 155, pitch=-10)
    api.curve("R", (45, -10, 130), duration=0.14, steps=6, pitch=-10)
    api.curve("R", (45, -10, 155), duration=0.10, steps=4, pitch=-10)
    api.curve("R", (45, 22, 130), duration=0.14, steps=6, pitch=-10)
    short_lines = api.read_lines(0.4)
    api.check("короткий взмах (< 0.7 м) НЕ запускает волну",
              not any("Волна 1/2" in l or "ДВОЙНОЙ УДАР АКТИВИРОВАН" in l for l in short_lines))

    # 2) Два НЕотзеркаленных длинных взмаха (оба справа-налево) — отказ.
    api.hand("R", 50, 58, 178, pitch=-10)
    api.curve("R", (50, -58, 95), duration=0.16, steps=7, pitch=-10)
    api.curve("R", (50, 58, 178), duration=0.12, steps=5, pitch=-10)
    api.curve("R", (50, -58, 95), duration=0.16, steps=7, pitch=-10)
    same_dir_lines = api.read_lines(0.4)
    api.check("два одинаковых (не отзеркаленных) взмаха НЕ запускают волну",
              not any("Волна 1/2" in l or "ДВОЙНОЙ УДАР АКТИВИРОВАН" in l for l in same_dir_lines))

    # 3) Отпускание курка во время ожидания сбрасывает скилл чисто.
    api.trigger("R", 0.0)
    cancel_line = api.wait_for(r"Двойной удар отказ: курок отпущен", 2.0)
    api.check("отпускание курка отменяет взведённый Двойной удар", cancel_line is not None,
              cancel_line or "нет строки отмены при отпускании курка")


def main():
    api.log("=== cross_strike: 4 слота, курок, >=0.7м X-взмахи, 150%x2, Niagara 0/+300мс ===")
    api.head(0, 0, 160, 0, 0, 0)
    api.wait(0.8)

    grabbed, detail = _rig.grab_sword("R")
    api.check("меч в правой руке", grabbed, detail)
    if not grabbed:
        _rig.save_json("cross_strike", {"error": detail})
        return

    api.exec_command("SaoTarget.Reset")
    api.wait(0.3)
    first = spawn_target(250.0)
    second = spawn_target(450.0)
    api.check("две мишени на линии заспавнены", first is not None and second is not None)
    if first is None or second is None:
        _rig.save_json("cross_strike", {"error": "targets"})
        return

    test_rejections()

    api.log("--- положительный тест: X-взмахи + 2 волны Niagara (0 мс и +300 мс) ---")
    api.exec_command("SaoTarget.Reset")
    api.wait(0.3)
    hp_before = _rig.read_targets()
    if not arm_cross_strike(check_trigger_gate=False):
        _rig.save_json("cross_strike", {"error": "arm"})
        return

    api.exec_command("SaoCombat.Glow")
    _, glow_m = _rig.wait_match(GLOW_RE.pattern, 1.5)
    if glow_m is not None:
        rgb = (float(glow_m.group("r")), float(glow_m.group("g")), float(glow_m.group("b")))
        api.check("свечение 2-го скилла синее", rgb[2] > 0.6 and rgb[2] > rgb[0] + 0.25, "rgb=%s" % (rgb,))

    flush_log()
    api.hand("R", 55, 58, 178, pitch=-10)
    api.wait(0.06)
    api.curve("R", (55, -58, 92), duration=0.18, steps=8, pitch=-10)
    api.curve("R", (55, -58, 178), duration=0.10, steps=5, pitch=-10)
    api.curve("R", (55, 58, 92), duration=0.18, steps=8, pitch=-10)

    all_lines = api.read_lines(0.85)
    api.trigger("R", 0.0)
    s1 = next((SWING1_RE.search(l) for l in all_lines if SWING1_RE.search(l)), None)
    s2 = next((SWING2_RE.search(l) for l in all_lines if SWING2_RE.search(l)), None)
    api.check("взмах 1 диагональный >= 0.7 м", s1 is not None and float(s1.group("path")) >= 70.0,
              s1.group(0) if s1 else "нет строки взмаха 1/2")
    api.check("взмах 2 отзеркален >= 0.7 м", s2 is not None and float(s2.group("path")) >= 70.0,
              s2.group(0) if s2 else "нет строки взмаха 2/2")

    wave_spawns = []
    for l in all_lines:
        m = WAVE_SPAWN_RE.search(l)
        if m is not None:
            wave_spawns.append((l, m))

    w1 = next((item for item in wave_spawns if item[1].group("idx") == "1"), None)
    w2 = next((item for item in wave_spawns if item[1].group("idx") == "2"), None)
    api.check("полоска 1 вылетела", w1 is not None)
    api.check("полоска 2 вылетела", w2 is not None)

    if w1 and w2:
        t1 = parse_ts(w1[0])
        t2 = parse_ts(w2[0])
        dt_ms = (t2 - t1).total_seconds() * 1000.0 if (t1 and t2) else -1.0
        api.check("задержка полоски 2 ~300 мс (220..420 мс)", 220.0 <= dt_ms <= 420.0,
                  "dt=%.0f мс" % dt_ms)
        api.check("обе полоски используют Niagara",
                  w1[1].group("vis") == "Niagara" and w2[1].group("vis") == "Niagara",
                  "vis=(%s, %s)" % (w1[1].group("vis"), w2[1].group("vis")))
        api.check("множитель урона каждой волны = 150% (1.50)",
                  abs(float(w1[1].group("mult")) - 1.50) <= 0.02 and abs(float(w2[1].group("mult")) - 1.50) <= 0.02,
                  "mult=(%s, %s)" % (w1[1].group("mult"), w2[1].group("mult")))

    wave_hits = [WAVE_HIT_RE.search(l) for l in all_lines if WAVE_HIT_RE.search(l)]
    targets_w1 = {m.group("target") for m in wave_hits if m.group("idx") == "1"}
    targets_w2 = {m.group("target") for m in wave_hits if m.group("idx") == "2"}
    api.check("волна 1 поразила обе мишени (150%)", first in targets_w1 and second in targets_w1,
              "w1=%s" % sorted(targets_w1))
    api.check("волна 2 поразила обе мишени (150%)", first in targets_w2 and second in targets_w2,
              "w2=%s" % sorted(targets_w2))

    hp_after = _rig.read_targets()
    for name in (first, second):
        b = hp_before.get(name, (None,))[0]
        a = hp_after.get(name, (None,))[0]
        dropped = (b - a) if (b is not None and a is not None) else 0.0
        # 2 волны * 25 * 1.5 * 0.85 = 63.75 урона (заметно выше 50% и точно из двух волн по 150%).
        api.check("%s получил двойной повышенный урон (~63.8 HP)" % name,
                  dropped >= 55.0,
                  "было=%s, стало=%s, снято=%.1f" % (b, a, dropped))

    _rig.save_json("cross_strike", {
        "swing1_cm": float(s1.group("path")) if s1 else None,
        "swing2_cm": float(s2.group("path")) if s2 else None,
        "hits_count": len(wave_hits),
        "waves": len(wave_spawns),
    })

    # Отдельные визуальные снимки Волны 1 (сразу) и Волны 2 (+300 мс) без вмешательства в боевой тест таймингов.
    api.exec_command("SaoTarget.Reset")
    api.wait(0.25)
    if arm_cross_strike(check_trigger_gate=False):
        api.hand("R", 55, 58, 178, pitch=-10)
        api.wait(0.06)
        api.curve("R", (55, -58, 92), duration=0.18, steps=8, pitch=-10)
        api.curve("R", (55, -58, 178), duration=0.10, steps=5, pitch=-10)
        api.curve("R", (55, 58, 92), duration=0.10, steps=4, pitch=-10)
        api.shot("cross_wave_1")
        api.trigger("R", 0.0)
        api.wait(0.45)

    if arm_cross_strike(check_trigger_gate=False):
        api.hand("R", 55, 58, 178, pitch=-10)
        api.wait(0.06)
        api.curve("R", (55, -58, 92), duration=0.18, steps=8, pitch=-10)
        api.curve("R", (55, -58, 178), duration=0.10, steps=5, pitch=-10)
        api.curve("R", (55, 58, 92), duration=0.10, steps=4, pitch=-10)
        api.wait(0.24)
        api.shot("cross_waves_flight")
        api.trigger("R", 0.0)
        api.wait(0.35)


_rig.run(main)
