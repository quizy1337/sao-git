# Дрейф HUD при взгляде вверх/вниз.
#
# Требование quizy (2026-11-22): плашка HP жёстко привязана к камере — смотришь
# вверх, вниз или вбок, а она стоит в одном и том же месте кадра.
#
# Контракт жёсткой привязки ровно два числа и одно имя, их и проверяем:
#   * parent=VRCamera — виджет висит на КАМЕРЕ, к позе которой движок применяет
#     позу шлема в конце кадра; значит, наследует её в том же кадре;
#   * rel=(x,y,z) — относительная поза виджета; если она не меняется при
#     наклоне головы, место в кадре не меняется по определению.
# `SaoHudStatus` печатает и то, и другое — отсюда берём факты.
#
# HUD_MODE=float — включить старое «плавание» (SaoHudFloat 1): тогда плашку
# двигают в мировых координатах, relative-поза при наклоне уезжает, и проверка
# падает — это и есть дефект, который видел quizy.
import os
import re

import api

MODE = os.environ.get("HUD_MODE", "rigid").strip().lower()

STATUS_RX = re.compile(
    r"float=(\d) .*parent=(\S+) rel=\((-?\d+\.\d+),(-?\d+\.\d+),(-?\d+\.\d+)\)")

PITCHES = (-45, 0, 45)
MAX_REL_SHIFT_CM = 0.05


def status():
    api.exec_command("SaoHudStatus")
    line = api.wait_for(r"HUD status: .*parent=", timeout=3.0)
    if line is None:
        return None
    match = STATUS_RX.search(line)
    if match is None:
        return None
    return {
        "float": match.group(1),
        "parent": match.group(2),
        "rel": tuple(float(match.group(i)) for i in (3, 4, 5)),
    }


def main():
    api.wait(1.0)
    api.log("[hud-drift] режим: %s" % MODE)
    if MODE == "float":
        # Старое поведение: плашка догоняет шлем с демпфированием.
        api.exec_command("SaoHudFloat 1")
        api.wait(0.6)

    samples = []
    for pitch in PITCHES:
        api.head(0, 0, 160, pitch, 0, 0)
        api.wait(1.2)
        snap = status()
        api.log("[hud-drift] pitch=%+d -> %s" % (pitch, snap))
        samples.append(snap)
        api.shot("hud_pitch_%+d" % pitch)
        api.wait(0.2)

    api.check("SaoHudStatus отвечает", all(s is not None for s in samples),
              "строки HUD status в логе")
    if any(s is None for s in samples):
        api.finish()
        return

    api.check("плашка привязана к камере (parent=VRCamera)",
              all(s["parent"] == "VRCamera" for s in samples),
              "parent=%s" % sorted({s["parent"] for s in samples}))

    floats = {s["float"] for s in samples}
    api.check("режим плавания выключен (float=0)", floats == {"0"},
              "float=%s" % sorted(floats))

    spans = [max(s["rel"][axis] for s in samples) - min(s["rel"][axis] for s in samples)
             for axis in range(3)]
    api.check("относительная поза не зависит от наклона головы", max(spans) <= MAX_REL_SHIFT_CM,
              "rel=(%.1f,%.1f,%.1f), разброс по осям=%s см (лимит %.2f)" % (
                  samples[0]["rel"][0], samples[0]["rel"][1], samples[0]["rel"][2],
                  ["%.3f" % v for v in spans], MAX_REL_SHIFT_CM))

    api.finish()


main()