# Точная A/B одной позы: кадр до, подмена мешей через set_editor_property (у STATIC-компонентов
# SetStaticMesh возвращает False), кадр и замер после - без телепортов между кадрами.
import api
import unreal

PALETTE = "/Game/SaoAssets/CityPalette/"
POSE = (7500, 8600, 130, -90, -2)

CHUNKS = []
for i in range(9, 13):
    for j in range(9, 13):
        CHUNKS.append("CH_%03d_%03d" % (i, j))
for i in range(8, 12):
    for j in range(5, 9):
        CHUNKS.append("CH_%03d_%03d" % (i, j))
CHUNKS = sorted(set(CHUNKS))

x, y, z, yaw, pitch = POSE
api.exec_command("SaoTravel.To %d %d %d %d" % (x, y, z, yaw))
api.wait(1.2)
api.head(0, 0, 165, pitch, yaw=yaw)
api.wait(0.8)
api.shot("cmp2_before")
api.exec_command("SaoPerf.Start cmp2_before")
api.wait(8.0)
api.exec_command("SaoPerf.Stop")
api.wait_for("SAOPERF_RESULT", 30.0)

swapped = 0
for actor in api.actors("StaticMeshActor"):
    label = api._call(actor.get_actor_label)
    if label not in CHUNKS:
        continue
    mesh = api._call(unreal.load_asset, PALETTE + label)
    if mesh is None:
        continue
    comp = api._call(actor.get_component_by_class, unreal.StaticMeshComponent)
    if comp is None:
        continue
    # у STATIC-компонента SetStaticMesh -> False; меняем свойство напрямую и обновляем прокси
    try:
        api._call(comp.set_editor_property, "mobility", unreal.ComponentMobility.MOVABLE)
    except Exception as exc:  # noqa: BLE001
        api.log("mobility %s: %s" % (label, exc))
    api._call(comp.set_editor_property, "static_mesh", mesh)
    swapped += 1
api.log("swapped %d actors" % swapped)
api.wait(2.0)
cur = None
for actor in api.actors("StaticMeshActor"):
    if api._call(actor.get_actor_label) == "CH_011_011":
        comp = api._call(actor.get_component_by_class, unreal.StaticMeshComponent)
        cur = api._call(comp.get_editor_property, "static_mesh")
        api.log("verify CH_011_011 mesh=%s mobility=%s" % (
            api._call(cur.get_path_name) if cur else None,
            api._call(comp.get_editor_property, "mobility")))
api.shot("cmp2_after")
api.exec_command("SaoPerf.Start cmp2_after")
api.wait(8.0)
api.exec_command("SaoPerf.Stop")
api.wait_for("SAOPERF_RESULT", 30.0)

api.check("swapped", swapped == 32)
api.finish()