# Copyright quizy. Кадр «кабан на солнце в профиль»: смотрим на кабана ИЗ КАРТЫ.
#
# Игрок стартует под навесом, поэтому скрипт:
#   1) читает SaoBoar.Status и находит кабана, размещённого на карте
#      (SaoBoar_Plaza_East / _West) — он уже стоит на солнце на площади;
#   2) телепортирует игрока на 380 см западнее него, лицом на восток;
#   3) снимает кадр, потом чуть опускает взгляд.
#
# Запуск:
#   cd Tools\playtest
#   .\run_script.ps1 -Script scenarios\boar_plaza.py -TimeoutSec 240

import re

import api
import _rig

STATUS_RE = re.compile(
    r"\[SaoBoar\.Status\] (?P<name>\S+) hp=(?P<hp>[-\d.]+)/(?P<max>[-\d.]+) "
    r"state=(?P<state>\d+) loc=\((?P<x>-?[\d.]+) (?P<y>-?[\d.]+) (?P<z>-?[\d.]+)\)"
    r"(?:.*?)anim=(?P<anim>\S+)/(?P<rate>[\d.]+) skel=(?P<skel>\d+)")

DIST_CM = 320.0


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


def main():
    found = boars()
    api.check("в мире есть кабаны", bool(found), "найдено: %s" % (list(found),))
    if not found:
        return

    # приоритет — кабан, сохранённый в карте (он стоит на площади)
    placed = [n for n in found if n.startswith("SaoBoar_Plaza")]
    name = sorted(placed)[0] if placed else sorted(found)[0]
    b = found[name]
    api.log("кабан из карты: %s в (%.0f %.0f %.0f), клип %s, skel=%d"
            % (name, b["x"], b["y"], b["z"], b["anim"], b["skel"]))
    api.check("у кабана из карты скелетный меш", b["skel"] == 1, "skel=%d" % b["skel"])

    ground_z = b["z"] - 60.0
    # замораживаем мозг ДО телепорта: иначе кабан за 1.6 с ожидания
    # успевает добежать в упор (380 см/с), и в кадре остаётся его макушка.
    api.exec_command("SaoBoar.Freeze 1")
    api.wait(0.5)
    api.exec_command("SaoTravel.To %.0f %.0f %.0f 0" % (b["x"] - DIST_CM, b["y"], ground_z))
    api.wait(0.9)
    api.shot("boar_plaza_side")

    api.head(0.0, 0.0, 0.0, pitch=-12.0, yaw=0.0)
    api.wait(0.4)
    api.shot("boar_plaza_side_down")
    api.head(0.0, 0.0, 0.0, pitch=0.0, yaw=0.0)

    # разморозка: кабан идёт на игрока — живой кадр
    api.exec_command("SaoBoar.Freeze 0")
    api.wait(0.8)
    again = boars()
    if name in again:
        api.log("через 1.2 с: клип %s state=%d" % (again[name]["anim"], again[name]["state"]))
    api.shot("boar_plaza_approach")


_rig.run(main)
