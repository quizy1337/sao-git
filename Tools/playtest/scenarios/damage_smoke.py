# Copyright quizy. Быстрый сценарий-доказательство модели урона (smoke).
#
# Что проверяет:
#   1) формулу: база * скорость (15 м/с = 1.0, 7.5 = 0.5) * покрытие
#      (край-в-край 60 см = 1.0, ноль = минимум 0.10) * зона (ноги 0.5, тело 0.85,
#      голова/шея/предплечье 1.0) — через SaoCombat.SelfTest и SaoCombat.TestHit;
#   2) интеграцию: реальный взмах мечом по мишени даёт BLADE HIT, и HP ИМЕННО ЭТОЙ
#      мишени падает ровно на сумму applied из строк BLADE HIT (допуск 1 HP).
#
# Без гонок: удары собираются пачкой через _rig.read_blade_hits(имя) — из строки
# берётся и цель, и зона, и applied; HP читается по имени цели в SaoTarget.Status.
# Поэтому «поймали чужую строку» и «мишень уже была ранена» не проходят молча.
#
# Запуск:
#   .\run_script.ps1 -Script scenarios\damage_smoke.py -TimeoutSec 240

import re

import api
import _rig

log = api.log

ZONE_HEIGHT_CM = {
    "head": 195.0,
    "body": 105.0,
    "legs": 35.0,
}


def formula_checks():
    api.exec_command("SaoCombat.SelfTest")
    selftest = api.wait_for(r"SaoCombat\.SelfTest\] PASS", 8.0)
    api.check("самотест модели урона прошёл", selftest is not None and "FAIL 0" in (selftest or ""),
              selftest or "нет `[SaoCombat.SelfTest] PASS n FAIL 0`")

    cases = [
        ("SaoCombat.TestHit 15 60 0.95", "requested=15.00/60.00/0.95",
         {"speed=1.00": "15 м/с -> speed 1.00",
          "coverage=1.00": "покрытие край-в-край (60 см) -> 1.00",
          "zone=Head zoneMul=1.00": "голова -> зона 1.00"}),
        ("SaoCombat.TestHit 7.5 60 0.6", "requested=7.50/60.00/0.60",
         {"speed=0.50": "7.5 м/с -> speed 0.50",
          "zone=Body zoneMul=0.85": "тело -> зона 0.85"}),
        ("SaoCombat.TestHit 15 0 0.2", "requested=15.00/0.00/0.20",
         {"coverage=0.10": "нулевое покрытие -> минимум 0.10",
          "zone=Legs zoneMul=0.50": "ноги -> зона 0.50"}),
        ("SaoCombat.TestHit 15 30 0.6", "requested=15.00/30.00/0.60",
         {"coverage=0.50": "половина покрытия (30 из 60) -> 0.50"}),
    ]
    for command, requested, expectations in cases:
        api.exec_command(command)
        line = api.wait_for(re.escape(requested), 3.0) or ""
        api.check("TestHit %r снят" % command, line != "", "нет строки с %r" % requested)
        for needle, label in expectations.items():
            api.check(label, needle in line, line)


def swing(zone):
    """Взмах на высоте зоны: кисть сбоку, лезвие проходит поперёк мишени."""
    height = ZONE_HEIGHT_CM[zone]
    api.hand("R", 25, 45, height, pitch=-10)
    api.wait(0.3)
    api.curve("R", (35, -35, height), duration=0.30, pitch=-10)


def integration_checks():
    grabbed, detail = _rig.grab_sword("R")
    api.check("меч в руке (SaoCombat.Equip R)", grabbed, detail)
    if not grabbed:
        return None

    api.exec_command("SaoTarget.Reset")
    api.wait(0.3)
    api.exec_command("SaoTarget.Spawn 80")
    spawn = api.wait_for(r"SaoTarget: spawned (\S+) at \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\)", 3.0)
    api.check("мишень заспавнена", spawn is not None,
              spawn or "нет `SaoTarget: spawned <name> at (x, y, z)`")
    if spawn is None:
        return None
    match = re.search(r"SaoTarget: spawned (\S+) at \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\)", spawn)
    name = match.group(1)
    spawn_world = _rig.Vec3(float(match.group(2)), float(match.group(3)), float(match.group(4)))
    hand_point = _rig.to_hand(spawn_world)
    api.check("мишень в 80 см впереди", abs(hand_point[0] - 80.0) <= 20.0,
              "по спавну %.0f см вперёд" % hand_point[0])

    hp_before = _rig.read_targets().get(name, (None, None))[0]
    api.check("HP мишени до ударов прочитан", hp_before is not None,
              "в SaoTarget.Status нет записи %r" % name)
    if hp_before is None:
        return None

    swing("head")
    head_hits = _rig.read_blade_hits(target=name, timeout=1.6)
    swing("legs")
    leg_hits = _rig.read_blade_hits(target=name, timeout=1.6)
    all_hits = head_hits + leg_hits

    api.check("реальный взмах дал BLADE HIT по %s" % name, len(all_hits) > 0,
              "нет `BLADE HIT %s: ...`" % name)
    if not all_hits:
        return None

    zones = [hit["zone"] for hit in all_hits]
    applied_total = sum(hit["applied"] for hit in all_hits)
    api.check("удар по голове дал зону Head", "Head" in zones, "зоны: %s" % zones)
    api.check("удар по ногам дал зону Legs", "Legs" in zones, "зоны: %s" % zones)
    api.check("скорость в каждом ударе выше порога взмаха 2.6 м/с",
              all(hit["speed_mps"] > 2.6 for hit in all_hits),
              [round(hit["speed_mps"], 2) for hit in all_hits])
    api.check("покрытие в каждом ударе больше 5 см",
              all(hit["coverage_cm"] > 5.0 for hit in all_hits),
              [round(hit["coverage_cm"], 1) for hit in all_hits])

    hp_after = _rig.read_targets().get(name, (None, None))[0]
    api.check("HP мишени после ударов прочитан", hp_after is not None, "нет записи %r" % name)
    if hp_after is None:
        return None
    delta = hp_before - hp_after
    api.check("HP упало ровно на сумму applied из BLADE HIT (допуск 1 HP)",
              abs(delta - applied_total) <= 1.0,
              "HP %.0f -> %.0f (дельта %.1f), applied %.2f за %d удар(а)"
              % (hp_before, hp_after, delta, applied_total, len(all_hits)))
    api.shot("damage_smoke_after")
    return {"target": name, "hp_before": hp_before, "hp_after": hp_after,
            "applied": applied_total, "zones": zones}


def main():
    log("damage smoke: модель урона от скорости/покрытия/зоны")
    api.head(0, 0, 160, 0, 0, 0)
    api.wait(0.6)

    formula_checks()
    integration = integration_checks()
    _rig.save_json("damage_smoke", {"integration": integration})


_rig.run(main)