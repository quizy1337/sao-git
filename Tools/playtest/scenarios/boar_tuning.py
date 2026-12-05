# Copyright quizy. Проверка новых чисел боя (2026-12-04):
#   * игрок стартует с мечом в ножнах (инвентарь), а не на столе;
#   * базовый урон меча 25;
#   * HP игрока 250;
#   * HP кабана 150, урон укуса 25;
#   * красные глаза кабана включаются и видны на скриншоте.
#
# Запуск:
#   cd Tools\playtest
#   .\run_script.ps1 -Script scenarios\boar_tuning.py -TimeoutSec 300

import re

import api
import _rig

SPAWN_RE = re.compile(r"SaoBoar: spawned (\S+) at \((-?[\d.]+) (-?[\d.]+) (-?[\d.]+)\)")
STATUS_RE = re.compile(
    r"\[SaoBoar\.Status\] (\S+) hp=([-\d.]+)/([-\d.]+) state=(\d+) "
    r"loc=\((-?[\d.]+) (-?[\d.]+) (-?[\d.]+)\).*?"
    r"dmg=([-\d.]+) eyes=(\d)")


def read_boars(timeout=1.2):
    api.exec_command("SaoBoar.Status")
    found = {}
    for _line, match in _rig.read_lines(STATUS_RE.pattern, timeout, silent=0.4):
        found[match.group(1)] = {
            "hp": float(match.group(2)),
            "max_hp": float(match.group(3)),
            "state": int(match.group(4)),
            "dmg": float(match.group(8)),
            "eyes": int(match.group(9)),
        }
    return found


def main():
    api.log("=== boar tuning: HP, урон, стартовый меч, глаза ===")
    api.head(0, 0, 160, 0, 0, 0)
    api.wait(1.0)

    # 1. Стартовый меч лежит в ножнах, а не на столе.
    api.exec_command("SaoScabbard.Status")
    scabbard = api.wait_for(
        r"\[SaoScabbard\.Status\] occupied=(\d) sheathing=(\d) progress=([\d.]+).*held=(\d)", 3.0)
    api.check("стартовый меч в ножнах (инвентарь), не в руке",
              scabbard is not None and "occupied=1" in scabbard and scabbard.rstrip().endswith("held=0"),
              scabbard or "нет SaoScabbard.Status")

    # 2. Базовый урон стартового меча 25.
    api.exec_command("SaoCombat.Status")
    weapon = api.wait_for(
        r"\[SaoCombat\.Status\] weapon=(\S+) held=(\d) hand=(\S+) baseDamage=([\d.]+)", 3.0)
    weapon_damage = None
    if weapon is not None:
        match = re.search(r"baseDamage=([\d.]+)", weapon)
        if match:
            weapon_damage = float(match.group(1))
    api.check("стартовый меч AnnealBlade: базовый урон 25",
              weapon_damage is not None and abs(weapon_damage - 25.0) <= 0.01,
              weapon or "нет SaoCombat.Status")

    # 3. HP игрока 250.
    api.exec_command("SaoHpDamage 0")
    hp_line = api.wait_for(r"SaoHpDamage 0\.0 \(applied 0\.0\) -> ([\d.]+)/([\d.]+)", 3.0)
    player_max = None
    if hp_line is not None:
        match = re.search(r"-> ([\d.]+)/([\d.]+)", hp_line)
        if match:
            player_max = float(match.group(2))
    api.check("HP игрока 250", player_max is not None and abs(player_max - 250.0) <= 0.01,
              hp_line or "нет SaoHpDamage")

    # 4. Кабан: 150 HP и 25 урона.
    api.exec_command("SaoBoar.Spawn 150")
    spawn = api.wait_for(SPAWN_RE.pattern, 3.0)
    api.check("кабан заспавнен", spawn is not None, spawn or "нет SaoBoar: spawned")
    name = SPAWN_RE.search(spawn).group(1) if spawn else None

    if name:
        boars = read_boars()
        state = boars.get(name, {})
        api.check("HP кабана 150", abs(state.get("max_hp", -1.0) - 150.0) <= 0.01,
                  "max_hp=%s" % state.get("max_hp"))
        api.check("урон укуса кабана 25", abs(state.get("dmg", -1.0) - 25.0) <= 0.01,
                  "dmg=%s" % state.get("dmg"))

        # 5. Красные глаза: принудительно зажечь и снять кадр с обзором морды.
        api.exec_command("SaoBoar.Freeze %s 1" % name)
        api.head(0, 0, 125, pitch=-20)
        api.wait(0.3)
        api.exec_command("SaoBoar.EyeGlow 1 %s" % name)
        glow = api.wait_for(r"\[SaoBoar\.EyeGlow\] name=(\S+) eyes=(\d)", 3.0)
        api.check("глаза кабана зажигаются", glow is not None and glow.rstrip().endswith("eyes=1"),
                  glow or "нет SaoBoar.EyeGlow")
        api.wait(0.3)
        api.shot("boar_eyes_glow")
        api.head(0, 0, 160, 0, 0, 0)
        api.exec_command("SaoBoar.EyeGlow 0 %s" % name)
        api.wait(0.2)

        # 6. Укус без парирования: 25 урона в HP игрока.
        api.exec_command("SaoBoar.Freeze %s 0" % name)
        bite = api.wait_for(r"кусает .*: 25 урона \(применено 25\.0\)", 15.0)
        api.check("укус кабана наносит ровно 25", bite is not None,
                  bite or "нет строки `кусает ...: 25 урона`")

        api.exec_command("SaoHpDamage 0")
        hp_line = api.wait_for(r"SaoHpDamage 0\.0 \(applied 0\.0\) -> ([\d.]+)/([\d.]+)", 3.0)
        player_hp = None
        if hp_line is not None:
            match = re.search(r"-> ([\d.]+)/([\d.]+)", hp_line)
            if match:
                player_hp = float(match.group(1))
        api.check("HP игрока уменьшилось на 25 за укус (один или два до замера)",
                  player_hp is not None and (abs(player_hp - 225.0) <= 0.5 or abs(player_hp - 200.0) <= 0.5),
                  hp_line or "нет SaoHpDamage")

    api.shot("boar_tuning_final")


_rig.run(main)
