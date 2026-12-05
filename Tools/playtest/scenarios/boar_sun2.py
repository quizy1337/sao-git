# Copyright quizy. Кадр кабана в профиль на солнце: спавн в открытом месте + обход.
#
# Игрок стартует под навесом, поэтому:
#   1) SaoTravel.To уводит его на открытую солнечную площадь;
#   2) SaoBoar.Spawn ставит кабана в 250 см впереди, мозг замораживается;
#   3) игрок переезжает в точку 3/4 (сбоку-сзади), 290 см от кабана, лицом к нему.
# Так кабан стоит сам, а камера смотрит на него в профиль.
#
# Запуск: cd Tools\playtest; .\run_script.ps1 -Script scenarios\boar_sun2.py -TimeoutSec 200

import math
import re

import api
import _rig

STATUS_RE = re.compile(
    r"\[SaoBoar\.Status\] (?P<name>\S+) hp=(?P<hp>[-\d.]+)/(?P<max>[-\d.]+) "
    r"state=(?P<state>\d+) loc=\((?P<x>-?[\d.]+) (?P<y>-?[\d.]+) (?P<z>-?[\d.]+)\)"
    r"(?:.*?)anim=(?P<anim>\S+)/(?P<rate>[\d.]+) skel=(?P<skel>\d+)")
SPAWN_RE = re.compile(r"SaoBoar: spawned (\S+) at \((-?[\d.]+) (-?[\d.]+) (-?[\d.]+)\)")

SPOT = (8100.0, 6800.0, 80.0)     # солнечная открытая площадь восточнее полигона
OFFSET = (-90.0, -330.0)         # сбоку-сзади от кабана: видно морду и бок


def status_of(name, timeout=1.2):
    api.exec_command("SaoBoar.Status")
    for _line, match in _rig.read_lines(STATUS_RE.pattern, timeout, silent=0.4):
        if match.group("name") == name:
            return {"x": float(match.group("x")), "y": float(match.group("y")),
                    "z": float(match.group("z")), "anim": match.group("anim"),
                    "skel": int(match.group("skel")), "state": int(match.group("state"))}
    return None


def main():
    api.exec_command("SaoTravel.To %.0f %.0f %.0f 0" % SPOT)
    api.wait(1.3)

    api.exec_command("SaoBoar.Spawn 450")
    line = api.wait_for(SPAWN_RE.pattern, 1.5)
    api.exec_command("SaoBoar.Freeze 1")
    api.wait(0.2)
    api.check("кабан заспавнен в открытом месте", line is not None)
    if line is None:
        return
    name = SPAWN_RE.search(line).group(1)

    b = status_of(name)
    api.check("скелетный кабан в кадре (skel=1)", bool(b and b["skel"] == 1), "status=%s" % (b,))
    if not b:
        return

    dx, dy = OFFSET
    yaw = math.degrees(math.atan2(-dy, -dx)) % 360.0
    api.exec_command("SaoTravel.To %.0f %.0f %.0f %.0f"
                     % (b["x"] + dx, b["y"] + dy, b["z"] - 60.0, yaw))
    api.wait(1.0)
    api.shot("boar_sun_profile")

    api.head(0.0, 0.0, 0.0, pitch=-6.0, yaw=0.0)
    api.wait(0.4)
    api.shot("boar_sun_profile_down")
    api.head(0.0, 0.0, 0.0, pitch=0.0, yaw=0.0)

    # второй ракурс с другой стороны — на случай, если кабан смотрит в сторону
    api.exec_command("SaoTravel.To %.0f %.0f %.0f %.0f"
                     % (b["x"] + 120.0, b["y"] - 260.0, b["z"] - 60.0,
                        math.degrees(math.atan2(0.0, -1.0)) % 360.0))
    api.wait(1.0)
    api.shot("boar_sun_profile2")


_rig.run(main)
