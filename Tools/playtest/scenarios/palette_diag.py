# Диагностика подмены: путь ассета компонента до и после set_static_mesh.
import api
import unreal

PALETTE = "/Game/SaoAssets/CityPalette/"
touched = 0
for actor in api.actors("StaticMeshActor"):
    label = api._call(actor.get_actor_label)
    if label != "CH_011_011":
        continue
    comp = api._call(actor.get_component_by_class, unreal.StaticMeshComponent)
    before = api._call(comp.get_editor_property, "static_mesh")
    api.log("BEFORE mesh=%s" % (api._call(before.get_path_name) if before else None))
    new = api._call(unreal.load_asset, PALETTE + label)
    api.log("NEW asset=%s lods=%s" % (api._call(new.get_path_name) if new else None,
                                      api._call(new.get_num_lods) if new else None))
    mat0 = api._call(comp.get_material, 0)
    api.log("BEFORE comp mat0=%s" % (api._call(mat0.get_path_name) if mat0 else None))
    api._call(comp.set_static_mesh, new)
    api.wait(0.5)
    after = api._call(comp.get_editor_property, "static_mesh")
    api.log("AFTER mesh=%s" % (api._call(after.get_path_name) if after else None))
    mat0b = api._call(comp.get_material, 0)
    api.log("AFTER comp mat0=%s" % (api._call(mat0b.get_path_name) if mat0b else None))
    touched += 1

api.log("actors touched: %d" % touched)
api.check("found actor", touched == 1)
api.finish()