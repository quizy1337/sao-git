# Copyright quizy. Проверка парирования укуса кабана (2026-12-04):
#   * меч перед мордой в момент укуса -> `[playtest] BOAR PARRY`, урона нет;
#   * глаза после парирования гаснут.
#
# Запуск:
#   cd Tools\playtest
#   .\run_script.ps1 -Script scenarios\boar_parry.py -TimeoutSec 300

import math
import re

import api
import _rig

SPAWN_RE = re.compile(r"SaoBoar: spawned (\S+) at \((-?[\d.]+) (-?[\d.]+) (-?[\d.]+)\)")
STATUS_RE = re.compile(
    r"\[SaoBoar\.Status\] (\S+) hp=([-\d.]+)/([-\d.]+) state=(\d+) "
    r"loc=\((-?[\d.]+) (-?[\d.]+) (-?[\d.]+)\).*?dmg=([-\d.]+) eyes=(\d)")


def read_boar(name, timeout=1.0):
    api.exec_command("SaoBoar.Status")
    for _line, match in _rig.read_lines(STATUS_RE.pattern, timeout, silent=0.3):
        if match.group(1) == name:
            return {
                "hp": float(match.group(2)),
                "max_hp": float(match.group(3)),
                "state": int(match.group(4)),
                "dmg": float(match.group(8)),
                "eyes": int(match.group(9)),
            }
    return {}


def main():
    api.log("=== boar parry: меч перед мордой отбивает укус ===")
    api.head(0, 0, 160, 0, 0, 0)
    api.wait(1.0)

    # Меч в руку заранее: парирование проверяет только лезвие в руке.
    api.exec_command("SaoCombat.Equip R")
    equip = api.wait_for(r"\[SaoCombat\.Equip\] hand=Right grabbed=(\d)", 5.0)
    api.check("меч взят в правую руку", equip is not None and equip.rstrip().endswith("grabbed=1"),
              equip or "нет SaoCombat.Equip")

    api.exec_command("SaoBoar.Spawn 220")
    spawn = api.wait_for(SPAWN_RE.pattern, 3.0)
    api.check("кабан заспавнен для парирования", spawn is not None, spawn or "нет SaoBoar: spawned")
    if spawn is None:
        return
    name = SPAWN_RE.search(spawn).group(1)

    # Замораживаем движение, но не мозг: кабан остаётся в радиусе укуса и атакует.
    api.exec_command("SaoBoar.Freeze %s 1" % name)
    api.wait(0.3)

    boar_actor = next((a for a in _rig.find_actors("SaoBoarCharacter") if a.get_name() == name), None)
    if boar_actor is None:
        api.check("актор кабана найден", False, "нет %s среди SaoBoarCharacter" % name)
        return
    boar_loc = api.actor_location(boar_actor)
    player_loc = api.player_location()
    dx = float(player_loc.x) - float(boar_loc.x)
    dy = float(player_loc.y) - float(boar_loc.y)
    length = math.hypot(dx, dy)
    if length < 1.0:
        api.check("кабан и игрок не в одной точке", False, "length=%.1f" % length)
        return
    dir_x, dir_y = dx / length, dy / length

    # Морда кабана ~80 см от центра капсулы; ставим рукоять на 8 см перед ней.
    muzzle = _rig.Vec3(
        float(boar_loc.x) + dir_x * 88.0,
        float(boar_loc.y) + dir_y * 88.0,
        float(boar_loc.z) - 5.0)
    hand = _rig.to_hand(muzzle)
    api.hand("R", hand[0], hand[1], hand[2], pitch=-90)
    api.wait(0.3)

    hp_before = read_boar(name).get("hp")
    api.check("кабан жив перед укусом", hp_before is not None and hp_before > 0.0,
              "hp=%s" % hp_before)

    parry = api.wait_for(r"\[playtest\] BOAR PARRY", 12.0)
    api.check("укус кабана парирован мечом перед мордой", parry is not None,
              parry or "нет `[playtest] BOAR PARRY` за 12 с (меч не попал в зону морды)")

    if parry is not None:
        api.wait(0.2)
        after = read_boar(name)
        api.check("после парирования глаза кабана погасли", after.get("eyes") == 0,
                  "eyes=%s" % after.get("eyes"))
        api.shot("boar_parry")

    # Убираем кабана, чтобы он не кусал после теста.
    api.exec_command("SaoBoar.Dead %s" % name)
    api.wait(0.5)


_rig.run(main)
