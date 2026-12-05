# Кадры для проверки ShadowWarmth: рынок вдоль прилавков + авеню.
import api
import _bridge
import unreal

PPV_LABEL = "SkyPost_PPV"


def ensure_moderate():
    actors = list(unreal.PlaytestRigLibrary.find_actors_by_class(unreal.PostProcessVolume))
    ppv = None
    for a in actors:
        if a.get_actor_label() == PPV_LABEL:
            ppv = a
            break
    if ppv is None:
        unreal.log_error("[ANIME-WARM] no %s" % PPV_LABEL)
        return False
    settings = ppv.get_editor_property("settings")
    wb = settings.get_editor_property("weighted_blendables")
    arr = list(wb.get_editor_property("array"))
    keep = []
    soft = None
    for x in arr:
        obj = x.get_editor_property("object")
        path = obj.get_path_name() if obj else ""
        if "MI_SaoAnimePost" in path:
            soft = obj
        elif "MI_SaoAnimeStrong" in path:
            pass
        else:
            keep.append(x)
    if soft is None:
        unreal.log_error("[ANIME-WARM] MI_SaoAnimePost not in PPV")
        return False
    keep.append(unreal.WeightedBlendable(1.0, soft))
    wb.set_editor_property("array", keep)
    settings.set_editor_property("weighted_blendables", wb)
    ppv.set_editor_property("settings", settings)
    unreal.log("[ANIME-WARM] moderate active, blendables=%d" % len(keep))
    return True


api.check("moderate активен", bool(_bridge.submit_call(ensure_moderate)))

# рынок: та же поза, что dress_05_market_along
api.exec_command("SaoTravel.To 0 33000 0 90")
api.wait(1.2)
api.head(0, 0, 165, -4, yaw=90, roll=0)
api.wait(0.7)
api.shot("warm_05_market_along")
api.shot("warm_05_market_along_2")

# авеню: та же поза, что dress_07_avenue_ground
api.exec_command("SaoTravel.To 15000 -600 0 0")
api.wait(1.2)
api.head(0, 0, 165, -8, yaw=0, roll=0)
api.wait(0.7)
api.shot("warm_07_avenue_ground")

api.finish()