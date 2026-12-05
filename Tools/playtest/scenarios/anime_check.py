# Кадры + короткий perf для одного пресета аниме-постпроцесса.
# ANIME_TAG задаёт имена кадров и метку SaoPerf (soft/strong/final/base).
import os

import api
import _bridge
import unreal

TAG = os.environ.get("ANIME_TAG", "x")
PPV_LABEL = "SkyPost_PPV"


def ensure_moderate():
    actors = list(unreal.PlaytestRigLibrary.find_actors_by_class(unreal.PostProcessVolume))
    ppv = None
    for a in actors:
        if a.get_actor_label() == PPV_LABEL:
            ppv = a
            break
    if ppv is None:
        unreal.log_error("[ANIME-CHECK] no %s" % PPV_LABEL)
        return False
    settings = ppv.get_editor_property("settings")
    wb = settings.get_editor_property("weighted_blendables")
    arr = list(wb.get_editor_property("array"))
    keep = []
    soft = None
    for x in arr:
        obj = x.get_editor_property("object")
        path = obj.get_path_name() if obj else ""
        unreal.log("[ANIME-CHECK] blendable %s weight=%s" % (path, x.get_editor_property("weight")))
        if "MI_SaoAnimePost" in path:
            soft = obj
        elif "MI_SaoAnimeStrong" in path:
            pass
        else:
            keep.append(x)
    if soft is None:
        unreal.log_error("[ANIME-CHECK] MI_SaoAnimePost not in PPV")
        return False
    keep.append(unreal.WeightedBlendable(1.0, soft))
    wb.set_editor_property("array", keep)
    settings.set_editor_property("weighted_blendables", wb)
    ppv.set_editor_property("settings", settings)
    unreal.log("[ANIME-CHECK] moderate active, blendables=%d" % len(keep))
    return True


ok = _bridge.submit_call(ensure_moderate)
api.check("moderate активен", bool(ok))

api.head(0, 0, 160, 0, yaw=0, roll=0)
api.wait(1.5)
api.shot("anime_%s_start" % TAG)

api.exec_command("SaoTravel.To 15000 -600 0 0")
api.wait(1.5)
api.head(0, 0, 160, 0, yaw=0, roll=0)
api.wait(0.8)
api.shot("anime_%s_avenue" % TAG)

api.head(0, 0, 160, 0, yaw=32, roll=0)
api.wait(0.8)
api.shot("anime_%s_avenue_side" % TAG)

api.exec_command("SaoPerf.Start anime_%s" % TAG)
api.wait(12.0)
api.exec_command("SaoPerf.Stop")
line = api.wait_for("SAOPERF_RESULT label=anime_%s" % TAG, 40.0)
api.log("perf %s: %s" % (TAG, line or "NO RESULT"))
api.finish()