# Аниме-постпроцесс: runtime-варианты без сохранения карты.
#
# Скрипт сам находит SkyPost_PPV, добавляет в него MID от MI_SaoAnimePost
# и меняет параметры на лету. Кадры снимаются с одной и той же точки,
# поэтому варианты сравнимы пиксель в пиксель, а perf-числа — в одном окне.
import time

import api
import _bridge
import unreal

MI_PATH = "/Game/SaoAssets/Anime/MI_SaoAnimePost"
PPV_LABEL = "SkyPost_PPV"

SCALARS = ("OutlineStrength", "OutlineThickness", "OutlineThreshold",
           "OutlineSoftness", "PosterizeLevels", "Saturation", "EffectAmount")
VECTORS = ("WarmTint", "OutlineColor")

VARIANTS = {
    "base": None,
    "soft": {
        "OutlineStrength": 0.55, "OutlineThickness": 1.1,
        "OutlineThreshold": 0.28, "OutlineSoftness": 1.4,
        "PosterizeLevels": 8.0, "Saturation": 0.15, "EffectAmount": 1.0,
        "WarmTint": (0.025, 0.012, 0.0), "OutlineColor": (0.060, 0.055, 0.090),
    },
    "strong": {
        "OutlineStrength": 1.0, "OutlineThickness": 1.7,
        "OutlineThreshold": 0.16, "OutlineSoftness": 2.2,
        "PosterizeLevels": 6.0, "Saturation": 0.28, "EffectAmount": 1.0,
        "WarmTint": (0.045, 0.022, 0.0), "OutlineColor": (0.045, 0.040, 0.070),
    },
    "mid": {
        "OutlineStrength": 0.8, "OutlineThickness": 1.4,
        "OutlineThreshold": 0.22, "OutlineSoftness": 1.7,
        "PosterizeLevels": 7.0, "Saturation": 0.22, "EffectAmount": 1.0,
        "WarmTint": (0.035, 0.016, 0.0), "OutlineColor": (0.055, 0.050, 0.085),
    },
}


def on_game(fn, *args):
    return _bridge.submit_call(fn, *args)


def log(msg):
    unreal.log("[ANIME-TEST] %s" % msg)


def find_ppv():
    actors = list(unreal.PlaytestRigLibrary.find_actors_by_class(unreal.PostProcessVolume))
    log("ppv actors=%d" % len(actors))
    for a in actors:
        try:
            if a.get_actor_label() == PPV_LABEL:
                return a
        except Exception:
            pass
    return actors[0] if actors else None


def get_array(ppv):
    settings = ppv.get_editor_property("settings")
    wb = settings.get_editor_property("weighted_blendables")
    arr = list(wb.get_editor_property("array"))
    return settings, wb, arr


def put_array(ppv, settings, wb, arr):
    wb.set_editor_property("array", arr)
    settings.set_editor_property("weighted_blendables", wb)
    ppv.set_editor_property("settings", settings)


def game_setup():
    ppv = find_ppv()
    if ppv is None:
        log("FATAL no PostProcessVolume")
        return None
    settings, wb, arr = get_array(ppv)
    anime = None
    for x in arr:
        try:
            obj = x.get_editor_property("object")
            path = obj.get_path_name() if obj else ""
            log("blendable %s weight=%s" % (path, x.get_editor_property("weight")))
            if "MI_SaoAnimePost" in path:
                anime = obj
        except Exception as exc:
            log("blendable read failed: %s" % exc)
    if anime is None:
        log("FATAL MI_SaoAnimePost is not in %s; run ue_ppv_anime.py first" % PPV_LABEL)
        return None
    mid = None
    try:
        mid = unreal.KismetMaterialLibrary.create_dynamic_material_instance(ppv, anime)
    except Exception as exc:
        log("Kismet MID failed: %s" % exc)
    if mid is None:
        try:
            mid = unreal.MaterialInstanceDynamic.create(anime, ppv)
        except Exception as exc:
            log("MID.create failed: %s" % exc)
    if mid is None:
        log("FATAL no MID")
        return None
    log("anime MI=%s MID=%s" % (anime.get_path_name(), mid))
    return ppv, mid, anime


def game_add(ppv, mid, anime):
    settings, wb, arr = get_array(ppv)
    arr = [x for x in arr if x.get_editor_property("object") != mid]
    arr.append(unreal.WeightedBlendable(1.0, mid))
    put_array(ppv, settings, wb, arr)
    log("added MID, blendables=%d" % len(arr))


def game_remove(ppv, mid):
    settings, wb, arr = get_array(ppv)
    before = len(arr)
    arr = [x for x in arr
           if x.get_editor_property("object") != mid
           and "MI_SaoAnimePost" not in (x.get_editor_property("object").get_path_name()
                                         if x.get_editor_property("object") else "")]
    put_array(ppv, settings, wb, arr)
    log("removed anime, blendables %d -> %d" % (before, len(arr)))


def game_set_params(mid, params):
    for name in SCALARS:
        if name in params:
            mid.set_scalar_parameter_value(name, float(params[name]))
    for name in VECTORS:
        if name in params:
            c = params[name]
            mid.set_vector_parameter_value(name, unreal.LinearColor(c[0], c[1], c[2], 1.0))
    log("params set: %s" % ",".join("%s=%s" % (k, params[k]) for k in SCALARS if k in params))


def shots(tag):
    api.head(0, 0, 160, 0, yaw=0, roll=0)
    api.wait(1.2)
    api.shot("anime_%s_start" % tag)
    api.exec_command("SaoTravel.To 15000 -600 0 0")
    api.wait(1.2)
    api.head(0, 0, 160, 0, yaw=0, roll=0)
    api.wait(0.7)
    api.shot("anime_%s_avenue" % tag)


def perf(tag):
    api.exec_command("SaoPerf.Start anime_%s" % tag)
    api.wait(9.0)
    api.exec_command("SaoPerf.Stop")
    line = api.wait_for("SAOPERF_RESULT label=anime_%s" % tag, 40.0)
    api.log("perf %s: %s" % (tag, line or "NO RESULT"))
    api.wait(0.6)


api.head(0, 0, 160, 0, yaw=0, roll=0)
api.wait(2.0)

setup = on_game(game_setup)
if setup is None:
    api.check("MID создан", False, "см. лог")
    api.finish()
    raise SystemExit(0)
ppv, mid, anime = setup

# 1) базовый кадр/замер — без аниме-бленда
on_game(game_remove, ppv, mid)
api.wait(1.2)
shots("base")
perf("base")

on_game(game_add, ppv, mid, anime)
api.wait(1.2)

# 2) мягкий вариант
on_game(game_set_params, mid, VARIANTS["soft"])
api.wait(0.8)
shots("soft")
perf("soft")

# 3) сильный вариант
on_game(game_set_params, mid, VARIANTS["strong"])
api.wait(0.8)
shots("strong")
perf("strong")

# 4) средний (кандидат в карту)
on_game(game_set_params, mid, VARIANTS["mid"])
api.wait(0.8)
shots("mid")

api.finish()