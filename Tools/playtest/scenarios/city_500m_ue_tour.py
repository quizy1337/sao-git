"""Live UE5 -game visual & world-actor QA tour for /Game/SaoAssets/City/L_TownOfBeginnings."""
import math
import os
import shutil

import unreal

import api
import _rig


PARK_CENTER_UE = (-9200.0, 12400.0)
OUT_DIR = r"C:\projects\games\sao_VR\Tools\city_build\ue_renders"
SHOTS_DIR = r"C:\projects\games\sao_VR\Saved\Playtests\Shots"


def _actor_label(actor):
    try:
        lbl = actor.get_actor_label()
        if lbl:
            return str(lbl)
    except Exception:
        pass
    return str(actor.get_name())


def verify_live_world():
    def _inspect():
        world = unreal.PlaytestRigLibrary.get_game_world()
        if not world:
            return {"error": "no-game-world"}

        pstarts = list(unreal.PlaytestRigLibrary.find_actors_by_class(unreal.PlayerStart) or [])
        dummies = list(unreal.PlaytestRigLibrary.find_actors_by_class(unreal.SaoTargetDummy) or [])
        pears = list(unreal.PlaytestRigLibrary.find_actors_by_class(unreal.SaoSparringPear) or [])
        boars = list(unreal.PlaytestRigLibrary.find_actors_by_class(unreal.SaoBoarCharacter) or [])
        plats = list(unreal.PlaytestRigLibrary.find_actors_by_class(unreal.SaoTrainingPlatform) or [])
        weapons = list(unreal.PlaytestRigLibrary.find_actors_by_class(unreal.SaoWeaponActor) or [])

        dummy_info = []
        for d in dummies:
            loc = d.get_actor_location()
            fwd = d.get_actor_forward_vector()
            dx = PARK_CENTER_UE[0] - float(loc.x)
            dy = PARK_CENTER_UE[1] - float(loc.y)
            ln = max(1e-4, math.hypot(dx, dy))
            dot = (float(fwd.x) * dx + float(fwd.y) * dy) / ln
            pear_comp = None
            for sc in d.get_components_by_class(unreal.StaticMeshComponent):
                if sc.get_name() == "PearMesh":
                    pear_comp = sc
                    break
            sm = pear_comp.get_editor_property("static_mesh") if pear_comp else None
            dummy_info.append({
                "name": _actor_label(d),
                "loc": [round(float(loc.x), 1), round(float(loc.y), 1), round(float(loc.z), 1)],
                "yaw": round(float(d.get_actor_rotation().yaw), 1),
                "dot_to_center": round(dot, 3),
                "mesh": sm.get_name() if sm else "NONE",
            })

        pear_info = []
        for p in pears:
            loc = p.get_actor_location()
            pear_info.append({
                "name": _actor_label(p),
                "loc": [round(float(loc.x), 1), round(float(loc.y), 1), round(float(loc.z), 1)],
                "mode": str(p.get_editor_property("mode")),
            })

        weapon_info = []
        for w in weapons:
            loc = w.get_actor_location()
            wm = w.get_weapon_mesh()
            sm = wm.get_editor_property("static_mesh") if wm else None
            weapon_info.append({
                "name": _actor_label(w),
                "loc": [round(float(loc.x), 1), round(float(loc.y), 1), round(float(loc.z), 1)],
                "mesh": sm.get_name() if sm else "NONE",
                "held": bool(w.is_held()) if hasattr(w, "is_held") else None,
            })

        rest_tables = []
        tree_species = {}
        tree_total = 0
        trunk_total = 0
        blender_trees = []
        mirrors = []
        tree_mats = {}

        for actor in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor):
            lbl = _actor_label(actor)
            cn = actor.get_class().get_name()
            if cn == "SaoMirrorActor":
                loc = actor.get_actor_location()
                rot = actor.get_actor_rotation()
                mp = None
                fm = None
                for sc in actor.get_components_by_class(unreal.StaticMeshComponent):
                    if sc.get_name() == "MirrorPlane":
                        mp = sc
                    elif sc.get_name() == "FrameMesh":
                        fm = sc
                ps = mp.get_editor_property("relative_scale3d") if mp else None
                f_sm = fm.get_editor_property("static_mesh") if fm else None
                mirrors.append({
                    "name": lbl,
                    "loc": [round(float(loc.x), 1), round(float(loc.y), 1), round(float(loc.z), 1)],
                    "yaw": round(float(rot.yaw), 1),
                    "plane_rel_rot": str(mp.get_editor_property("relative_rotation")) if mp else None,
                    "plane_scale_xy": [round(float(ps.x), 2), round(float(ps.y), 2)] if ps else None,
                    "frame_mesh": str(f_sm.get_name()) if f_sm else None,
                    "frame_visible": bool(fm.is_visible()) if fm else False,
                })
            if "MESH_SAO_Tree" in lbl:
                blender_trees.append(lbl)
            if isinstance(actor, unreal.StaticMeshActor):
                comp = actor.static_mesh_component
                sm = comp.get_editor_property("static_mesh") if comp else None
                if sm and "SM_Table_Tavern" in sm.get_name():
                    loc = actor.get_actor_location()
                    rest_tables.append({
                        "name": lbl,
                        "loc": [round(float(loc.x), 1), round(float(loc.y), 1), round(float(loc.z), 1)],
                        "mesh": sm.get_name(),
                    })
            for sc in actor.get_components_by_class(unreal.StaticMeshComponent):
                sm = sc.get_editor_property("static_mesh")
                if sm and "MESH_SAO_Tree" in sm.get_name():
                    blender_trees.append(f"{lbl}:{sm.get_name()}")

            for his in actor.get_components_by_class(unreal.HierarchicalInstancedStaticMeshComponent):
                cname = str(his.get_name())
                key = lbl if lbl.startswith("TREEF_") else (cname[:-2] if cname.startswith("TREEF_") and cname.endswith("_C") else None)
                if key is None:
                    continue
                cnt = int(his.get_instance_count())
                if key == "TREEF_TrunkCollision":
                    trunk_total += cnt
                else:
                    tree_species[key] = tree_species.get(key, 0) + cnt
                    tree_total += cnt
                    sm = his.get_editor_property("static_mesh")
                    if sm and key not in tree_mats:
                        tree_mats[key] = [str(his.get_material(i).get_name()) if his.get_material(i) else "NONE" for i in range(his.get_num_materials())]

        sign_lods = {}
        for sname in ("MESH_SAO_Sign_Motel_Main", "MESH_SAO_Sign_Motel_Reception", "MESH_SAO_Sign_GearShop_Main", "MESH_SAO_Sign_GearShop_Hanging", "MESH_SAO_Sign_TownHall_Main"):
            sm = unreal.load_asset("/Game/SaoAssets/City/Town500m/Meshes/" + sname)
            if sm:
                sign_lods[sname] = {
                    "lods": int(sm.get_num_lods()),
                    "bounds_r": round(float(sm.get_bounds().sphere_radius), 1),
                    "lod0_tris": int(sm.get_num_triangles(0)),
                    "lod1_tris": int(sm.get_num_triangles(1)) if sm.get_num_lods() > 1 else None,
                    "lod2_tris": int(sm.get_num_triangles(2)) if sm.get_num_lods() > 2 else None,
                }

        return {
            "player_starts": len(pstarts),
            "player_start_locs": [[round(float(a.get_actor_location().x), 1), round(float(a.get_actor_location().y), 1), round(float(a.get_actor_location().z), 1)] for a in pstarts],
            "dummies": dummy_info,
            "sparring_pears": pear_info,
            "boars": len(boars),
            "platforms": len(plats),
            "weapons": weapon_info,
            "rest_tables": rest_tables,
            "tree_total": tree_total,
            "trunk_total": trunk_total,
            "tree_species": tree_species,
            "tree_mats": tree_mats,
            "mirrors": mirrors,
            "sign_lods": sign_lods,
            "blender_trees": blender_trees,
            "fov": float(unreal.PlaytestRigLibrary.get_camera_fov()),
        }

    return api._call(_inspect)


def move_shot(name, x, y, gz, yaw, head_z, pitch):
    api.exec_command("SaoTravel.To %.1f %.1f %.1f %.1f" % (x, y, gz, yaw))
    api.wait(0.75)
    api.head(0, 0, head_z, pitch, 0, 0)
    api.wait(0.65)
    cam = api.camera_location()
    rot = api.camera_rotation()
    api.log("SHOT %s cam=(%.0f, %.0f, %.0f) rot=(P=%.1f, Y=%.1f)" % (
        name, cam.x, cam.y, cam.z, rot.pitch, rot.yaw))
    api.shot(name)
    api.wait(0.45)
    return name


def main():
    api.human(False)
    api.head(0, 0, 160, -10, 0, 0)
    # Wait 4s after spawn so SaoSkills spawns RestTable + AnnealBlade and dummies settle.
    api.wait(4.0)

    info = verify_live_world()
    api.log("WORLD_INSPECT: %s" % info)
    api.check("PlayerStart count == 1", info.get("player_starts") == 1, str(info.get("player_start_locs")))
    api.check("ASaoTargetDummy count == 6", len(info.get("dummies", [])) == 6, str(info.get("dummies")))
    api.check("All 6 dummies use SM_PearDummy and face park center (dot > 0.9)",
              len(info.get("dummies", [])) == 6 and all(d["mesh"] == "SM_PearDummy" and d["dot_to_center"] > 0.9 for d in info["dummies"]),
              str(info.get("dummies")))
    api.check("ASaoSparringPear count == 2", len(info.get("sparring_pears", [])) == 2, str(info.get("sparring_pears")))
    api.check("ASaoBoarCharacter count == 0", info.get("boars") == 0, "found=%s" % info.get("boars"))
    api.check("ASaoTrainingPlatform count == 0", info.get("platforms") == 0, "found=%s" % info.get("platforms"))
    api.check("ASaoWeaponActor >= 1 (SM_Sword_AnnealBlade)",
              any("SM_Sword_AnnealBlade" in w["mesh"] for w in info.get("weapons", [])),
              str(info.get("weapons")))
    api.check("RestTable (SM_Table_Tavern) spawned near spawn",
              len(info.get("rest_tables", [])) >= 1 and abs(info["rest_tables"][0]["loc"][0] - (-8510.0)) < 10.0,
              str(info.get("rest_tables")))
    api.check("Starter sword settled on tabletop (Z ~ 80-85 cm)",
              len(info.get("weapons", [])) >= 1 and 76.0 <= info["weapons"][0]["loc"][2] <= 88.0,
              str(info.get("weapons")))
    api.check("TREEF_* total HISM instances == 90 (86 city + 4 park shade)", info.get("tree_total") == 90, str(info.get("tree_species")))
    api.check("TREEF_TrunkCollision count == 90", info.get("trunk_total") == 90, "trunk=%s" % info.get("trunk_total"))
    api.check("Zero Blender MESH_SAO_Tree_* remaining", len(info.get("blender_trees", [])) == 0, str(info.get("blender_trees")))
    m0 = info.get("mirrors", [{}])[0] if info.get("mirrors") else {}
    ps_xy = m0.get("plane_scale_xy") or [0.0, 0.0]
    api.check("SaoMirrorActor == 1 vertical portrait with visible SM_SaoMirrorFrame",
              len(info.get("mirrors", [])) == 1
              and "roll: 90." in (m0.get("plane_rel_rot") or "")
              and ps_xy[1] > ps_xy[0]
              and m0.get("frame_visible") is True
              and m0.get("frame_mesh") == "SM_SaoMirrorFrame",
              str(info.get("mirrors")))

    captured = []

    # 1. Spawn view (authentic first-person view before moving or tucking hands)
    cam = api.camera_location()
    rot = api.camera_rotation()
    api.log("SHOT 01_spawn_view cam=(%.0f, %.0f, %.0f) rot=(P=%.1f, Y=%.1f)" % (
        cam.x, cam.y, cam.z, rot.pitch, rot.yaw))
    api.shot("01_spawn_view")
    api.wait(0.5)
    captured.append("01_spawn_view")

    # Tuck hands down out of architectural camera FOV for shots 01b..08
    api.hand("L", 10, -45, 15, pitch=-60)
    api.hand("R", 10, 45, 15, pitch=-60)
    api.wait(0.2)

    captured.append(move_shot("01b_table_sword_closeup", -8365, 12290, 2.2, 180.0, 125.0, -24.0))

    # 2. SW Training Park elevated overview + side mirror closeup
    captured.append(move_shot("02_training_park_overview", -7350, 12400, 0.0, 180.0, 1100.0, -29.0))
    captured.append(move_shot("02b_mirror_closeup", -8350, 12400, 2.2, 106.4, 150.0, -10.0))

    # 3. Signage: Motel/Reception (at 4.2m & 1m) and GearShop front entrance (EQUIPMENT SHOP + EQUIPMENT)
    captured.append(move_shot("03_signage_motel_gearshop", -9590, -11630, 0.0, -168.0, 220.0, 2.0))
    captured.append(move_shot("03d_motel_sign_1m_closeup", -9860, -11610, 0.0, -168.0, 285.0, 0.0))
    captured.append(move_shot("03e_motel_reception_1m_closeup", -9970, -11783, 0.0, -168.0, 160.0, 0.0))
    captured.append(move_shot("03b_signage_gearshop", 11120, -10020, 0.0, -60.0, 260.0, 8.0))
    captured.append(move_shot("03c_gearshop_front_entrance", 11250, -10246, 0.0, -60.0, 260.0, 12.0))

    # 4. Signage: Town Hall, West Gate, Directional Signpost, Colosseum facade (no plaque)
    captured.append(move_shot("04_signage_townhall_gate", 0, -12300, 0.0, -90.0, 220.0, 4.0))
    captured.append(move_shot("04b_signage_west_gate", -26900, 0, 0.0, 0.0, 1750.0, 6.0))
    captured.append(move_shot("04c_signage_signpost", 12310, -12670, 0.0, 105.0, 175.0, 2.0))
    captured.append(move_shot("04d_colosseum_no_plaque", 0, -9200, 0.0, 90.0, 420.0, 6.0))

    # 5. Motel interior (outside doorway looking in + inside lobby looking at reception/windows)
    captured.append(move_shot("05_motel_interior", -9780, -11593, 0.0, -168.0, 165.0, -4.0))
    captured.append(move_shot("05b_motel_lobby_reception", -10250, -11695, 5.0, -140.0, 165.0, -8.0))

    # 6. GearShop interior (outside doorway looking through doors/windows + inside looking at swords/counters)
    captured.append(move_shot("06_gearshop_interior", 11425, -10550, 0.0, -60.0, 165.0, -4.0))
    captured.append(move_shot("06b_gearshop_swords", 11620, -10890, 5.0, -60.0, 165.0, -12.0))

    # 7. Town Hall dry fountain basin + multi-species UE5 trees
    captured.append(move_shot("07_fountain_dry_trees", 700, -10100, 0.0, -135.0, 540.0, -28.0))

    # 8. High aerial of full O500m city (and inside-SkyDome vertical/oblique aerial)
    captured.append(move_shot("08_colosseum_aerial", 0, 42000, 0.0, -90.0, 34000.0, -40.0))
    captured.append(move_shot("08b_colosseum_aerial_inside_dome", 0, 15000, 0.0, -90.0, 42000.0, -68.0))

    os.makedirs(OUT_DIR, exist_ok=True)
    copied = []
    missing = []
    for name in captured:
        src = os.path.join(SHOTS_DIR, name + ".png")
        dst = os.path.join(OUT_DIR, name + ".png")
        if os.path.isfile(src) and os.path.getsize(src) > 1000:
            shutil.copy2(src, dst)
            copied.append(name + ".png")
        else:
            missing.append(name + ".png")
    api.check("All %d tour screenshots captured cleanly" % len(captured), len(missing) == 0,
              "copied=%d missing=%s" % (len(copied), missing))

    _rig.save_json("city_500m_ue_tour", {
        "world": info,
        "screenshots": copied,
        "missing": missing,
        "out_dir": OUT_DIR,
    })


_rig.run(main)
