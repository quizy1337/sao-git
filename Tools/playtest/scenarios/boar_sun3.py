# Copyright quizy. Кадр кабана на солнце без телепортов: стоим на месте, кабан
# спавнится в 260 см впереди, мозг сразу замораживается, камера опускается на 12°
# — кабан попадает в центр кадра целиком.
#
#   cd Tools\playtest; .\run_script.ps1 -Script scenarios\boar_sun3.py -TimeoutSec 180

import re

import api
import _rig

STATUS_RE = re.compile(
    r"\[SaoBoar\.Status\] (?P<name>\S+) hp=(?P<hp>[-\d.]+)/(?P<max>[-\d.]+) "
    r"state=(?P<state>\d+) loc=\((?P<x>-?[\d.]+) (?P<y>-?[\d.]+) (?P<z>-?[\d.]+)\)"
    r"(?:.*?)anim=(?P<anim>\S+)/(?P<rate>[\d.]+) skel=(?P<skel>\d+)")
SPAWN_RE = re.compile(r"SaoBoar: spawned (\S+) at \((-?[\d.]+) (-?[\d.]+) (-?[\d.]+)\)")

SPOT = (8100.0, 6800.0, 80.0)


def main():
    api.exec_command("SaoTravel.To %.0f %.0f %.0f 0" % SPOT)
    api.wait(1.3)

    api.exec_command("SaoBoar.Spawn 300")
    line = api.wait_for(SPAWN_RE.pattern, 1.5)
    api.exec_command("SaoBoar.Freeze 1")
    api.check("кабан заспавнен на солнце", line is not None)
    api.wait(0.6)

    api.exec_command("SaoBoar.Status")
    found = {}
    for _line, m in _rig.read_lines(STATUS_RE.pattern, 1.2, silent=0.4):
        found[m.group("name")] = (m.group("anim"), int(m.group("skel")))
    api.log("кабаны: %s" % (found,))

    # камера ниже и с наклоном: кабан (1 м) целиком в центре кадра
    api.head(0.0, 0.0, -55.0, pitch=-8.0, yaw=0.0)
    api.wait(0.6)
    api.shot("boar_sun_shot")
    api.head(0.0, 0.0, -55.0, pitch=-16.0, yaw=0.0)
    api.wait(0.5)
    api.shot("boar_sun_shot_down")
    api.head(0.0, 0.0, 0.0, pitch=0.0, yaw=0.0)


_rig.run(main)
