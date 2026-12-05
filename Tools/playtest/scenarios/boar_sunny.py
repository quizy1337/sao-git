# Copyright quizy. Крупный кадр кабана на солнце (не под навесом) + профиль.
#
# Игрок стартует под навесом полигона, поэтому сначала SaoTravel.To уводит его
# на открытую площадь (рядом с восточным кабаном из карты), затем спавним кабана
# вплотную и снимаем: фронт, профиль (камера вбок), и «живой» кадр в погоне.
#
# Запуск:
#   cd Tools\playtest
#   .\run_script.ps1 -Script scenarios\boar_sunny.py -TimeoutSec 240

import re

import api
import _rig

STATUS_RE = re.compile(
    r"\[SaoBoar\.Status\] (?P<name>\S+) hp=(?P<hp>[-\d.]+)/(?P<max>[-\d.]+) "
    r"state=(?P<state>\d+) loc=\((?P<x>-?[\d.]+) (?P<y>-?[\d.]+) (?P<z>-?[\d.]+)\)"
    r"(?:.*?)anim=(?P<anim>\S+)/(?P<rate>[\d.]+) skel=(?P<skel>\d+)")
SPAWN_RE = re.compile(r"SaoBoar: spawned (\S+) at \((-?[\d.]+) (-?[\d.]+) (-?[\d.]+)\)")

# Смотрим на восточного кабана из карты SaoBoar_Plaza_East (8400, 6800).
SPOT = (8100.0, 6800.0, 80.0)
YAW = 0.0


def status_of(name, timeout=1.2):
    api.exec_command("SaoBoar.Status")
    for _line, match in _rig.read_lines(STATUS_RE.pattern, timeout, silent=0.4):
        if match.group("name") == name:
            return {"anim": match.group("anim"), "skel": int(match.group("skel")),
                    "state": int(match.group("state"))}
    return None


def main():
    api.exec_command("SaoTravel.To %.0f %.0f %.0f %.0f" % (SPOT[0], SPOT[1], SPOT[2], YAW))
    api.wait(1.6)
    api.check("игрок переехал на открытую площадь", True,
              "SaoTravel.To %.0f %.0f %.0f yaw=%.0f" % (SPOT[0], SPOT[1], SPOT[2], YAW))

    api.exec_command("SaoBoar.Spawn 420")
    line = api.wait_for(SPAWN_RE.pattern, 3.0)
    api.check("кабан заспавнен рядом", line is not None)
    if line is None:
        return
    name = SPAWN_RE.search(line).group(1)

    api.exec_command("SaoBoar.Freeze 1")
    api.wait(0.7)
    st = status_of(name)
    api.check("скелетный кабан на месте (skel=1)", bool(st and st["skel"] == 1), "status=%s" % (st,))
    api.log("клип: %s" % (st["anim"] if st else "?"))
    api.shot("boar_sunny_front")
    api.head(0.0, 0.0, 0.0, pitch=-14.0, yaw=0.0)
    api.wait(0.4)
    api.shot("boar_sunny_down")
    api.head(0.0, 0.0, 0.0, pitch=0.0, yaw=0.0)

    # камера вбок на 140 см — кабан в профиль, видно морду и ноги
    api.head(0.0, 140.0, 0.0, pitch=0.0, yaw=-18.0)
    api.wait(0.5)
    api.shot("boar_sunny_side")
    api.head(0.0, -140.0, 0.0, pitch=0.0, yaw=18.0)
    api.wait(0.5)
    api.shot("boar_sunny_side2")
    api.head(0.0, 0.0, 0.0, pitch=0.0, yaw=0.0)

    # разморозка: кабан идёт на игрока — «живой» кадр с анимацией
    api.exec_command("SaoBoar.Freeze 0")
    api.wait(0.9)
    st = status_of(name)
    api.log("после разморозки: anim=%s state=%d" % (st["anim"] if st else "?", st["state"] if st else -1))
    api.shot("boar_sunny_chase")


_rig.run(main)
