# Три варианта аниме-поста на ОДНОЙ точке + GPU-замеры в одном окне.
#
# В SkyPost_PPV лежат два blendable: MI_SaoAnimePost (moderate) и
# MI_SaoAnimeStrong (expressive). Важно: объекты кэшируются ДО первого
# изменения настроек, иначе base-режим выкидывает их из массива навсегда.
import api
import _bridge
import unreal

PPV_LABEL = "SkyPost_PPV"
MODES = ("base", "soft", "strong")


def on_game(fn, *args):
    return _bridge.submit_call(fn, *args)


def path_of(x):
    try:
        obj = x.get_editor_property("object")
        return obj.get_path_name() if obj else ""
    except Exception:
        return ""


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
    actors = list(unreal.PlaytestRigLibrary.find_actors_by_class(unreal.PostProcessVolume))
    ppv = None
    for a in actors:
        try:
            label = a.get_actor_label()
            enabled = a.get_editor_property("enabled")
            unreal.log("[ANIME-CMP] ppv label=%r enabled=%s" % (label, enabled))
            if label == PPV_LABEL:
                ppv = a
        except Exception as exc:
            unreal.log("[ANIME-CMP] ppv read failed: %s" % exc)
    if ppv is None:
        unreal.log_error("[ANIME-CMP] no %s" % PPV_LABEL)
        return None
    settings, wb, arr = get_array(ppv)
    soft = None
    strong = None
    for x in arr:
        p = path_of(x)
        w = x.get_editor_property("weight")
        unreal.log("[ANIME-CMP] initial blendable %s weight=%s" % (p, w))
        if "MI_SaoAnimePost" in p:
            soft = x.get_editor_property("object")
        elif "MI_SaoAnimeStrong" in p:
            strong = x.get_editor_property("object")
    unreal.log("[ANIME-CMP] cached soft=%s strong=%s" % (soft, strong))
    return ppv, soft, strong


def game_set_active(ppv, soft, strong, mode):
    settings, wb, arr = get_array(ppv)
    keep = [x for x in arr if "MI_SaoAnime" not in path_of(x)]
    if mode == "soft" and soft is not None:
        keep.append(unreal.WeightedBlendable(1.0, soft))
    elif mode == "strong" and strong is not None:
        keep.append(unreal.WeightedBlendable(1.0, strong))
    put_array(ppv, settings, wb, keep)
    names = []
    for x in keep:
        try:
            names.append("%s=%s" % (x.get_editor_property("object").get_name(),
                                    x.get_editor_property("weight")))
        except Exception:
            pass
    unreal.log("[ANIME-CMP] mode=%s blendables=%s" % (mode, ",".join(names)))
    return mode == "base" or (soft is not None if mode == "soft" else strong is not None)


api.head(0, 0, 160, 0, yaw=0, roll=0)
api.wait(2.0)

setup = on_game(game_setup)
if setup is None:
    api.check("SkyPost_PPV найден", False, "см. лог")
    api.finish()
    raise SystemExit(0)
ppv, soft, strong = setup
api.check("soft MI в PPV", soft is not None)
api.check("strong MI в PPV", strong is not None)

for mode in MODES:
    ok = on_game(game_set_active, ppv, soft, strong, mode)
    api.check("blendable %s" % mode, bool(ok))
    api.wait(1.2)
    api.head(0, 0, 160, 0, yaw=0, roll=0)
    api.wait(0.4)
    api.shot("anime_cmp_%s" % mode)
    api.exec_command("SaoPerf.Start anime_cmp_%s" % mode)
    api.wait(9.0)
    api.exec_command("SaoPerf.Stop")
    line = api.wait_for("SAOPERF_RESULT label=anime_cmp_%s" % mode, 40.0)
    api.log("perf %s: %s" % (mode, line or "NO RESULT"))
    api.wait(0.6)

api.finish()