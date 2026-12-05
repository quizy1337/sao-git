# Весь город сверху: скрыть только оружие/ножны и меши игрока, скай-дом не трогать.
import api
import unreal

api.wait(1.5)
api.exec_command("SaoTravel.To 7500 8000 0 -90")
api.wait(1.2)


def hide_weapon_only():
    world = unreal.PlaytestRigLibrary.get_game_world()
    if not world:
        return "no-world"
    hidden = 0
    names = []
    for actor in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor):
        name = actor.get_name()
        if not (name.startswith("SaoWeaponActor") or name.startswith("SaoScabbardActor")):
            continue
        for comp in actor.get_components_by_class(unreal.PrimitiveComponent):
            comp.set_visibility(False, True)
            hidden += 1
        names.append(name)
    pawn = unreal.PlaytestRigLibrary.get_player_pawn()
    if pawn:
        for cls in (unreal.SkeletalMeshComponent, unreal.PoseableMeshComponent):
            for comp in pawn.get_components_by_class(cls):
                comp.set_visibility(False, True)
                hidden += 1
    return "hidden=%d actors=%s" % (hidden, "|".join(names))


result = api._call(hide_weapon_only)
api.log("hide weapon: %s" % result)
api.check("оружие скрыто", "SaoWeaponActor" in str(result), str(result))

api.head(0, 0, 60000, -89, -90, 0)
api.wait(1.5)
api.shot("merc_city_all_600m_clean_final")
api.finish()