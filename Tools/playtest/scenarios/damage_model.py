# Copyright quizy. Сценарий: модель урона (формула + интеграция с мишенью).
#
# Что доказывает:
#   (a) формула из USaoDamageModel считает урон так, как договорились:
#       Урон = База * Скорость(%) * Покрытие(%) * Зона(%);
#       15 м/с -> 1.00, 7.5 -> 0.50, 0 -> 0; ноги 0.50 / тело 0.85 / голова 1.00;
#       покрытие край-в-край (60 см = диаметр капсулы мишени) -> 1.00, 30 см -> 0.50.
#   (b) интеграция: реальный взмах рукой по заспавненной мишени даёт в логе
#       `BLADE HIT ...` с зоной/покрытием/скоростью, и HP мишени падает ровно на
#       FinalDamage (допуск 1 HP: hp печатается как %.0f).
#
# Требуемые exec-команды (добавляет lead, контракт — Docs/tests/README.md):
#   SaoCombat.TestHit <speedMps> <coverageCm> <heightFraction>
#       печатает `base ... x speed ... x coverage ... x zone ... = ...`
#       (ровно FSaoDamageBreakdown::ToString(); диаметр тела = 60 см капсулы мишени);
#   существующие SaoTarget.Reset / SaoTarget.Spawn / SaoTarget.Status.
#
# Запуск:
#   cd Tools\playtest
#   .\run_script.ps1 -Script scenarios\damage_model.py -TimeoutSec 600

import re

import api
import _rig

# Диаметр тела мишени: капсула r=30 см (SaoTargetDummy), 2*r = 60 см.
BODY_DIAMETER_CM = 60.0

# FSaoDamageBreakdown::ToString() — Source/sao_VR/Combat/SaoDamageModel.cpp:137-149.
FORMULA_RE = (
    r"base (?P<base>[\d.]+) x speed (?P<speed>[\d.]+) "
    r"\((?P<speed_mps>[\d.]+) m/s\) x coverage (?P<cov>[\d.]+) "
    r"\((?P<cov_cm>[\d.]+) cm\) x zone (?P<zone>\w+) (?P<zone_mul>[\d.]+) = (?P<final>[\d.]+)"
)

# (speed_mps, coverage_cm, height_fraction, speed_x, zone, zone_x, coverage_x, подпись)
TEST_HITS = [
    (15.0, BODY_DIAMETER_CM, 0.60, 1.00, "Body", 0.85, 1.00, "15 м/с, край-в-край, тело"),
    (7.5, BODY_DIAMETER_CM, 0.60, 0.50, "Body", 0.85, 1.00, "7.5 м/с, край-в-край, тело"),
    (0.0, BODY_DIAMETER_CM, 0.60, 0.00, "Body", 0.85, 1.00, "0 м/с, край-в-край, тело"),
    (15.0, 30.0, 0.60, 1.00, "Body", 0.85, 0.50, "15 м/с, половинное покрытие 30 см"),
    (15.0, BODY_DIAMETER_CM, 0.20, 1.00, "Legs", 0.50, 1.00, "15 м/с, зона ноги"),
    (15.0, BODY_DIAMETER_CM, 0.60, 1.00, "Body", 0.85, 1.00, "15 м/с, зона тело"),
    (15.0, BODY_DIAMETER_CM, 0.95, 1.00, "Head", 1.00, 1.00, "15 м/с, зона голова"),
]


def check_formula_cases():
    """(a) Таблица TestHit: каждый вызов — отдельная строка формулы."""
    api.log("--- (a) формула: %d случая через SaoCombat.TestHit ---" % len(TEST_HITS))
    available = True
    results = []
    for index, (speed_mps, cov_cm, height, exp_speed, exp_zone, exp_zone_x,
                exp_cov, label) in enumerate(TEST_HITS):
        command = "SaoCombat.TestHit %s %s %s" % (speed_mps, cov_cm, height)
        api.exec_command(command)
        line, match = _rig.wait_match(FORMULA_RE, 2.0)
        if match is None:
            if available:
                available = False
                api.check("exec SaoCombat.TestHit печатает формулу урона", False,
                          "нет строки '%s' — команда ещё не реализована (нужен lead)."
                          " Ожидание: base X x speed S (V m/s) x coverage C (D cm) x zone Z M = F"
                          % FORMULA_RE)
            # Остальные случаи не гоняем: это те же 2 с ожидания впустую.
            break

        base = float(match.group("base"))
        speed_x = float(match.group("speed"))
        zone = match.group("zone")
        zone_x = float(match.group("zone_mul"))
        cov_x = float(match.group("cov"))
        final = float(match.group("final"))
        expected_final = base * speed_x * cov_x * zone_x

        api.check("формула %s: speed=%.2f" % (label, exp_speed),
                  abs(speed_x - exp_speed) <= 0.02, "%s -> speed %.2f" % (command, speed_x))
        api.check("формула %s: зона %s x%.2f" % (label, exp_zone, exp_zone_x),
                  zone == exp_zone and abs(zone_x - exp_zone_x) <= 0.02,
                  "в логе zone %s %.2f" % (zone, zone_x))
        api.check("формула %s: покрытие x%.2f" % (label, exp_cov),
                  abs(cov_x - exp_cov) <= 0.02,
                  "в логе coverage %.2f (%.1f см)" % (cov_x, float(match.group("cov_cm"))))
        api.check("формула %s: итог = база*множители" % label,
                  abs(final - expected_final) <= 0.06,
                  "в логе %.2f, ожидали %.2f (base %.2f x %.2f x %.2f x %.2f)" % (
                      final, expected_final, base, speed_x, cov_x, zone_x))
        results.append({
            "case": label, "command": command, "speed_x": speed_x, "zone": zone,
            "zone_x": zone_x, "coverage_x": cov_x, "final": final,
        })
    return available, results


def check_integration():
    """(b) Реальный взмах по мишени: BLADE HIT + падение HP ровно на FinalDamage."""
    api.log("--- (b) интеграция: реальный взмах по мишени SaoTarget.Spawn 80 ---")
    api.head(0, 0, 160, 0, 0, 0)
    api.wait(0.6)

    grabbed, detail = _rig.grab_sword("R")
    api.check("меч взят грипом (без него урона не будет)", grabbed, detail)
    if not grabbed:
        return None

    # Кисть — в позу готовности СБОКУ от оси взгляда: мишень спавним позже,
    # иначе телепорт кисти к рукояти (1.9 м) успел бы задеть её на огромной скорости.
    api.hand("R", 15, 35, 165, pitch=-20)
    api.wait(0.4)

    api.exec_command("SaoTarget.Reset")
    api.wait(0.3)
    api.exec_command("SaoTarget.Spawn 80")
    spawn_line = api.wait_for(r"SaoTarget: spawned (\S+) at \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\)", 3.0)
    api.check("мишень заспавнена на 80 см", spawn_line is not None,
              spawn_line or "нет строки `SaoTarget: spawned <name> at (x, y, z)`")
    if spawn_line is None:
        return None

    spawn_match = re.search(
        r"SaoTarget: spawned (\S+) at \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\)", spawn_line)
    target_name = spawn_match.group(1)
    spawn_world = _rig.Vec3(float(spawn_match.group(2)),
                            float(spawn_match.group(3)),
                            float(spawn_match.group(4)))
    if spawn_world is not None:
        hand_point = _rig.to_hand(spawn_world)
        api.check("мишень стоит там, куда просили (80 см вперёд)",
                  abs(hand_point[0] - 80.0) <= 20.0,
                  "по спавну %.0f см вперёд, бок %.0f см, высота %.0f см"
                  % (hand_point[0], hand_point[1], hand_point[2]))

    before = _rig.read_targets()
    hp_before = before.get(target_name, (None, None))[0]
    api.check("HP мишени прочитан до удара (SaoTarget.Status)", hp_before is not None,
              "в статусе нет записи %r; есть: %s" % (target_name, sorted(before)))
    if hp_before is None:
        return None

    # Взмах: диагональ справа-сверху влево-вниз поперёк оси мишени (80 см от глаз).
    # Кисть 25-35 см + лезвие ~101 см = кончик 126-136 см, мишень на 80 см.
    # Стартовая точка сбоку (y=45 см): лезвие там ВНЕ капсулы r=30, иначе телепорт
    # кисти в позу готовности сам засчитался бы ударом на огромной скорости.
    api.hand("R", 25, 45, 150, pitch=-10)
    api.wait(0.35)
    api.curve("R", (35, -35, 118), duration=0.30, pitch=-35)

    # Все удары по ИМЕННО этой мишени пачкой: без гонки wait_for, с суммой applied
    # (взмах может дать больше одного попадания — тогда дельта HP = сумма).
    hits = _rig.read_blade_hits(target=target_name, timeout=2.0)
    api.check("реальный взмах дал BLADE HIT по %s" % target_name, len(hits) > 0,
              "нет строки `BLADE HIT %s: base ...` за 2 с — либо взмах не дошёл,"
              " либо урон отключён" % target_name)
    if not hits:
        return None

    after = _rig.read_targets()
    hp_after = after.get(target_name, (None, None))[0]
    api.check("HP мишени прочитан после удара", hp_after is not None,
              "в статусе нет %r" % target_name)
    if hp_after is None:
        return None

    first = max(hits, key=lambda hit: hit["applied"])
    applied_total = sum(hit["applied"] for hit in hits)
    speed_mps = first["speed_mps"]
    coverage_cm = first["coverage_cm"]
    zone = first["zone"]
    applied = first["applied"]
    final = first["final"]
    delta = hp_before - hp_after

    api.check("в ударе есть скорость клинка (> порога взмаха 2.6 м/с)",
              speed_mps > 2.6, "speed %.2f м/с (сильнейший из %d ударов)" % (speed_mps, len(hits)))
    api.check("в ударе есть покрытие (> 5 см)", coverage_cm > 5.0,
              "coverage %.1f см" % coverage_cm)
    api.check("в ударе есть зона из трёх (Legs/Body/Head)",
              zone in ("Legs", "Body", "Head"), "zone %s" % zone)
    api.check("применённый урон > 0", applied > 0.01, "applied %.2f" % applied)
    api.check("применён именно FinalDamage, а не другое число",
              abs(applied - final) <= 0.01, "applied %.2f, final %.2f" % (applied, final))
    api.check("HP упало ровно на сумму applied (допуск 1 HP)",
              abs(delta - applied_total) <= 1.0,
              "было %.0f, стало %.0f, дельта %.0f; applied %.2f за %d удар(а);"
              " first: final %.2f" % (hp_before, hp_after, delta, applied_total,
                                      len(hits), final))

    api.shot("damage_after_swing")
    return {
        "target": target_name, "hp_before": hp_before, "hp_after": hp_after,
        "speed_mps": speed_mps, "coverage_cm": coverage_cm, "zone": zone,
        "applied": applied, "final": final, "delta": delta, "hits": len(hits),
        "applied_total": applied_total,
    }


def main():
    api.log("=== damage_model: формула урона + интеграция с мишенью ===")
    api.head(0, 0, 160, 0, 0, 0)
    api.wait(0.8)

    available, cases = check_formula_cases()
    integration = check_integration()

    _rig.save_json("damage_model", {
        "formula_command_available": available,
        "formula_cases": cases,
        "integration": integration,
    })


_rig.run(main)