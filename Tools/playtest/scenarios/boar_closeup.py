# Copyright quizy. Крупный кадр кабана вблизи: текстура, материал, силуэт.
#
# Что доказывает:
#   * кабан читается моделью с текстурой (не чёрный силуэт и не Default Material);
#   * скелетный меш видим и анимирован (в статусе skel=1 и имя клипа);
#   * видно ориентацию: морда должна смотреть НА игрока.
#
# Запуск:
#   cd Tools\playtest
#   .\run_script.ps1 -Script scenarios\boar_closeup.py -TimeoutSec 300

import re

import api
import _rig

STATUS_RE = re.compile(
    r"\[SaoBoar\.Status\] (?P<name>\S+) hp=(?P<hp>[-\d.]+)/(?P<max>[-\d.]+) "
    r"state=(?P<state>\d+) loc=\((?P<x>-?[\d.]+) (?P<y>-?[\d.]+) (?P<z>-?[\d.]+)\)"
    r"(?:.*?)anim=(?P<anim>\S+)/(?P<rate>[\d.]+) skel=(?P<skel>\d+)")
SPAWN_RE = re.compile(r"SaoBoar: spawned (\S+) at \((-?[\d.]+) (-?[\d.]+) (-?[\d.]+)\)")


def status_of(name, timeout=1.2):
    api.exec_command("SaoBoar.Status")
    for _line, match in _rig.read_lines(STATUS_RE.pattern, timeout, silent=0.4):
        if match.group("name") == name:
            return {"anim": match.group("anim"), "skel": int(match.group("skel")),
                    "state": int(match.group("state"))}
    return None


def main():
    # 250 см — кабан целиком в кадре, детали текстуры ещё читаются
    api.exec_command("SaoBoar.Spawn 180")
    line = api.wait_for(SPAWN_RE.pattern, 3.0)
    api.check("кабан заспавнен вплотную", line is not None)
    if line is None:
        return
    name = SPAWN_RE.search(line).group(1)

    api.exec_command("SaoBoar.Freeze 1")
    api.wait(0.6)
    st = status_of(name)
    api.check("скелетный меш видим (skel=1)", bool(st and st["skel"] == 1), "status=%s" % (st,))
    api.log("клип: %s" % (st["anim"] if st else "?"))

    # смотрим чуть вниз: кабан низкий, маркер не должен закрывать корпус
    api.wait(0.3)
    api.shot("boar_closeup_front")








_rig.run(main)
