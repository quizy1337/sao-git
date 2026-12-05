# Copyright quizy. Сценарий: ромбы враждебности (+40% размер и подняты НАД противниками).
#
# Запуск:
#   cd Tools\playtest
#   .\run_script.ps1 -Script scenarios\hostility_markers.py -TimeoutSec 180

import unreal
import api
import _rig


def inspect_markers():
    def _read():
        pawn = unreal.PlaytestRigLibrary.get_player_pawn()
        if not pawn:
            return []
        out = []
        for cls in (unreal.SaoTargetDummy, unreal.SaoBoarCharacter, unreal.SaoMobCharacter, unreal.SaoHostilityCharacter):
            for actor in unreal.GameplayStatics.get_all_actors_of_class(pawn, cls):
                if actor == pawn:
                    continue
                marker = actor.get_component_by_class(unreal.SaoHostilityMarkerComponent)
                cap = actor.get_component_by_class(unreal.CapsuleComponent)
                if not marker or not cap:
                    continue
                size = marker.get_marker_size_cm()
                mloc = marker.get_world_location()
                cloc = cap.get_world_location()
                cap_top = float(cloc.z) + float(cap.get_scaled_capsule_half_height())
                bottom_tip = float(mloc.z) - float(size.y) * 0.5
                out.append({
                    "name": actor.get_name(),
                    "cls": actor.get_class().get_name(),
                    "w": round(float(size.x), 2),
                    "h": round(float(size.y), 2),
                    "markerZ": round(float(mloc.z), 2),
                    "bottomZ": round(bottom_tip, 2),
                    "capTopZ": round(cap_top, 2),
                    "gapAboveCap": round(bottom_tip - cap_top, 2),
                    "visible": bool(marker.is_visible()),
                })
        return out

    return api._call(_read) or []


def main():
    api.human(False)
    api.head(0, 0, 160, 0, 0, 0)
    api.wait(0.5)

    # 1. Спавним мишень и кабана перед игроком для замера и кадра.
    api.exec_command("SaoTarget.Spawn 240")
    api.wait(0.3)
    api.exec_command("SaoBoar.Spawn 260")
    api.wait(0.5)

    rows = inspect_markers()
    for r in rows:
        api.log("marker: %s" % r)

    dummies = [r for r in rows if r["cls"] == "SaoTargetDummy"]
    boars = [r for r in rows if r["cls"] == "SaoBoarCharacter"]

    api.check("найдена мишень с ромбом", len(dummies) >= 1, str(dummies))
    if dummies:
        d = dummies[0]
        api.check("ромб мишени увеличен на ~40% (ширина >= 25 см)", d["w"] >= 25.0, str(d))
        api.check("ромб мишени парит НАД грушей (gapAboveCap >= 15 см)", d["gapAboveCap"] >= 15.0, str(d))

    api.check("найден кабан с ромбом", len(boars) >= 1, str(boars))
    if boars:
        b = boars[0]
        api.check("ромб кабана увеличен на ~40% (ширина >= 18.5 см)", b["w"] >= 18.5, str(b))
        api.check("ромб кабана парит НАД кабаном (bottomZ > capTopZ)", b["bottomZ"] > b["capTopZ"], str(b))

    api.shot("hostility_dummy_boar")
    api.wait(0.2)

    # 2. Демо-стенд враждебности (люди + мобы).
    api.exec_command("SaoHostility.Spawn")
    api.wait(0.6)
    rows2 = inspect_markers()
    mobs = [r for r in rows2 if r["cls"] == "SaoMobCharacter"]
    people = [r for r in rows2 if r["cls"] == "SaoHostilityCharacter"]

    api.check("демо-мобы с ромбом найдены", len(mobs) >= 1, str(mobs))
    if mobs:
        m = mobs[0]
        api.check("ромб моба увеличен на ~40% (ширина >= 25 см)", m["w"] >= 25.0, str(m))
        api.check("ромб моба парит НАД мобом (gapAboveCap >= 15 см)", m["gapAboveCap"] >= 15.0, str(m))

    api.check("демо-люди с ромбом найдены", len(people) >= 1, str(people))
    if people:
        p = people[0]
        api.check("ромб человека увеличен на ~40% (ширина >= 24 см)", p["w"] >= 24.0, str(p))
        api.check("ромб человека парит НАД головой (gapAboveCap >= 15 см)", p["gapAboveCap"] >= 15.0, str(p))

    api.shot("hostility_demo_stand")
    api.wait(0.2)


_rig.run(main)
