# Copyright quizy. Р РЋРЎвЂ Р ВµР Р…Р В°РЎР‚Р С‘Р в„–: HP-Р С—Р С•РЎРЏРЎРѓ (Р В±Р В°РЎР‚) Р С—РЎР‚Р С•РЎвЂљР С‘Р Р†Р Р…Р С‘Р С”Р В° РІР‚вЂќ РЎРѓР Т‘Р Р†Р С‘Р С– Р Р†Р В»Р ВµР Р†Р С• Р С‘ Р Р†Р С‘Р Т‘Р С‘Р СРЎвЂ№Р в„– Р С”Р С•Р Р…Р ВµРЎвЂ .
#
# Р В§РЎвЂљР С• Р Т‘Р С•Р С”Р В°Р В·РЎвЂ№Р Р†Р В°Р ВµРЎвЂљ:
#   * Р С—Р С•РЎРЏРЎРѓ РЎРѓРЎС“РЎвЂ°Р ВµРЎРѓРЎвЂљР Р†РЎС“Р ВµРЎвЂљ Р С‘ РЎРѓР С•Р В±РЎР‚Р В°Р Р… Р С‘Р В· Р СР ВµРЎв‚¬Р В° quizy: РЎР‚Р В°Р Т‘Р С‘РЎС“РЎРѓ 50 РЎРѓР С, Р Т‘РЎС“Р С–Р В° РЎР‚Р С•Р Р†Р Р…Р С• 1/3 Р С”Р С•Р В»РЎРЉРЎвЂ Р В°
#     (104.72 РЎРѓР С), Р Р†РЎвЂ№РЎРѓР С•РЎвЂљР В° Р С—Р С•Р В»Р С•РЎРѓРЎвЂ№ 10 РЎРѓР С (`SaoTarget.Status` + Р С–Р ВµРЎвЂљРЎвЂљР ВµРЎР‚РЎвЂ№ Р С”Р С•Р СР С—Р С•Р Р…Р ВµР Р…РЎвЂљР В°);
#   * Р Т‘Р С•Р Р†Р С•РЎР‚Р С•РЎвЂљ Р С—Р С•РЎРЏРЎРѓР В° Р С•РЎвЂљ Р’В«РЎРѓРЎвЂљРЎР‚Р С•Р С–Р С• РЎРѓР С—РЎР‚Р В°Р Р†Р В°Р’В» Р Р†Р С”Р В»РЎР‹РЎвЂЎРЎвЂР Р… Р С‘ РЎР‚Р В°Р Р†Р ВµР Р… 15Р’В° (ini [SaoVR.Targets]
#     BeltYawBiasDeg=15; Р В±РЎвЂ№Р В»Р С• 35): РЎвЂћР В°Р С”РЎвЂљР С‘РЎвЂЎР ВµРЎРѓР С”Р С‘Р в„– yaw Р С—Р С•РЎРЏРЎРѓР В° РЎРѓР С•Р Р†Р С—Р В°Р Т‘Р В°Р ВµРЎвЂљ РЎРѓ
#     ComputeBeltYawDegrees(Р С—Р С•РЎРЏРЎРѓ, Р С–Р В»Р В°Р В·Р В°, bias) Р С‘ Р С•РЎвЂљР В»Р С‘РЎвЂЎР В°Р ВµРЎвЂљРЎРѓРЎРЏ Р С•РЎвЂљ Р’В«РЎРѓРЎвЂљРЎР‚Р С•Р С–Р С• РЎРѓР С—РЎР‚Р В°Р Р†Р В°Р’В»;
#   * Р С”Р С•Р Р…Р ВµРЎвЂ  Р С—Р С•Р В»Р С•РЎРѓРЎвЂ№ Р вЂ™Р ВР вЂќР вЂўР Сњ: Р С•Р В±Р Вµ РЎвЂљР С•РЎвЂЎР С”Р С‘ Р Т‘РЎС“Р С–Р С‘ (yaw Р’В± 60Р’В°) Р С—РЎР‚Р С•Р ВµРЎвЂ Р С‘РЎР‚РЎС“РЎР‹РЎвЂљРЎРѓРЎРЏ Р Р†Р Р…РЎС“РЎвЂљРЎР‚РЎРЉ Р С”Р В°Р Т‘РЎР‚Р В°,
#     Р В° РЎРѓР В°Р СР В° Р Т‘РЎС“Р С–Р В° Р Р† Р С”Р В°Р Т‘РЎР‚Р Вµ Р Р…Р Вµ Р Р†РЎвЂ№РЎР‚Р С•Р В¶Р Т‘Р В°Р ВµРЎвЂљРЎРѓРЎРЏ Р Р† РЎвЂљР С•РЎвЂЎР С”РЎС“/РЎР‚Р ВµР В±РЎР‚Р С• (РЎв‚¬Р С‘РЎР‚Р С‘Р Р…Р В° Р Р…Р В° РЎРЊР С”РЎР‚Р В°Р Р…Р Вµ > 2%);
#   * Р В·Р В°Р В»Р С‘Р Р†Р С”Р В° РЎРѓР С•Р С•РЎвЂљР Р†Р ВµРЎвЂљРЎРѓРЎвЂљР Р†РЎС“Р ВµРЎвЂљ HP: belt=NN% Р С‘Р В· SaoTarget.Status РЎР‚Р В°Р Р†Р ВµР Р… Р Т‘Р С•Р В»Р Вµ HP,
#     РЎвЂ Р Р†Р ВµРЎвЂљ Р С—Р С•РЎРЏРЎРѓР В° РІР‚вЂќ Р С—Р С• Р С—Р С•РЎР‚Р С•Р С–Р В°Р С 50/20% (Р С‘Р В·РЎС“Р СРЎР‚РЎС“Р Т‘/Р В¶РЎвЂР В»РЎвЂљРЎвЂ№Р в„–/Р С”РЎР‚Р В°РЎРѓР Р…РЎвЂ№Р в„–).
#
# Р РЋР С”РЎР‚Р С‘Р Р…РЎв‚¬Р С•РЎвЂљРЎвЂ№: hpbar_full / hpbar_wounded / hpbar_critical РІР‚вЂќ Р С–Р В»Р В°Р В·Р В°Р СР С‘ Р Р†Р С‘Р Т‘Р Р…Р С•, РЎвЂЎРЎвЂљР С• Р С”Р С•Р Р…Р ВµРЎвЂ 
# Р С—Р С•Р В»Р С•РЎРѓРЎвЂ№ Р Р…Р Вµ РЎС“Р ВµР В·Р В¶Р В°Р ВµРЎвЂљ Р В·Р В° Р СР С‘РЎв‚¬Р ВµР Р…РЎРЉ Р С‘ Р Р…Р Вµ Р С•Р В±РЎР‚Р ВµР В·Р В°Р Р… Р С”Р В°Р Т‘РЎР‚Р С•Р С.
#
# Р вЂ”Р В°Р С—РЎС“РЎРѓР С”:
#   .\run_script.ps1 -Script scenarios\hpbar.py -TimeoutSec 300

import math
import os
import re
import struct
import zlib

import api
import _rig

try:
    import unreal
except Exception:  # noqa: BLE001
    unreal = None

# Р С›Р В¶Р С‘Р Т‘Р В°Р Р…Р С‘РЎРЏ Р С‘Р В· Config/DefaultGame.ini [SaoVR.Targets] Р С‘ SaoHealthBeltComponent.h.
BELT_RADIUS_CM = 42.5    # keeps clearance around Dummy/Pear bodies
ARC_FRACTION = 0.65 / 3.0  # 78 deg (-35% arc span from 120 deg)
ARC_LENGTH_CM = 57.85767   # 89.01179 * 0.65
BELT_HEIGHT_CM = 5.525     # 8.5 * 0.65 (-35%)
BIAS_DEG = 65.0          # rotated left around the enemy (was 15)
BIAS_DEG_LEGACY = 15.0           # Р В±РЎвЂ№Р В»Р С• 35: Р’В«Р С”Р С•Р Р…Р ВµРЎвЂ  Р С—Р С•Р В»Р С•РЎРѓРЎвЂ№ Р Р…Р Вµ Р В±РЎвЂ№Р В» Р Р†Р С‘Р Т‘Р ВµР Р…Р’В»
GREEN = (0.02, 0.78, 0.24)
YELLOW = (1.00, 0.70, 0.02)
RED = (0.80, 0.005, 0.002)

STATUS_RE = re.compile(
    r"\[(\d+)\] (\S+) hp=([0-9.]+)/([0-9.]+) \(([0-9.]+)%\) dead=(yes|no) "
    r"belt=([0-9.]+)% radius=([0-9.]+)cm arc=([0-9.]+)cm yaw=(-?[0-9.]+) "
    r"colour=\(([0-9.]+) ([0-9.]+) ([0-9.]+)\)")


def vec(x, y, z):
    # pure-Python Р Р†Р ВµР С”РЎвЂљР С•РЎР‚: unreal.Vector Р С‘Р В· Р С—Р С•РЎвЂљР С•Р С”Р В° РЎРѓРЎвЂ Р ВµР Р…Р В°РЎР‚Р С‘РЎРЏ Р Т‘Р Р†Р С‘Р В¶Р С•Р С” Р Р…Р Вµ Р Т‘Р В°РЎвЂРЎвЂљ РЎРѓР С•Р В±Р С‘РЎР‚Р В°РЎвЂљРЎРЉ
    return _rig.Vec3(float(x), float(y), float(z))


def read_status(timeout=1.5):
    """Р вЂ™РЎРѓР Вµ РЎРѓРЎвЂљРЎР‚Р С•Р С”Р С‘ SaoTarget.Status (Р С—Р С• Р С‘Р СР ВµР Р…Р С‘ РЎвЂ Р ВµР В»Р С‘)."""
    api.exec_command("SaoTarget.Status")
    out = {}
    for line, match in _rig.read_lines(STATUS_RE.pattern, timeout, silent=0.4):
        out[match.group(2)] = {
            "hp": float(match.group(3)), "max_hp": float(match.group(4)),
            "hp_pct": float(match.group(5)), "dead": match.group(6) == "yes",
            "belt_pct": float(match.group(7)), "radius": float(match.group(8)),
            "arc": float(match.group(9)), "yaw": float(match.group(10)),
            "colour": (float(match.group(11)), float(match.group(12)),
                       float(match.group(13))),
            "line": line,
        }
    return out


def belt_component(target):
    if unreal is None:
        return None

    def _find():
        comps = target.get_components_by_class(unreal.SaoHealthBeltComponent)
        return comps[0] if comps else None

    try:
        return api._call(_find)
    except Exception as exc:  # noqa: BLE001
        api.log("Р С”Р С•Р СР С—Р С•Р Р…Р ВµР Р…РЎвЂљ Р С—Р С•РЎРЏРЎРѓР В° Р Р…Р Вµ Р Р…Р В°Р в„–Р Т‘Р ВµР Р…: %s" % exc)
        return None


def belt_props(comp):
    """Р СџРЎС“Р В±Р В»Р С‘РЎвЂЎР Р…РЎвЂ№Р Вµ РЎвЂЎР С‘РЎРѓР В»Р В° Р С—Р С•РЎРЏРЎРѓР В° (BlueprintCallable/UPROPERTY)."""
    data = {}

    def read(key, getter):
        try:
            data[key] = api._call(getter)
        except Exception as exc:  # noqa: BLE001
            data[key] = None
            api.log("Р С—Р С•РЎРЏРЎРѓ: %s Р Р…Р Вµ РЎвЂЎР С‘РЎвЂљР В°Р ВµРЎвЂљРЎРѓРЎРЏ (%s)" % (key, exc))

    read("health_fraction", lambda: comp.get_health_fraction())
    read("radius", lambda: comp.get_belt_radius_cm())
    read("mesh_radius", lambda: comp.get_mesh_radius_cm())
    read("mesh_height", lambda: comp.get_mesh_height_cm())
    read("tier", lambda: comp.get_tier_color())
    read("location", lambda: comp.get_world_location())
    read("bias", lambda: comp.get_editor_property("belt_yaw_bias_deg"))
    read("arc_fraction", lambda: comp.get_editor_property("arc_fraction"))
    read("height", lambda: comp.get_editor_property("belt_height_cm"))
    read("visual", lambda: comp.get_editor_property("belt_visual"))
    read("track_color", lambda: comp.get_editor_property("track_color"))
    read("track_opacity", lambda: comp.get_editor_property("track_opacity"))
    if unreal is not None:
        def _blend():
            mat = unreal.load_asset("/Game/HUD/M_SaoHealthBar_Fill")
            return str(mat.get_editor_property("blend_mode")) if mat else None
        read("fill_blend_mode", _blend)
    return data


def ini_value(section, key, fallback=None):
    """
    Р вЂ”Р Р…Р В°РЎвЂЎР ВµР Р…Р С‘Р Вµ Р С‘Р В· Config/DefaultGame.ini (РЎвЂћР В°Р в„–Р В» РЎвЂЎР С‘РЎвЂљР В°Р ВµР С Р С”Р В°Р С” Р С•Р В±РЎвЂ№РЎвЂЎР Р…РЎвЂ№Р в„– РЎвЂљР ВµР С”РЎРѓРЎвЂљ).

    Р СњРЎС“Р В¶Р Р…Р С•, Р ВµРЎРѓР В»Р С‘ UPROPERTY Р С”Р С•Р СР С—Р С•Р Р…Р ВµР Р…РЎвЂљР В° Р Р…Р Вµ Р С•РЎвЂљР Т‘Р В°РЎвЂРЎвЂљРЎРѓРЎРЏ РЎвЂЎР ВµРЎР‚Р ВµР В· get_editor_property:
    РЎвЂљР С•Р С–Р Т‘Р В° Р С—РЎР‚Р С•Р Р†Р ВµРЎР‚РЎРЏР ВµР С Р С—Р С• Р С”Р С•Р Р…РЎвЂћР С‘Р С–РЎС“, Р В° Р Р…Р Вµ Р С—Р С• Р В·Р В°РЎвЂ¦Р В°РЎР‚Р Т‘Р С”Р С•Р В¶Р ВµР Р…Р Р…Р С•Р СРЎС“ РЎвЂЎР С‘РЎРѓР В»РЎС“.
    """
    try:
        import os
        root = os.path.dirname(os.path.dirname(os.path.dirname(
            os.path.abspath(__file__))))     # Tools/playtest/scenarios -> Р С—РЎР‚Р С•Р ВµР С”РЎвЂљ
        path = os.path.join(root, "Config", "DefaultGame.ini")
        current = None
        with open(path, "r", encoding="utf-8", errors="replace") as fh:
            for raw in fh:
                line = raw.strip()
                if line.startswith("[") and line.endswith("]"):
                    current = line[1:-1]
                    continue
                if current == section and line.startswith(key + "="):
                    return line.split("=", 1)[1].strip()
    except Exception as exc:  # noqa: BLE001
        api.log("ini %s.%s Р Р…Р Вµ Р С—РЎР‚Р С•РЎвЂЎР С‘РЎвЂљР В°Р Р…: %s" % (section, key, exc))
    return fallback


def expected_yaw(location, eye, bias):
    """ComputeBeltYawDegrees РІР‚вЂќ РЎРѓРЎвЂљР В°РЎвЂљР С‘РЎвЂЎР ВµРЎРѓР С”Р В°РЎРЏ РЎвЂћРЎС“Р Р…Р С”РЎвЂ Р С‘РЎРЏ Р С”Р С•Р СР С—Р С•Р Р…Р ВµР Р…РЎвЂљР В° (РЎвЂЎР С‘РЎРѓРЎвЂљР В°РЎРЏ Р СР В°РЎвЂљР ВµР СР В°РЎвЂљР С‘Р С”Р В°)."""
    return float(api._call(lambda: unreal.SaoHealthBeltComponent.compute_belt_yaw_degrees(
        location, eye, float(bias))))


def arc_points(center, yaw_deg, radius_cm):
    """Three points of the arc: start (-half_deg), middle (0), end (+half_deg)."""
    half_deg = 180.0 * ARC_FRACTION
    points = []
    for offset in (-half_deg, 0.0, half_deg):
        angle = math.radians(yaw_deg + offset)
        points.append(vec(center.x + radius_cm * math.cos(angle),
                          center.y + radius_cm * math.sin(angle),
                          center.z))
    return points


def screen_of(point):
    """
    Р В­Р С”РЎР‚Р В°Р Р…Р Р…Р В°РЎРЏ Р С—РЎР‚Р С•Р ВµР С”РЎвЂ Р С‘РЎРЏ (0..1) РЎвЂљР С•РЎвЂЎР С”Р С‘-Р С”Р С•РЎР‚РЎвЂљР ВµР В¶Р В°.

    Р вЂ™Р ВµР С”РЎвЂљР С•РЎР‚ РЎРѓР С•Р В±Р С‘РЎР‚Р В°Р ВµР С Р вЂ™Р СњР Р€Р СћР В Р В Р С‘Р С–РЎР‚Р С•Р Р†Р С•Р С–Р С• Р С—Р С•РЎвЂљР С•Р С”Р В°: unreal.Vector Р С‘Р В· Р С—Р С•РЎвЂљР С•Р С”Р В° РЎРѓРЎвЂ Р ВµР Р…Р В°РЎР‚Р С‘РЎРЏ
    РЎРѓР С•Р В·Р Т‘Р В°РЎвЂљРЎРЉ Р Р…Р ВµР В»РЎРЉР В·РЎРЏ. Р вЂ™РЎвЂ№Р В·РЎвЂ№Р Р†Р В°Р ВµР С _lib.project_to_screen Р Р…Р В°Р С—РЎР‚РЎРЏР СРЎС“РЎР‹, Р В±Р ВµР В· Р Р†Р В»Р С•Р В¶Р ВµР Р…Р Р…Р С•Р С–Р С• _call
    (Р Р†Р В»Р С•Р В¶Р ВµР Р…Р Р…РЎвЂ№Р в„– submit_call Р В·Р В°Р В±Р В»Р С•Р С”Р С‘РЎР‚Р С•Р Р†Р В°Р В» Р В±РЎвЂ№ РЎРѓР В°Р С РЎРѓР ВµР В±РЎРЏ).
    """
    scr = api._call(lambda: api._lib.project_to_screen(
        unreal.Vector(float(point.x), float(point.y), float(point.z))))
    return (float(scr.x), float(scr.y))


def screen_x(point):
    scr = screen_of(point)
    return float(scr[0])


def color_close(a, b, tolerance=0.02):
    return all(abs(float(x) - float(y)) <= tolerance for x, y in zip(a, b))


def tier_name(colour):
    if color_close(colour, GREEN):
        return "green"
    if color_close(colour, YELLOW):
        return "yellow"
    if color_close(colour, RED):
        return "red"
    return "unknown"


def _arc_visible_fraction(center, yaw_deg, radius_cm, eye, body_radius_cm=30.0, samples=121):
    """Доля дуги (0..1), не перекрытая телом противника и попадающая в кадр."""
    dx_e = float(center.x) - float(eye.x)
    dy_e = float(center.y) - float(eye.y)
    dist_e = math.hypot(dx_e, dy_e)
    if dist_e < 1.0:
        return 1.0
    half_deg = 180.0 * ARC_FRACTION
    vis = 0
    for i in range(samples):
        ang = math.radians(yaw_deg - half_deg + (2.0 * half_deg) * i / (samples - 1))
        px = float(center.x) + radius_cm * math.cos(ang)
        py = float(center.y) + radius_cm * math.sin(ang)
        vx = px - float(eye.x)
        vy = py - float(eye.y)
        denom = vx * vx + vy * vy
        if denom < 1.0:
            vis += 1
            continue
        t_closest = (dx_e * vx + dy_e * vy) / denom
        dist_origin = abs(dx_e * vy - dy_e * vx) / math.sqrt(denom)
        occluded = (0.0 < t_closest < 1.0) and (dist_origin < body_radius_cm)
        if not occluded:
            vis += 1
    return vis / float(samples)


def check_geometry(status_entry, comp, props):
    location = props.get("location")
    eye = api.camera_location()
    api.check("пояс собран из меша quizy (mesh radius/height > 0)",
              (props.get("mesh_radius") or 0.0) > 1.0 and (props.get("mesh_height") or 0.0) > 1.0,
              "mesh_radius=%s mesh_height=%s (0 — SM_SaoHealthBar не загрузился)"
              % (props.get("mesh_radius"), props.get("mesh_height")))

    def val(key, ini_key):
        raw = props.get(key)
        if raw is None:
            raw = ini_value("SaoVR.Targets", ini_key)
        try:
            return float(raw)
        except (TypeError, ValueError):
            return None

    radius = val("radius", "BeltRadiusCm")
    height = val("height", "BeltHeightCm")
    arc_fraction = val("arc_fraction", "ArcFraction")
    bias = val("bias", "BeltYawBiasDeg")
    api.check("радиус кольца 42.5 см (очистка корпуса)", radius is not None and abs(radius - BELT_RADIUS_CM) <= 0.5,
              "radius=%s" % radius)
    api.check("высота полосы 5.525 см (-35% от 8.5 см)", height is not None and abs(height - BELT_HEIGHT_CM) <= 0.5,
              "height=%s" % height)
    api.check("дуга 78° (-35% от 1/3 кольца)", arc_fraction is not None
              and abs(arc_fraction - ARC_FRACTION) <= 0.01,
              "arc_fraction=%s" % arc_fraction)
    entry_arc = status_entry.get("arc")
    api.check("длина дуги 57.86 см (в статусе)", entry_arc is not None
              and abs(float(entry_arc) - ARC_LENGTH_CM) <= 0.5,
              "arc=%s" % entry_arc)

    api.check("поворот пояса по оси влево от «строго справа»: bias = 65°", bias is not None
              and abs(bias - BIAS_DEG) <= 1.0,
              "bias=%s (ini BeltYawBiasDeg)" % bias)

    # Проверка материала и параметров белого матового стекла пустой части пояса.
    blend_mode = props.get("fill_blend_mode")
    api.check("материал пояса M_SaoHealthBar_Fill полупрозрачный (BLEND_Translucent)",
              blend_mode is not None and "TRANSLUCENT" in blend_mode.upper(),
              "blend_mode=%s" % blend_mode)
    tc = props.get("track_color")
    tc_ok = tc is not None and float(tc.r) >= 0.9 and float(tc.g) >= 0.9 and float(tc.b) >= 0.9
    api.check("цвет пустой части пояса белый (TrackColor >= 0.9)", tc_ok,
              "track_color=%s" % tc)
    to = props.get("track_opacity")
    to_ok = to is not None and 0.10 <= float(to) <= 0.50
    api.check("непрозрачность пустой части полупрозрачная (0.10..0.50)", to_ok,
              "track_opacity=%s" % to)

    if location is None or bias is None:
        api.check("данные геометрии пояса прочитаны (location/bias)", False,
                  "location=%s bias=%s" % (location, bias))
        return None

    yaw_formula = expected_yaw(location, eye, float(bias))
    yaw_formula_strict = expected_yaw(location, eye, 0.0)
    api.check("фактический yaw пояса = ComputeBeltYawDegrees(пояс, глаза, bias)",
              abs(status_entry["yaw"] - yaw_formula) <= 2.0,
              "yaw=%.1f, формула=%.1f" % (status_entry["yaw"], yaw_formula))
    api.check("пояс реально повёрнут влево от «строго справа»",
              abs(yaw_formula - yaw_formula_strict) >= BIAS_DEG - 1.0,
              "bias=%.1f°" % (yaw_formula - yaw_formula_strict))

    # Экранная геометрия: концы дуги, центр противника и видимость >= 70%.
    ends = arc_points(location, status_entry["yaw"], radius or BELT_RADIUS_CM)
    start_scr = screen_of(ends[0])
    mid_scr = screen_of(ends[1])
    end_scr = screen_of(ends[2])
    center_scr = screen_of(location)
    api.log("экран дуги: начало (%.3f, %.3f), середина (%.3f, %.3f), конец (%.3f, %.3f), центр (%.3f, %.3f)"
            % (start_scr[0], start_scr[1], mid_scr[0], mid_scr[1], end_scr[0], end_scr[1], center_scr[0], center_scr[1]))

    inside = [p for p in (start_scr, mid_scr, end_scr)
              if 0.02 <= p[0] <= 0.98 and 0.02 <= p[1] <= 0.98]
    api.check("оба конца дуги и её середина в кадре (конец полосы виден)", len(inside) == 3,
              "start=%s end=%s" % (start_scr, end_scr))
    span = abs(end_scr[0] - start_scr[0])
    api.check("дуга не вырождается в ребро/точку (ширина > 2% кадра)", span >= 0.02,
              "ширина на экране %.3f" % span)

    vis_frac = _arc_visible_fraction(location, status_entry["yaw"], radius or BELT_RADIUS_CM, eye)
    api.check("видимая (не перекрытая противником) часть пояса >= 70%", vis_frac >= 0.70,
              "visible=%.1f%%" % (vis_frac * 100.0))

    leftmost_x = min(start_scr[0], end_scr[0])
    api.check("пояс заходит левее центра противника (не только на правой половине)",
              leftmost_x < center_scr[0] - 0.005,
              "leftmost_x=%.4f, center_x=%.4f" % (leftmost_x, center_scr[0]))

    # «Сдвинут левее»: сравниваем с гипотетическим «строго справа» (bias=0).
    strict_points = arc_points(location, yaw_formula_strict, radius or BELT_RADIUS_CM)
    strict_center = 0.5 * (screen_x(strict_points[0]) + screen_x(strict_points[2]))
    actual_center = 0.5 * (start_scr[0] + end_scr[0])
    api.check("пояс сдвинут левее, чем «строго справа»",
              actual_center <= strict_center - 0.001,
              "центр дуги %.4f против %.4f при bias=0 (экран x)" % (actual_center, strict_center))

    api.check("визуальный меш пояса виден", _visible(props.get("visual")),
              "BeltVisual=%s" % props.get("visual"))
    return {"yaw": status_entry["yaw"], "yaw_formula": yaw_formula,
            "visible_fraction": vis_frac,
            "screen": {"start": start_scr, "mid": mid_scr, "end": end_scr, "center": center_scr},
            "span": span, "actual_center": actual_center, "strict_center": strict_center}


def _visible(visual):
    if visual is None:
        return False
    try:
        return bool(api._call(lambda: visual.is_visible()))
    except Exception:  # noqa: BLE001
        return False


def check_fill(entry, target_name, expected_tier, label):
    api.check("HP-Р С—Р С•РЎРЏРЎРѓ %s: Р В·Р В°Р В»Р С‘Р Р†Р С”Р В° = HP%%" % label,
              abs(entry["belt_pct"] - entry["hp_pct"]) <= 1.0,
              "belt=%.0f%%, hp=%.0f%%" % (entry["belt_pct"], entry["hp_pct"]))
    tier = tier_name(entry["colour"])
    api.check("HP-Р С—Р С•РЎРЏРЎРѓ %s: РЎвЂ Р Р†Р ВµРЎвЂљ Р С—Р С•РЎР‚Р С•Р С–Р В° %s" % (label, expected_tier), tier == expected_tier,
              "colour=%s -> %s" % (entry["colour"], tier))


# --- HUD: Р С—Р С‘Р С”РЎРѓР ВµР В»РЎРЉР Р…Р В°РЎРЏ Р С—РЎР‚Р С•Р Р†Р ВµРЎР‚Р С”Р В° РЎвЂљРЎР‚Р ВµР С”Р В° Р С‘ Р В·Р В°Р В»Р С‘Р Р†Р С”Р С‘ ---------------------------------

def _project_root():
    # scenarios -> playtest -> Tools -> Р С—РЎР‚Р С•Р ВµР С”РЎвЂљ
    return os.path.dirname(os.path.dirname(os.path.dirname(
        os.path.dirname(os.path.abspath(__file__)))))


def read_png(path):
    """PNG (8 Р В±Р С‘РЎвЂљ, RGB/RGBA) -> (width, height, channels, bytes)."""
    with open(path, "rb") as fh:
        data = fh.read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("Р Р…Р Вµ PNG: %s" % path)
    pos = 8
    width = height = 0
    color = 0
    idat = b""
    while pos < len(data):
        length = struct.unpack(">I", data[pos:pos + 4])[0]
        ctype = data[pos + 4:pos + 8]
        chunk = data[pos + 8:pos + 8 + length]
        pos += 12 + length
        if ctype == b"IHDR":
            width, height, _depth, color = struct.unpack(">IIBB", chunk[:10])
        elif ctype == b"IDAT":
            idat += chunk
        elif ctype == b"IEND":
            break
    channels = {0: 1, 2: 3, 4: 2, 6: 4}[color]
    stride = width * channels
    raw = zlib.decompress(idat)
    out = bytearray(height * stride)
    prev = bytearray(stride)
    i = 0
    for y in range(height):
        ftype = raw[i]
        i += 1
        line = bytearray(raw[i:i + stride])
        i += stride
        if ftype == 1:
            for x in range(channels, stride):
                line[x] = (line[x] + line[x - channels]) & 255
        elif ftype == 2:
            for x in range(stride):
                line[x] = (line[x] + prev[x]) & 255
        elif ftype == 3:
            for x in range(stride):
                left = line[x - channels] if x >= channels else 0
                line[x] = (line[x] + ((left + prev[x]) >> 1)) & 255
        elif ftype == 4:
            for x in range(stride):
                a = line[x - channels] if x >= channels else 0
                b = prev[x]
                c = prev[x - channels] if x >= channels else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                line[x] = (line[x] + pr) & 255
        out[y * stride:(y + 1) * stride] = line
        prev = line
    return width, height, channels, bytes(out)


def _is_fill(r, g, b):
    green = g > 110 and g > r + 40 and b < 90
    yellow = r > 150 and g > 110 and b < 90
    red = r > 110 and g < 80 and b < 80
    return green or yellow or red


def _is_track(r, g, b):
    # Р СћРЎР‚Р ВµР С” Р С—Р С•РЎРѓР В»Р Вµ РЎвЂћР С‘Р С”РЎРѓР В°: РЎвЂљРЎвЂР СР Р…РЎвЂ№Р в„– РЎРѓР ВµРЎР‚Р С•-Р В·Р ВµР В»РЎвЂР Р…РЎвЂ№Р в„– (53..95), Р Р…Р Вµ Р С—Р В°Р Р…Р ВµР В»РЎРЉ Р С‘ Р Р…Р Вµ РЎРѓРЎвЂ Р ВµР Р…Р В°.
    return (30 <= r <= 115 and 40 <= g <= 125 and 30 <= b <= 115
            and abs(g - r) <= 45 and b <= g + 20 and not _is_fill(r, g, b))


def measure_hud_bar(path):
    """Р вЂќР В»Р С‘Р Р…Р В° Р С—Р С•Р В»Р С•РЎРѓРЎвЂ№ (РЎвЂљРЎР‚Р ВµР С”+Р В·Р В°Р В»Р С‘Р Р†Р С”Р В°) Р С‘ Р Т‘Р В»Р С‘Р Р…Р В° Р В·Р В°Р В»Р С‘Р Р†Р С”Р С‘ Р Р† Р С—Р С‘Р С”РЎРѓР ВµР В»РЎРЏРЎвЂ¦.

    Р РЋРЎвЂљРЎР‚Р С•Р С”РЎС“ Р Р†РЎвЂ№Р В±Р С‘РЎР‚Р В°Р ВµР С Р С—Р С• Р СР В°Р С”РЎРѓР С‘Р СРЎС“Р СРЎС“ Р С—Р С‘Р С”РЎРѓР ВµР В»Р ВµР в„– Р В·Р В°Р В»Р С‘Р Р†Р С”Р С‘: РЎР‚РЎРЏР Т‘ РЎР‚Р В°Р СР С”Р С‘ РЎвЂљР С•Р В¶Р Вµ РЎвЂљРЎвЂР СР Р…РЎвЂ№Р в„– Р С‘
    Р С‘Р Р…Р В°РЎвЂЎР Вµ Р Р†РЎвЂ№Р С‘Р С–РЎР‚РЎвЂ№Р Р†Р В°Р ВµРЎвЂљ Р С—Р С• Р Т‘Р В»Р С‘Р Р…Р Вµ, Р Т‘Р В°Р Р†Р В°РЎРЏ fill=0 Р С—РЎР‚Р С‘ Р В¶Р С‘Р Р†Р С•Р С HP.
    """
    width, height, channels, pix = read_png(path)

    def px(x, y):
        off = (y * width + x) * channels
        return pix[off], pix[off + 1], pix[off + 2]

    best_row = None
    best_fill = -1
    for y in range(40, min(240, height)):
        fill = 0
        for x in range(0, min(1100, width)):
            r, g, b = px(x, y)
            if _is_fill(r, g, b):
                fill += 1
        if fill > best_fill:
            best_fill = fill
            best_row = y

    if best_row is None:
        return None

    y = best_row
    fill_xs = [x for x in range(0, min(1100, width)) if _is_fill(*px(x, y))]
    if fill_xs:
        start = fill_xs[0]
        end = fill_xs[-1]
        # РЎР‚Р В°РЎРѓРЎв‚¬Р С‘РЎР‚РЎРЏР ВµР С Р Т‘Р С• Р С”РЎР‚Р В°РЎвЂР Р† Р С—Р С•Р В»Р С•РЎРѓРЎвЂ№: Р В·Р В°Р В»Р С‘Р Р†Р С”Р В°, РЎвЂљРЎР‚Р ВµР С” Р С‘Р В»Р С‘ РЎвЂљРЎвЂР СР Р…Р В°РЎРЏ РЎР‚Р В°Р СР С”Р В° (Р С—Р В°Р Р…Р ВµР В»РЎРЉ РЎРѓР Р†Р ВµРЎвЂљР В»Р В°РЎРЏ)
        def bar_pixel(x):
            r, g, b = px(x, y)
            return _is_fill(r, g, b) or _is_track(r, g, b) or (r < 130 and g < 130 and b < 130)

        gap = 0
        x = start
        while x > 0:
            if bar_pixel(x):
                gap = 0
                start = x
            else:
                gap += 1
                if gap > 2:
                    break
            x -= 1
        gap = 0
        x = end
        while x < min(1100, width) - 1:
            if bar_pixel(x):
                gap = 0
                end = x
            else:
                gap += 1
                if gap > 2:
                    break
            x += 1
        length = end - start + 1
        fill_count = sum(1 for x in range(start, end + 1) if _is_fill(*px(x, y)))
        track_rgb = None
        track_start = start + fill_count
        if track_start < end - 3:
            # Берём середину трека, а не кромку рамки/карточки: иначе средний цвет
            # зависит от того, сколько тёмной рамки попало в пробег.
            points = [px(min(track_start + 8 + i * 8, end - 2), y) for i in range(3)]
            track_rgb = tuple(sorted(c[i] for c in points)[1] for i in range(3))
        return (length, fill_count, y, start, end, track_rgb)

    # Р СњР ВµРЎвЂљ Р В·Р В°Р В»Р С‘Р Р†Р С”Р С‘ (0%): РЎРѓР В°Р СРЎвЂ№Р в„– Р Т‘Р В»Р С‘Р Р…Р Р…РЎвЂ№Р в„– РЎвЂљРЎР‚Р ВµР С”-РЎР‚РЎРЏР Т‘.
    best = None
    for y in range(40, min(240, height)):
        run = 0
        for x in range(0, min(1100, width)):
            if _is_track(*px(x, y)):
                run += 1
            else:
                run = 0
            if best is None or run > best[0]:
                best = (run, 0, y, 0, 0)
    return (best[0], 0, best[2], 0, 0, None) if best else None


def panel_patch_stats(path, x0=265, x1=298, y0=126, y1=138):
    """
    Яркость и разброс пикселей в окне, которое лежит ВНУТРИ ступенчатой
    полупрозрачной плашки (левый блок под ником, MakeMainPanelTexture) и не
    пересекается ни с полосой HP, ни с белым полем `100 / 100`.
    """
    width, height, channels, pix = read_png(path)
    values = []
    for y in range(max(0, y0), min(y1, height)):
        for x in range(max(0, x0), min(x1, width)):
            off = (y * width + x) * channels
            r, g, b = pix[off], pix[off + 1], pix[off + 2]
            values.append(0.299 * r + 0.587 * g + 0.114 * b)
    if not values:
        return 0.0, 0.0
    mean = sum(values) / len(values)
    var = sum((v - mean) ** 2 for v in values) / len(values)
    return mean, var ** 0.5


def check_hud_bar():
    pawn = api.player()
    widget = None

    def _find(p):
        if not p:
            return None
        for comp in p.get_components_by_class(unreal.WidgetComponent):
            candidate = comp.get_user_widget_object()
            if candidate and hasattr(candidate, "set_health"):
                return candidate
        return None

    if pawn is not None and unreal is not None:
        widget = api._call(_find, pawn)
    api.check("HUD-Р Р†Р С‘Р Т‘Р В¶Р ВµРЎвЂљ Р Р…Р В°Р в„–Р Т‘Р ВµР Р… (SaoHealthHudWidget Р Р† WidgetComponent)", widget is not None,
              "widget=%s" % widget)
    if widget is None:
        return

    shots = {}
    paths = {}
    # Панель HUD полупрозрачная (альфа 0.30), поэтому сквозь неё видно мир — и
    # зелень города попадала в скан «зелёной полосы». Для замера ставим голову
    # так, чтобы за плашкой было однородное небо: плашка привязана к камере и
    # в кадре не двигается, а фон становится предсказуемым.
    # Сдвигаемся на западный край поляны (-9720, 12400), за кроны всех 4 новых деревьев, и смотрим на светлое западное небо (pitch=38, yaw=0).
    if pawn is not None and unreal is not None:
        api._call(lambda p: p.set_actor_location(unreal.Vector(-9720.0, 12400.0, float(p.get_actor_location().z)), False, True), pawn)
        api.wait(0.2)
    api.head(0, 0, 160, 38, 0, 0)
    api.wait(1.0)
    for pct, tag in ((100, "100"), (50, "050"), (10, "010")):
        api._call(lambda w, value: w.set_health(float(value), 100.0), widget, pct)
        api.wait(0.5)
        shot_name = "hpbar_hud_%s" % tag
        api.shot(shot_name)
        api.wait(0.5)
        path = os.path.join(_project_root(), "Saved", "Playtests", "Shots", shot_name + ".png")
        paths[pct] = path
        try:
            shots[pct] = measure_hud_bar(path)
        except Exception as exc:  # noqa: BLE001
            api.log("HUD-Р В·Р В°Р СР ВµРЎР‚ %s Р Р…Р Вµ РЎС“Р Т‘Р В°Р В»РЎРѓРЎРЏ: %s" % (tag, exc))
            shots[pct] = None

    api._call(lambda w: w.set_health(100.0, 100.0), widget)

    for pct in (100, 50, 10):
        path = paths.get(pct)
        if not path:
            continue
        mean, _unused = panel_patch_stats(path)
        sky, _unused2 = panel_patch_stats(path, 680, 850, 126, 138)
        api.check("HUD bbox %d%%: панель полупрозрачная, а не чёрная" % pct,
                  mean >= 8.0 and mean < sky - 3.0,
                  "панель=%.0f/255, небо справа=%.0f/255" % (mean, sky))

    measured = {pct: m for pct, m in shots.items() if m}
    api.check("HUD-Р В±Р В°РЎР‚: РЎвЂљРЎР‚Р ВµР С” Р С—Р С•РЎРѓРЎвЂљР С•РЎРЏР Р…Р Р…Р С•Р в„– Р Т‘Р В»Р С‘Р Р…РЎвЂ№ Р Р…Р В° 100/50/10%",
              len(measured) == 3 and (max(m[0] for m in measured.values())
                                      - min(m[0] for m in measured.values())) <= 12,
              "; ".join("%d%%: len=%s fill=%s" % (pct, m[0] if m else None,
                                                  m[1] if m else None)
                        for pct, m in shots.items()))

    for pct in (100, 50, 10):
        m = shots.get(pct)
        ratio = (m[1] / m[0]) if m and m[0] else -1.0
        api.check("HUD-Р В±Р В°РЎР‚ %d%%: Р В·Р В°Р В»Р С‘Р Р†Р С”Р В° = %.0f%% Р С—Р С•Р В»Р С•РЎРѓРЎвЂ№ (РЎвЂљРЎР‚Р ВµР С” Р Р…Р Вµ Р С—РЎР‚Р С•Р С—Р В°Р Т‘Р В°Р ВµРЎвЂљ)" % (pct, pct),
                  m is not None and abs(ratio - pct / 100.0) <= (0.10 if pct == 100 else 0.07),
                  "fill=%s, len=%s, ratio=%.2f" % (m[1] if m else None,
                                                   m[0] if m else None, ratio))
        if pct == 50 and m:
            track = m[0] - m[1]
            api.check("HUD-Р В±Р В°РЎР‚ 50%: Р С—РЎС“РЎРѓРЎвЂљР В°РЎРЏ Р С—Р С•Р В»Р С•Р Р†Р С‘Р Р…Р В° Р Р†Р С‘Р Т‘Р Р…Р В° (РЎвЂљРЎР‚Р ВµР С” >= 30% Р С—Р С•Р В»Р С•РЎРѓРЎвЂ№)",
                      track >= 0.3 * m[0], "track=%d, len=%d" % (track, m[0]))

    # Панель полупрозрачная, поэтому фон проходит сквозь неё: прежние
    # проверки «трек не перекрашен небом» (B <= G) больше не применимы —
    # синева неба честно подмешивается. Осталось то, что важно игроку:
    # трек читается как тёмная полоса на плашке.
    for pct in (50, 10):
        m = shots.get(pct)
        rgb = m[5] if m and len(m) > 5 else None
        lum = (0.299 * rgb[0] + 0.587 * rgb[1] + 0.114 * rgb[2]) if rgb else None
        api.check("HUD-бар %d%%: трек виден как тёмная полоса" % pct,
                  lum is not None and lum < 90.0,
                  "track_rgb=%s, яркость=%s" % (rgb, None if lum is None else round(lum)))



def main():
    api.log("=== hpbar: Р С—Р С•РЎРЏРЎРѓ РЎРѓР Т‘Р Р†Р С‘Р Р…РЎС“РЎвЂљ Р В»Р ВµР Р†Р ВµР Вµ Р С‘ Р С”Р С•Р Р…Р ВµРЎвЂ  Р Р†Р С‘Р Т‘Р ВµР Р… ===")
    api.head(0, 0, 160, 0, 0, 0)
    api.wait(0.8)

    targets = _rig.find_actors("SaoTargetDummy")
    api.check("в мире есть тренировочная мишень (SaoTarget.Hit бьёт первую)",
              len(targets) >= 1, "мишеней: %d" % len(targets))
    if not targets:
        _rig.save_json("hpbar", {"error": "no target"})
        return
    target = targets[0]
    name = target.get_name()

    api.exec_command("SaoTarget.Reset")
    api.wait(0.3)
    status = read_status()
    entry = status.get(name)
    api.check("Р СР С‘РЎв‚¬Р ВµР Р…РЎРЉ Р ВµРЎРѓРЎвЂљРЎРЉ Р Р† SaoTarget.Status", entry is not None, "Р Р…Р ВµРЎвЂљ Р В·Р В°Р С—Р С‘РЎРѓР С‘ %r" % name)
    if entry is None:
        return

    comp = belt_component(target)
    api.check("HP-Р С—Р С•РЎРЏРЎРѓ Р Р…Р В°Р в„–Р Т‘Р ВµР Р… Р Р…Р В° Р СР С‘РЎв‚¬Р ВµР Р…Р С‘ (SaoHealthBeltComponent)", comp is not None,
              "Р Р…Р ВµРЎвЂљ Р С”Р С•Р СР С—Р С•Р Р…Р ВµР Р…РЎвЂљР В° SaoHealthBeltComponent")
    props = belt_props(comp) if comp is not None else {}
    geometry = check_geometry(entry, comp, props) if comp is not None else None
    check_fill(entry, name, "green", "Р С—РЎР‚Р С‘ Р С—Р С•Р В»Р Р…Р С•Р С HP")
    api.shot("hpbar_full")

    # 40%% HP -> Р В¶РЎвЂР В»РЎвЂљРЎвЂ№Р в„– Р С—Р С•РЎР‚Р С•Р С–.
    api.exec_command("SaoTarget.Hit 180")
    api.wait(0.4)
    status = read_status()
    entry = status.get(name, entry)
    check_fill(entry, name, "yellow", "Р С—РЎР‚Р С‘ 40% HP")
    if comp is not None:
        # Р В§Р С‘РЎвЂљР В°Р ВµР С Р вЂ”Р С’Р СњР С›Р вЂ™Р С›: props РЎРѓР Р…РЎРЏРЎвЂљРЎвЂ№ Р Т‘Р С• РЎС“РЎР‚Р С•Р Р…Р В°, Р В·Р Р…Р В°РЎвЂЎР ВµР Р…Р С‘Р Вµ 1.0 РЎвЂљР В°Р С РЎС“Р В¶Р Вµ РЎС“РЎРѓРЎвЂљР В°РЎР‚Р ВµР В»Р С•.
        fraction = api._call(lambda: comp.get_health_fraction())
        api.check("GetHealthFraction Р Р…Р В° Р С”Р С•Р СР С—Р С•Р Р…Р ВµР Р…РЎвЂљР Вµ = 0.40",
                  fraction is not None and abs(float(fraction) - 0.4) <= 0.05,
                  "fraction=%s" % fraction)
    api.shot("hpbar_wounded")

    # 10%% HP -> Р С”РЎР‚Р В°РЎРѓР Р…РЎвЂ№Р в„– Р С—Р С•РЎР‚Р С•Р С– (Р Р…Р Вµ РЎРѓР СР ВµРЎР‚РЎвЂљРЎРЉ: 300 HP, РЎРѓР Р…Р С‘Р СР В°Р ВµР С 90).
    api.exec_command("SaoTarget.Hit 90")
    api.wait(0.4)
    status = read_status()
    entry = status.get(name, entry)
    check_fill(entry, name, "red", "Р С—РЎР‚Р С‘ 10% HP")
    api.shot("hpbar_critical")

    # Р вЂ™Р С•Р В·Р Р†РЎР‚Р В°РЎвЂ°Р В°Р ВµР С Р СР С‘РЎв‚¬Р ВµР Р…РЎРЉ РЎвЂ Р ВµР В»Р С•Р в„–, РЎвЂЎРЎвЂљР С•Р В±РЎвЂ№ Р Р…Р Вµ Р Р†Р В»Р С‘РЎРЏРЎвЂљРЎРЉ Р Р…Р В° Р Т‘РЎР‚РЎС“Р С–Р С‘Р Вµ РЎРѓРЎвЂ Р ВµР Р…Р В°РЎР‚Р С‘Р С‘.
    api.exec_command("SaoTarget.Reset")
    api.wait(0.2)

    # HUD Р С‘Р С–РЎР‚Р С•Р С”Р В°: РЎвЂљРЎР‚Р ВµР С” Р С—Р С•РЎРѓРЎвЂљР С•РЎРЏР Р…Р Р…РЎвЂ№Р в„–, Р В·Р В°Р В»Р С‘Р Р†Р С”Р В° = HP% (100/50/10) + РЎвЂљРЎР‚Р С‘ РЎРѓР С”РЎР‚Р С‘Р Р…Р В°.
    api.exec_command("SaoTarget.SelfTest")
    st_line = api.wait_for(r"\[SaoTarget\.SelfTest\] PASS (\d+), FAIL (\d+)", 3.0)
    st_ok = False
    if st_line:
        m_st = re.search(r"PASS (\d+), FAIL (\d+)", st_line)
        st_ok = bool(m_st and int(m_st.group(1)) > 0 and int(m_st.group(2)) == 0)
    api.check("SaoTarget.SelfTest PASS (FAIL 0)", st_ok, "line=%r" % st_line)

    check_hud_bar()

    _rig.save_json("hpbar", {"target": name, "geometry": geometry,
                             "final": entry.get("line")})


_rig.run(main)


