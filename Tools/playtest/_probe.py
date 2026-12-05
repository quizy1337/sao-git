import unreal

w = unreal.SystemLibrary.get_world()
unreal.log("[playtest] get_world -> %s" % w)

if w is not None:
    unreal.SystemLibrary.execute_console_command(w, "Playtest.Status")
    unreal.SystemLibrary.execute_console_command(w, "SaoTarget.Status")
    unreal.GameplayStatics.get_all_actors_of_class(w, unreal.VRPlayerPawn) if hasattr(unreal, "VRPlayerPawn") else None
    unreal.log("[playtest] has VRPlayerPawn class: %s" % hasattr(unreal, "VRPlayerPawn"))
    unreal.log("[playtest] has SaoTargetDummy class: %s" % hasattr(unreal, "SaoTargetDummy"))
    pawn = unreal.GameplayStatics.get_player_pawn(w, 0)
    unreal.log("[playtest] pawn -> %s loc=%s" % (pawn, pawn.get_actor_location() if pawn else None))
