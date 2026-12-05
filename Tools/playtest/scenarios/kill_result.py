# Copyright quizy. Сценарий: уведомление «Result» (Exp / Col / Items) при убийстве моба.
#
# Что проверяет:
#   1. Команда SaoKillResultTest показывает окно Result (visible=1, exp=352, col=180, items=1)
#      и снимает кадр `kill_result_test` для визуальной проверки.
#   2. SaoKillResultHide немедленно скрывает окно (visible=0).
#   3. Убийство реального кабана (ASaoBoarCharacter): во время фазы Lag окно ещё НЕ появляется,
#      а в момент распада на осколки (после ~1.6 с) автоматически появляется Result
#      перед глазами игрока; снимаем кадр `kill_result_boar`.
#   4. После окончания времени показа (~4.1 с) окно само скрывается (visible=0).
#
# Запуск:
#   cd Tools\playtest
#   .\run_script.ps1 -Script scenarios\kill_result.py -TimeoutSec 240

import re
import time

import api
import _rig


STATUS_RE = re.compile(
    r"\[SaoKillResult\.Status\] visible=(\d+) dist=([\d.]+)cm rem=([\d.]+)s exp=(\d+) col=(\d+) items=(\d+)"
)
SHOWN_RE = re.compile(
    r"\[SaoKillResult\] shown mob=(\S+) exp=(\d+) col=(\d+) items=(\d+) dist=([\d.]+)cm"
)


def read_status(timeout=2.0):
    api.exec_command("SaoKillResultStatus")
    line = api.wait_for(STATUS_RE.pattern, timeout)
    if not line:
        return None
    m = STATUS_RE.search(line)
    if not m:
        return None
    return {
        "visible": int(m.group(1)),
        "dist": float(m.group(2)),
        "rem": float(m.group(3)),
        "exp": int(m.group(4)),
        "col": int(m.group(5)),
        "items": int(m.group(6)),
    }


def main():
    api.log("=== kill_result: уведомление Result при убийстве моба ===")
    api.head(0, 0, 160, 0, 0, 0)
    api.wait(0.8)

    # 1. Тестовый показ окна Result.
    api.exec_command("SaoKillResultTest 352 180 1")
    shown = api.wait_for(SHOWN_RE.pattern, 3.0)
    api.check("SaoKillResultTest вывел лог shown", shown is not None, str(shown))
    api.wait(0.35)
    st = read_status()
    api.check("окно Result видимо (visible=1)", st is not None and st["visible"] == 1, str(st))
    if st:
        api.check("значения Exp=352, Col=180, Items=1",
                  st["exp"] == 352 and st["col"] == 180 and st["items"] == 1, str(st))
        api.check("дистанция перед глазами (50..160 см)",
                  50.0 <= st["dist"] <= 160.0, str(st))

    api.shot("kill_result_test")
    api.wait(0.2)

    # 2. Скрытие по команде.
    api.exec_command("SaoKillResultHide")
    api.wait(0.2)
    st_hidden = read_status()
    api.check("SaoKillResultHide скрыл окно (visible=0)",
              st_hidden is not None and st_hidden["visible"] == 0, str(st_hidden))

    # 3. Убийство реального кабана: ждём фазы Lag -> Shatter -> автоматический Result.
    api.exec_command("SaoBoar.Spawn 320")
    spawned = api.wait_for(r"SaoBoar: spawned (\S+)", 3.0)
    api.check("кабан заспавнен перед игроком", spawned is not None, str(spawned))
    api.wait(0.4)
    api.exec_command("SaoBoar.Freeze")
    api.wait(0.2)

    api.exec_command("SaoBoar.Dead")
    death_line = api.wait_for(r"убит \(", 3.0)
    api.check("кабан перешёл в смерть", death_line is not None, str(death_line))
    t_dead = time.monotonic()

    # На фазе Lag (~0.35 с после смерти) окно Result ещё не должно появляться.
    api.wait(0.35)
    st_lag = read_status()
    api.check("на фазе Lag окно Result ещё скрыто (visible=0)",
              st_lag is not None and st_lag["visible"] == 0, str(st_lag))

    # Ждём распада на осколки (Lag 1.0 + Glitch 0.6 = 1.6 с -> ждём до +2.1 с от смерти).
    rem = (t_dead + 2.0) - time.monotonic()
    if rem > 0.0:
        api.wait(rem)

    shown_boar = api.wait_for(SHOWN_RE.pattern, 2.0)
    api.check("после распада кабана показалось окно Result",
              shown_boar is not None, str(shown_boar))
    st_boar = read_status()
    api.check("Result после убийства кабана видим (visible=1)",
              st_boar is not None and st_boar["visible"] == 1, str(st_boar))
    if st_boar:
        api.check("награда кабана Exp=352, Col=180, Items=1",
                  st_boar["exp"] == 352 and st_boar["col"] == 180 and st_boar["items"] == 1,
                  str(st_boar))

    api.shot("kill_result_boar")

    # 4. Автоматическое исчезновение после DisplayDuration + FadeOut (~4.1 с от показа).
    api.wait(4.4)
    st_auto_hide = read_status()
    api.check("окно Result само исчезло после показа (visible=0)",
              st_auto_hide is not None and st_auto_hide["visible"] == 0, str(st_auto_hide))

    # 5. Реальное убийство кабана ударом меча (Killer = ASaoWeaponActor, KillerController = PC).
    api.exec_command("SaoHpSet 100")
    api.exec_command("SaoCombat.Equip R")
    api.wait_for(r"SaoCombat\.Equip\] hand=", 5.0)
    api.exec_command("SaoWeapons.Equip BlackIron")
    api.wait(0.3)

    # Поворачиваем голову в сторону (yaw +90), чтобы первый респавнувшийся кабан не мешал.
    api.head(0, 0, 160, 0, 90, 0)
    api.wait(0.3)

    api.exec_command("SaoBoar.Spawn 100")
    spawned2 = api.wait_for(r"SaoBoar: spawned (\S+)", 3.0)
    api.check("второй кабан заспавнен рядом для удара мечом", spawned2 is not None, str(spawned2))
    if spawned2:
        boar2_name = re.search(r"SaoBoar: spawned (\S+)", spawned2).group(1)
        api.exec_command("SaoBoar.Freeze %s 1" % boar2_name)
        api.wait(0.2)

        boar2_actor = None
        for a in _rig.find_actors("SaoBoarCharacter"):
            if a and a.get_name() == boar2_name:
                boar2_actor = a
                break
        api.check("найден актор второго кабана", boar2_actor is not None, boar2_name)

        if boar2_actor is not None:
            # Бьём мечом поперёк кабана, пока HP не дойдёт до 0 (подлечивая игрока от укусов).
            killed_by_sword = False
            for attempt in range(12):
                api.exec_command("SaoHpSet 100")
                loc = api.actor_location(boar2_actor)
                hand = _rig.to_hand(loc)
                api.hand("R", hand[0] - 25.0, hand[1] + 75.0, 95.0, pitch=-10)
                api.wait(0.22)
                api.curve("R", (hand[0] - 10.0, hand[1] - 75.0, 95.0), duration=0.14, pitch=-10)
                if api.wait_for(r"%s убит \(" % re.escape(boar2_name), 0.35):
                    killed_by_sword = True
                    break

            api.check("второй кабан убит ударами меча", killed_by_sword, boar2_name)
            if killed_by_sword:
                shown_sword = api.wait_for(SHOWN_RE.pattern, 3.0)
                api.check("после убийства мечом показалось окно Result",
                          shown_sword is not None and (boar2_name in shown_sword), str(shown_sword))
                st_sword = read_status()
                api.check("Result после убийства мечом видим (visible=1)",
                          st_sword is not None and st_sword["visible"] == 1, str(st_sword))


_rig.run(main)
