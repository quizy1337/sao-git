# Copyright quizy. Кадр кабана СБОКУ на солнце: обходим его по четырём сторонам.
#
# Кабан из карты стоит на площади и смотрит туда, откуда раньше был игрок, —
# поэтому скрипт сам не угадывает ракурс, а делает четыре кадра с четырёх сторон
# (север/восток/юг/запад, 300 см от кабана, лицом к нему) и один снизу.
# Годится тот, где видно морду в профиль, клыки и шерсть.
#
# Запуск:
#   cd Tools\playtest
#   .\run_script.ps1 -Script scenarios\boar_side.py -TimeoutSec 300

import re

import api
import _rig

STATUS_RE = re.compile(
    r"\[SaoBoar\.Status\] (?P<name>\S+) hp=(?P<hp>[-\d.]+)/(?P<max>[-\d.]+) "
    r"state=(?P<state>\d+) loc=\((?P<x>-?[\d.]+) (?P<y>-?[\d.]+) (?P<z>-?[\d.]+)\)"
    r"(?:.*?)anim=(?P<anim>\S+)/(?P<rate>[\d.]+) skel=(?P<skel>\d+)")

DIST_CM = 300.0


def boars(timeout=1.5):
    api.exec_command("SaoBoar.Status")
    out = {}
    for _line, match in _rig.read_lines(STATUS_RE.pattern, timeout, silent=0.4):
        out[match.group("name")] = {
            "x": float(match.group("x")), "y": float(match.group("y")),
            "z": float(match.group("z")), "state": int(match.group("state")),
            "anim": match.group("anim"), "skel": int(match.group("skel")),
        }
    return out


def look_from(b, dx, dy, tag):
    """Встать в (x+dx, y+dy) и смотреть на кабана.

    UE: X вперёд, Y вправо, yaw 0 = +X, yaw 90 = +Y. Вектор на кабана из точки
    камеры — (-dx, -dy), значит yaw = atan2(-dy, -dx).
    """
    import math
    yaw = math.degrees(math.atan2(-dy, -dx)) % 360.0
    api.exec_command("SaoTravel.To %.0f %.0f %.0f %.0f"
                     % (b["x"] + dx, b["y"] + dy, b["z"] - 60.0, yaw))
    api.wait(0.9)
    api.shot("boar_side_" + tag)


def main():
    found = boars()
    api.check("в мире есть кабаны", bool(found), "найдено: %s" % (list(found),))
    if not found:
        return
    placed = [n for n in found if n.startswith("SaoBoar")]
    name = sorted(placed)[0] if placed else sorted(found)[0]
    b = found[name]
    api.log("кабан: %s в (%.0f %.0f %.0f), клип %s, skel=%d"
            % (name, b["x"], b["y"], b["z"], b["anim"], b["skel"]))
    api.check("скелетный меш у кабана из карты", b["skel"] == 1, "skel=%d" % b["skel"])

    # заморозить ДО обхода, иначе кабан уходит из кадра вслед за игроком
    api.exec_command("SaoBoar.Freeze 1")
    api.wait(0.5)

    look_from(b, 0.0, -DIST_CM, "south")
    look_from(b, DIST_CM, 0.0, "east")
    look_from(b, 0.0, DIST_CM, "north")
    look_from(b, -DIST_CM, 0.0, "west")

    # тот же кадр, но чуть ниже — «в глаза», видно морду и клыки
    api.head(0.0, 0.0, 0.0, pitch=-8.0, yaw=0.0)
    api.wait(0.4)
    api.shot("boar_side_close")
    api.head(0.0, 0.0, 0.0, pitch=0.0, yaw=0.0)

    api.exec_command("SaoBoar.Freeze 0")


_rig.run(main)