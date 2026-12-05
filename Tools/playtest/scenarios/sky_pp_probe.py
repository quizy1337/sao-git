"""Sky post-process probe: applies M_SaoSkyPost/M_SaoSkyDiag to the level PPV at runtime.

Nothing is saved: the material is put on the existing City_PPV through a MID, screenshots
are taken, and the original blendables are restored at the end. The map stays untouched.

Why runtime: the level is being edited by other agents, and PostProcessVolume::GetProperties()
hands the live Settings pointer to the renderer, so a runtime change is visible next frame
(Engine/Classes/Engine/PostProcessVolume.h:67).

Shots (Saved/Playtests/Shots):
  sky_pp_start_plain / _diag_classes / _diag_mask / _final_50k / _final_1k / _final_1e9
  sky_pp_avenue_plain / _final_50k / _final_1k / _final_1e9
"""

import api
import unreal

FINAL = "/Game/SaoAssets/Sky/M_SaoSkyPost"
DIAG = "/Game/SaoAssets/Sky/M_SaoSkyDiag"

_orig = {"array": None, "ppv": None}


def _ppv():
    volumes = unreal.PlaytestRigLibrary.find_actors_by_class(unreal.PostProcessVolume)
    if not volumes:
        return None
    # Первый неограниченный — городской City_PPV; иначе просто первый.
    for v in volumes:
        try:
            if v.get_editor_property("b_unbound"):
                return v
        except Exception:  # noqa: BLE001
            pass
    return volumes[0]


def _mid(ppv, mat):
    """UMaterialInstanceDynamic via UKismetMaterialLibrary (ScriptName=MaterialLibrary)."""
    lib = getattr(unreal, "MaterialLibrary", None) or getattr(unreal, "KismetMaterialLibrary", None)
    if lib is None:
        return None, "no MaterialLibrary/KismetMaterialLibrary in unreal module"
    try:
        mid = lib.create_dynamic_material_instance(ppv, mat)
    except Exception as exc:  # noqa: BLE001
        return None, "create_dynamic_material_instance: %s" % exc
    if mid is None:
        return None, "create_dynamic_material_instance returned None"
    return mid, ""


def _apply(material_path, threshold, invert, diag_mode, source, weight):
    try:
        mat = unreal.load_asset(material_path)
        if mat is None:
            return "ERR: load_asset %s" % material_path
        ppv = _ppv()
        if ppv is None:
            return "ERR: no PostProcessVolume in level"

        mid, why = _mid(ppv, mat)
        if mid is None:
            return "ERR: %s" % why

        mid.set_scalar_parameter_value("SkyThreshold", float(threshold))
        mid.set_scalar_parameter_value("SkyMaskInvert", float(invert))
        mid.set_scalar_parameter_value("SkyMaskSource", float(source))
        if diag_mode is not None and diag_mode >= 0.0:
            mid.set_scalar_parameter_value("DiagMode", float(diag_mode))

        settings = ppv.get_editor_property("settings")
        blendables = settings.get_editor_property("weighted_blendables")
        current = list(blendables.get_editor_property("array"))
        if _orig["array"] is None:
            _orig["array"] = current
            _orig["ppv"] = ppv.get_name()

        wb = unreal.WeightedBlendable()
        wb.set_editor_property("weight", float(weight))
        wb.set_editor_property("object", mid)
        blendables.set_editor_property("array", [wb])
        settings.set_editor_property("weighted_blendables", blendables)
        ppv.set_editor_property("settings", settings)

        return "OK: ppv=%s mat=%s threshold=%.1f invert=%.1f diag=%.1f source=%.1f" % (
            ppv.get_name(), mat.get_name(), threshold, invert, diag_mode, source)
    except Exception as exc:  # noqa: BLE001
        import traceback
        return "ERR: %s | %s" % (exc, traceback.format_exc().splitlines()[-3:])


def _reset():
    try:
        ppv = _ppv()
        if ppv is None:
            return "ERR: no PPV"
        settings = ppv.get_editor_property("settings")
        blendables = settings.get_editor_property("weighted_blendables")
        restore = _orig["array"] if _orig["array"] is not None else []
        blendables.set_editor_property("array", restore)
        settings.set_editor_property("weighted_blendables", blendables)
        ppv.set_editor_property("settings", settings)
        return "OK: restored %d original blendable(s)" % len(restore)
    except Exception as exc:  # noqa: BLE001
        return "ERR: reset: %s" % exc


def apply_material(path, threshold=50000.0, invert=0.0, diag=-1.0, source=0.0, weight=1.0):
    result = api._call(_apply, path, float(threshold), float(invert), float(diag),
                       float(source), float(weight))
    api.log("apply -> %s" % result)
    api.check("apply %s" % path.rsplit("/", 1)[-1], str(result).startswith("OK"), str(result))
    return result


def reset_ppv():
    result = api._call(_reset)
    api.log("reset -> %s" % result)
    api.check("ppv restored", str(result).startswith("OK"), str(result))
    return result


def pose_start():
    api.head(0, 0, 160, 0, yaw=0, roll=0)
    api.wait(1.0)


def pose_avenue():
    api.exec_command("SaoTravel.To 15000 -600 0 0")
    api.wait(1.0)
    api.head(0, 0, 160, 0, yaw=0, roll=0)
    api.wait(0.6)


# --- площадь ---------------------------------------------------------------
pose_start()
api.shot("sky_pp_start_plain")

apply_material(DIAG, diag=1.0)          # depth classes: R>0.6m, G>200m, B>10km
api.wait(0.6)
api.shot("sky_pp_start_diag_classes")

apply_material(DIAG, diag=0.0, source=0.0)   # scene color + pure red where depth mask is on
api.wait(0.6)
api.shot("sky_pp_start_diag_mask_depth")

apply_material(DIAG, diag=0.0, source=1.0)   # same, luminance (black) mask
api.wait(0.6)
api.shot("sky_pp_start_diag_mask_black")

apply_material(FINAL, threshold=50000.0, source=0.0)
api.wait(0.8)
api.shot("sky_pp_start_final_depth_50k")

apply_material(FINAL, threshold=50000.0, source=1.0)
api.wait(0.6)
api.shot("sky_pp_start_final_black")

apply_material(FINAL, threshold=1000000000.0, source=0.0)
api.wait(0.6)
api.shot("sky_pp_start_final_depth_1e9")

# --- авеню -----------------------------------------------------------------
pose_avenue()
reset_ppv()
api.wait(0.4)
api.shot("sky_pp_avenue_plain")

apply_material(FINAL, threshold=50000.0, source=0.0)
api.wait(0.6)
api.shot("sky_pp_avenue_final_depth_50k")

apply_material(FINAL, threshold=50000.0, source=1.0)
api.wait(0.6)
api.shot("sky_pp_avenue_final_black")

reset_ppv()
api.wait(0.3)
api.shot("sky_pp_avenue_after_reset")

api.finish()