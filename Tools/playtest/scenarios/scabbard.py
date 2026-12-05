# Copyright quizy. Сценарий: ножны на спине (за правым плечом), воронка, плавный заход, звук и доставание.
#
# Запуск:
#   cd Tools\playtest
#   .\run_script.ps1 -Script scenarios\scabbard.py -TimeoutSec 180

import re

import unreal
import api
import _rig


def get_scabbard_status():
    api.exec_command("SaoScabbard.Status")
    # Якоримся на начало строки движка, чтобы не поймать эхо из `[playtest] PASS ...`.
    line = api.wait_for(r"^\[\d{4}\.\d{2}\.\d{2}-[^\]]+\]\[\s*\d+\]LogSaoCombatConsole: Display: \[SaoScabbard\.Status\]", 3.0) or ""
    idx = line.find("[SaoScabbard.Status]")
    return line[idx:] if idx >= 0 else line


def parse_int(line, key, default=-1):
    m = re.search(r"%s=(\d+)" % key, line)
    return int(m.group(1)) if m else default


def parse_float(line, key, default=-1.0):
    m = re.search(r"%s=([\d.]+)" % key, line)
    return float(m.group(1)) if m else default


def take_back_shot(shot_name):
    """Временно замораживаем ножны на месте и отводим камеру назад-вправо, чтобы увидеть посадку меча."""
    def _freeze(enable_tick):
        pawn = unreal.PlaytestRigLibrary.get_player_pawn()
        if not pawn:
            return False
        scabs = unreal.GameplayStatics.get_all_actors_of_class(pawn, unreal.SaoScabbardActor)
        if not scabs:
            return False
        scabs[0].set_actor_tick_enabled(enable_tick)
        return True

    froze = api._call(_freeze, False)
    if froze:
        api.head(-110, 45, 155, -10, -20, 0)
        api.wait(0.35)
        api.shot(shot_name)
        api.wait(0.15)
        api.head(0, 0, 160, 0, 0, 0)
        api._call(_freeze, True)
        api.wait(0.2)


def main():
    api.human(False)
    api.head(0, 0, 160, 0, 0, 0)
    api.wait(0.5)

    # 1. Встроенный C++ самотест ножен и воронки.
    api.exec_command("SaoScabbard.SelfTest")
    selftest = api.wait_for(r"\]LogSaoCombatConsole: Display: \[SaoScabbard\.SelfTest\] PASS \d+ FAIL \d+", 5.0) or ""
    api.check("SaoScabbard.SelfTest без FAIL", "FAIL 0" in selftest, selftest)

    # 2. Берём меч в правую руку и отпускаем СПЕРЕДИ — воронка не должна сработать.
    api.grip("R", 1.0)
    api.wait(0.15)
    api.exec_command("SaoCombat.Equip R")
    api.wait(0.2)
    api.exec_command("Playtest.Hand R 40 20 120 0 0 0")
    api.wait(0.2)
    api.grip("R", 0.0)
    api.wait(0.25)
    st_front = get_scabbard_status()
    api.check("спереди меч не убирается в ножны",
              parse_int(st_front, "occupied") == 0 and parse_int(st_front, "sheathing") == 0,
              st_front)

    # 3. Берём меч, заводим за правое плечо в воронку и отпускаем грип.
    api.grip("R", 1.0)
    api.wait(0.15)
    api.exec_command("SaoCombat.Equip R")
    api.wait(0.2)
    api.exec_command("Playtest.Hand R -18 22 155 -55 -110 0")
    api.wait(0.25)
    st_funnel = get_scabbard_status()
    api.check("меч за правым плечом попал в воронку",
              parse_int(st_funnel, "inFunnel") == 1 and parse_int(st_funnel, "held") == 1,
              st_funnel)

    # Отпускаем грип -> должен начаться ПЛАВНЫЙ заход (не телепорт!).
    api.grip("R", 0.0)
    api.wait(0.08)
    st_mid = get_scabbard_status()
    api.check("после отпускания идёт плавный заход (не телепорт)",
              parse_int(st_mid, "sheathing") == 1 and parse_float(st_mid, "progress") < 1.0,
              st_mid)

    # Ждём завершения захода по воронке.
    api.wait(0.65)
    st_seated = get_scabbard_status()
    api.check("меч полностью убран в ножны",
              parse_int(st_seated, "occupied") == 1 and parse_int(st_seated, "sheathing") == 0 and parse_int(st_seated, "held") == 0,
              st_seated)

    # Уводим пустую руку вперёд, чтобы не загораживала ножны на снимке, затем снимаем со спины.
    api.exec_command("Playtest.Hand R 30 25 115 0 0 0")
    api.wait(0.2)
    take_back_shot("scabbard_seated")

    # 4. Закидываем пустую руку за правое плечо и жмём грип -> достаём меч!
    api.exec_command("Playtest.Hand R -18 22 155 0 0 0")
    api.wait(0.2)
    api.grip("R", 1.0)
    api.wait(0.25)
    st_drawn = get_scabbard_status()
    api.check("меч вынут из ножен за правым плечом",
              parse_int(st_drawn, "occupied") == 0 and parse_int(st_drawn, "held") == 1,
              st_drawn)

    # 5. Поворачиваем голову на 90° вправо — ножны должны повернуться вместе со спиной.
    api.head(0, 0, 160, 0, 90, 0)
    api.wait(0.25)
    # При yaw=90° «вперёд» = +Y, «вправо» = -X, значит за правым плечом = (-22, -18, 155).
    api.exec_command("Playtest.Hand R -22 -18 155 -55 -20 0")
    api.wait(0.25)
    st_rot_funnel = get_scabbard_status()
    api.check("после поворота на 90° воронка за правым плечом",
              parse_int(st_rot_funnel, "inFunnel") == 1,
              st_rot_funnel)

    api.grip("R", 0.0)
    api.wait(0.65)
    st_rot_seated = get_scabbard_status()
    api.check("после поворота меч снова убран в ножны",
              parse_int(st_rot_seated, "occupied") == 1 and parse_int(st_rot_seated, "sheathing") == 0,
              st_rot_seated)

    api.finish()


_rig.run(main)
