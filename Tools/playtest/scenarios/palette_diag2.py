# Почему set_static_mesh не меняет компонент: проба вариантов.
import api
import unreal

PALETTE = "/Game/SaoAssets/CityPalette/"


def path(obj):
    return api._call(obj.get_path_name) if obj else None


for actor in api.actors("StaticMeshActor"):
    label = api._call(actor.get_actor_label)
    if label != "CH_011_011":
        continue
    comp = api._call(actor.get_component_by_class, unreal.StaticMeshComponent)
    api.log("actor=%s comp=%s mobility=%s owner=%s" % (
        api._call(actor.get_path_name), path(comp),
        api._call(comp.get_editor_property, "mobility"), api._call(comp.get_owner)))
    api.log("m0=%s" % path(api._call(comp.get_editor_property, "static_mesh")))
    new = api._call(unreal.load_asset, PALETTE + label)
    r = api._call(comp.set_static_mesh, new)
    api.wait(0.3)
    api.log("after set_static_mesh(%s): r=%s m=%s" % (path(new), r,
                                                      path(api._call(comp.get_editor_property, "static_mesh"))))
    try:
        api._call(comp.set_editor_property, "static_mesh", new)
        api.wait(0.3)
        api.log("after set_editor_property: m=%s" % path(api._call(comp.get_editor_property, "static_mesh")))
    except Exception as exc:  # noqa: BLE001
        api.log("set_editor_property failed: %s" % exc)
    try:
        api._call(comp.mark_render_state_dirty)
        api.log("mark_render_state_dirty ok")
    except Exception as exc:  # noqa: BLE001
        api.log("mark_render_state_dirty failed: %s" % exc)
    api.wait(0.5)
    api.log("final m=%s mat0=%s" % (path(api._call(comp.get_editor_property, "static_mesh")),
                                    path(api._call(comp.get_material, 0))))
    break

api.check("done", True)
api.finish()