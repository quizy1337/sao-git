# Шлейф и свечение меча: порог 10 м/с, длина 1/3 клинка, жёлтый/синий цвет и затухание.
#
# Механика проверяется на реальном оружии: рука двигается короткими шагами
# по одному кадру, поэтому скорость кончика честно превышает порог.
#
# Что доказывает:
#   * в покое и на медленном жесте шлейфа нет (samples=0, emitting=0);
#   * на быстром взмахе шлейф пишется (samples>0, emitting=1, speed >= threshold=1000 см/с);
#   * геометрия — только внешняя 1/3 клинка: `SaoTrail.Extent` даёт nearestCm
#     (расстояние от пятки клинка до ближайшей вершины ленты) >= expectedNearest
#     = 2/3 длины клинка, а farthestCm доходит до кончика;
#   * свечение жёлтое (первый скилл) и синее (второй) и гаснет за ~1 с
#     (IgnitionFadeOutTime=1.0: FadeIgnitionOut).
#
# Команды: SaoCombat.Equip R, SaoTrail.Status, SaoTrail.Extent,
# SaoCombat.GlowSet yellow|blue|off, SaoCombat.Glow.
#
# Запуск:
#   .\run_script.ps1 -Script scenarios\trail_glow.py -TimeoutSec 300

import re

import api
import _rig

log = api.log


def main():
    log("trail/glow: порог 10 м/с, 1/3 клинка, жёлтый и синий")

    api.head(0, 0, 160, 0, 0, 0)
    api.wait(0.4)
    api.exec_command("SaoCombat.Equip R")
    equip = api.wait_for(r"\[SaoCombat\.Equip\] hand=Right grabbed=1", 2.5)
    api.check("меч в правой руке (SaoCombat.Equip R)", equip is not None,
              equip or "нет `[SaoCombat.Equip] hand=Right grabbed=1`")
    if equip is None:
        _rig.save_json("trail_glow", {"error": "weapon"})
        return

    # 1. В покое шлейфа быть не должно. Поза NEUTRAL = (20, 0, 150) — перед игроком,
    # заведомо вне всех 4 задних слотов (x <= -24.5 см), иначе жест запустил бы заряд.
    api.hand("R", 20, 0, 150, pitch=-20)
    api.wait(0.5)
    api.exec_command("SaoTrail.Status")
    still = api.wait_for(r"SaoTrail\.Status\] samples=", 2.0) or ""
    api.check("в покое шлейфа нет", "samples=0" in still, still)
    api.check("порог шлейфа 10 м/с (1000 см/с)", "threshold=1000" in still, still)
    api.check("шлейф только по внешней 1/3 клинка (lengthFraction)", "lengthFraction=0.333" in still, still)

    # 1b. Медленный жест — тоже без шлейфа (порог не пройден), и снова вне слотов.
    api.curve("R", (25, 40, 150), duration=0.7, pitch=-20)
    api.exec_command("SaoTrail.Status")
    slow = api.wait_for(r"SaoTrail\.Status\] samples=", 2.0) or ""
    api.check("на медленном жесте шлейфа нет", "samples=0" in slow and "emitting=0" in slow, slow)

    # 2. Быстрый взмах: 6 шагов по 25 см, по одному кадру на шаг (~1500 см/с).
    # SaoTrail.Status/Extent зовём ВНУТРИ взмаха: шлейф живёт 0.09 с (TrailLifeTime),
    # после остановки руки успеть нельзя — прошлая версия ловила пустые сэмплы.
    api.hand("R", 20, 40, 150, pitch=-20)
    api.wait(0.4)
    for step in range(6):
        api.hand("R", 20, 40 - step * 25, 150 - step * 2, pitch=-20)
        if step in (2, 4):
            api.exec_command("SaoTrail.Status")
            api.exec_command("SaoTrail.Extent")

    fast = ""
    extent = ""
    for line, _ in _rig.read_lines(r"SaoTrail\.(Status|Extent)\]", 2.5, silent=0.4):
        if "SaoTrail.Status]" in line:
            fast = line
        if "SaoTrail.Extent]" in line:
            extent = line

    samples = re.search(r"samples=(\d+)", fast)
    api.check("на быстром взмахе шлейф пишется (SaoTrail.Status во время взмаха)",
              samples is not None and int(samples.group(1)) > 0,
              fast or "нет `[SaoTrail.Status] samples=...`")
    api.check("шлейф излучает на быстром взмахе (emitting=1)", "emitting=1" in fast, fast)
    speed = re.search(r"speed=([0-9.]+)", fast)
    api.check("скорость кончика выше порога 1000 см/с",
              speed is not None and float(speed.group(1)) >= 1000.0, fast or "нет строки")

    # 2b. Геометрия по вершинам (SaoTrail.Extent снят в том же взмахе):
    # лента начинается не ближе 2/3 клинка от пятки и доходит до кончика.
    blade = re.search(r"blade=([0-9.]+)", extent)
    nearest = re.search(r"nearestCm=([0-9.]+)", extent)
    farthest = re.search(r"farthestCm=([0-9.]+)", extent)
    expected = re.search(r"expectedNearest=([0-9.]+)", extent)
    if blade and nearest and farthest and expected:
        blade_cm = float(blade.group(1))
        nearest_cm = float(nearest.group(1))
        farthest_cm = float(farthest.group(1))
        expected_cm = float(expected.group(1))
        api.check("шлейф занимает только внешнюю треть клинка (nearestCm >= 2/3)",
                  nearest_cm >= 2.0 * blade_cm / 3.0 - 1.0,
                  "ближайшая вершина %.1f см от пятки при клинке %.1f см"
                  " (expectedNearest %.1f)" % (nearest_cm, blade_cm, expected_cm))
        api.check("шлейф доходит до кончика (farthestCm ~ длина клинка)",
                  farthest_cm >= blade_cm - 5.0,
                  "дальняя вершина %.1f см, клинок %.1f см" % (farthest_cm, blade_cm))
        api.check("expectedNearest в строке = 2/3 клинка",
                  abs(expected_cm - 2.0 * blade_cm / 3.0) <= 1.5,
                  "expectedNearest %.1f при клинке %.1f" % (expected_cm, blade_cm))
    else:
        api.check("геометрия шлейфа измерена (SaoTrail.Extent во время взмаха)", False,
                  extent or "нет `[SaoTrail.Extent] blade=... nearestCm=... farthestCm=...`"
                  " — команда не успела за жизнь сэмпла или не собрана")

    # 3. Свечение: жёлтый и синий, затем плавное гашение.
    # ВАЖНО: уводим меч в нейтральную позу вне ВСЕХ слотов. Если в этот момент
    # активен заряд скилла, он каждый тик зовёт SetIgnition(Progress) и сбрасывает
    # FadeOutSpeed — гашение тогда не наступает (так и было: ignition=1.000 через 1.2 с).
    api.hand("R", 20, 0, 150, pitch=-20)
    api.wait(0.8)
    api.exec_command("SaoCombat.Status")
    status_line = api.wait_for(r"\[SaoCombat\.Status\] weapon=", 2.0) or ""
    ignition0 = re.search(r"ignition=([\d.]+)", status_line)
    api.check("перед гашением нет активного заряда (ignition ~0)",
              ignition0 is not None and float(ignition0.group(1)) < 0.2,
              status_line or "нет строки `[SaoCombat.Status] weapon=...`")

    api.exec_command("SaoCombat.GlowSet yellow")
    yellow = api.wait_for(r"GlowSet\] mode=yellow", 3.0) or ""
    api.check("первый скилл — жёлтое свечение", "color=(1.000 0.850 0.150)" in yellow, yellow)

    api.exec_command("SaoCombat.GlowSet blue")
    blue = api.wait_for(r"GlowSet\] mode=blue", 3.0) or ""
    api.check("второй скилл — синее свечение", "color=(0.200 0.550 1.000)" in blue, blue)
    api.shot("glow_blue")

    # Гашение. GlowSet off и первый SaoCombat.Glow идут подряд: между ними
    # нельзя делать wait_for — чтение строки из лога занимает 0.2-0.3 с, и
    # «середина» гашения (0 < ignition < 1) теряется. Замеры разбираем после,
    # по их настоящим меткам времени.
    api.exec_command("SaoCombat.GlowSet off")
    api.wait(0.10)
    api.exec_command("SaoCombat.Glow")
    api.wait(0.80)
    api.exec_command("SaoCombat.Glow")

    fade_lines = [line for line, _ in _rig.read_lines(
        r"GlowSet\] mode=off|SaoCombat\.Glow\] ignition=", 2.0, silent=0.4)]
    off = next((line for line in fade_lines if "mode=off" in line), "")
    api.check("гашение запускается без ошибок", off != "",
              off or "нет `[SaoCombat.GlowSet] mode=off`")

    def stamp(line):
        match = re.search(
            r"\[(\d{4})\.(\d{2})\.(\d{2})-(\d{2})\.(\d{2})\.(\d{2}):(\d{3})\]", line)
        if not match:
            return None
        return (int(match.group(4)) * 3600 + int(match.group(5)) * 60
                + int(match.group(6)) + int(match.group(7)) / 1000.0)

    values = []
    for line in fade_lines:
        if "SaoCombat.Glow] ignition=" not in line:
            continue
        match = re.search(r"ignition=([\d.]+)", line)
        if match:
            values.append((stamp(line), float(match.group(1))))

    early = values[0][1] if values else None
    late = values[-1][1] if values else None
    t0 = stamp(off)
    age = (values[0][0] - t0) if (values and t0 is not None
                                  and values[0][0] is not None) else None
    api.check("гаснет плавно, а не скачком: в середине гашения 0 < ignition < 1",
              early is not None and 0.02 < early < 0.95,
              ("первый замер %.3f" % early if early is not None else "замеров нет")
              + (" через %.2f с после off" % age if age is not None else ""))
    api.check("к концу окна (~1 с) свечение погашено",
              late is not None and late <= 0.05,
              "ignition=%s через ~1 с (IgnitionFadeOutTime=1.0)" % late)
    if early is not None and late is not None:
        api.check("свечение именно гаснет, а не скачет", late < early,
                  "%.2f -> %.2f" % (early, late))
    if early is not None and age:
        api.log("оценка гашения: %.0f%% за %.2f с -> полный спад ~%.2f с"
                % ((1.0 - early) * 100.0, age, age / max(1.0 - early, 0.01)))

    api.shot("glow_off")
    _rig.save_json("trail_glow", {"slow": slow, "fast": fast, "extent": extent,
                                  "yellow": yellow, "blue": blue,
                                  "ignition_early": early, "ignition_late": late})


_rig.run(main)