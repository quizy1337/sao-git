# Copyright quizy. Общие помощники playtest-сценариев sao_VR (НЕ сценарий).
#
# Здесь только то, что нужно всем сценариям и что легко проверить один раз:
#   * перевод мировой точки в координаты api.hand (X вперёд, Y вправо, Z от пола);
#   * взятие меча грипом (он лежит на столе в 1.9 м от старта — рукой не достать);
#   * чтение состояния по строкам лога (SaoTarget.Status, SaoBoar.Status...);
#   * единая обёртка run(): исключение в сценарии = FAIL, а не выход 6 без отчёта;
#   * короткий JSON рядом с логом прогона (Saved/Playtests/).
#
# Контракты лог-строк, которые ждут сценарии, перечислены в Docs/tests/README.md.
# Если строка не появилась, сценарий обязан сказать это словами, а не молча упасть.

import json
import math
import os
import re
import time
import traceback

from collections import namedtuple

# Вектор-кортеж для математики в скрипте. unreal.Vector создаётся только на
# игровом потоке; в потоке сценария он падает с "Attempted to access Unreal API
# from outside the main game thread" (проверено на boar.py).
Vec3 = namedtuple("Vec3", "x y z")

import api

try:
    import unreal
except Exception:  # noqa: BLE001 — вне UE модуль не нужен
    unreal = None

# Высота глаз после api.head(0, 0, 160, 0, 0, 0): по ней восстанавливаем пол.
EYE_Z_CM = 160.0
# GrabDistance из Config/DefaultGame.ini ([SaoVR.Skills] GrabDistance=35).
GRAB_DISTANCE_CM = 35.0


# --------------------------------------------------------------------------
# Ожидание и проверки
# --------------------------------------------------------------------------

def wait_match(pattern, timeout=3.0):
    """Ждать строку по regex. Вернуть (строка, match) или (None, None)."""
    line = api.wait_for(pattern, timeout)
    if line is None:
        return None, None
    return line, re.search(pattern, line)


def read_lines(pattern, timeout=1.5, silent=0.35):
    """
    Собрать ВСЕ новые строки лога по regex за окно.

    Почему не api.wait_for в цикле: wait_for читает из файла целый кусок (все
    строки кадра) и сдвигает позицию за него, возвращая только первую подошедшую.
    Для пачки строк одной команды (SaoTarget.Status, крестовый удар, хаптика)
    остальные терялись бы. Здесь читаем кусок сами и разбираем каждую строку.
    """
    rx = re.compile(pattern)
    matches = []
    deadline = time.time() + float(timeout)
    last_match = 0.0
    reader = getattr(api, "_read_log", None)
    while time.time() < deadline:
        if reader is not None:
            lines = reader()
        else:  # страховка на случай смены внутреннего API
            line = api.wait_for(pattern, 0.2)
            lines = [line] if line else []
        for line in lines:
            found = rx.search(line)
            if found:
                matches.append((line, found))
                last_match = time.time()
        if matches and (time.time() - last_match) > silent:
            break
        time.sleep(0.03)
    return matches


# --------------------------------------------------------------------------
# Поиск акторов и координаты
# --------------------------------------------------------------------------

def find_actors(class_name):
    """Акторы класса, но без падения, если класс не загружен в этом прогоне."""
    try:
        return list(api.actors(class_name) or [])
    except Exception as exc:  # noqa: BLE001 — сценарий должен сказать причину сам
        api.log("акторы %s недоступны: %s" % (class_name, exc))
        return []


def yaw_radians():
    """Yaw игрока в радианах. Контракт api.player_yaw() — всегда градусы (UE Rotator.Yaw)."""
    return math.radians(float(api.player_yaw()))


def to_hand(world_point, camera=None):
    """
    Мировая точка -> координаты api.hand (tracking space).

    X вперёд, Y вправо, Z от пола под игроком. Пол восстанавливаем по камере:
    после api.head(0,0,160) камера висит ровно на 160 см над полом.
    """
    if camera is None:
        camera = api.camera_location()
    yaw = yaw_radians()
    dx = float(world_point.x) - float(camera.x)
    dy = float(world_point.y) - float(camera.y)
    dz = float(world_point.z) - float(camera.z)
    cos_y, sin_y = math.cos(yaw), math.sin(yaw)
    return (dx * cos_y + dy * sin_y, -dx * sin_y + dy * cos_y, dz + EYE_Z_CM)


def horizontal_distance_cm(a, b):
    dx = float(a.x) - float(b.x)
    dy = float(a.y) - float(b.y)
    return math.sqrt(dx * dx + dy * dy)


def find_sword():
    swords = find_actors("SaoWeaponActor")
    for sword in swords:
        if sword is not None:
            return sword
    return None


def grab_sword(side="R", attempts=3, log_what="меч взят грипом"):
    """
    Взять меч в руку.

    Путь 1 (быстрый, штатный для тестов): exec `SaoCombat.Equip L|R` — берёт
    оружие без проверки дистанции (SaoCombatConsole.cpp).

    Путь 2 (как живой игрок): кисть ставится в рукоять и сжимается грип.
    Меч лежит на столе в (RestSwordX, RestSwordY) из DefaultGame.ini — ~1.9 м
    от PlayerStart; рукой не достать, поэтому тест ставит кисть В рукоять
    (tracking space это позволяет). На механику хвата не влияет: GrabDistance=35 см.
    """
    want = "Left" if side.upper().startswith("L") else "Right"
    api.exec_command("SaoCombat.Equip %s" % side.upper()[0])
    line = api.wait_for(r"\[SaoCombat\.Equip\] hand=%s grabbed=(\d)" % want, 2.0)
    if line is not None and re.search(r"grabbed=1", line):
        api.wait(0.2)
        api.log("%s (SaoCombat.Equip): %s" % (log_what, line))
        return True, line

    for attempt in range(attempts):
        sword = find_sword()
        if sword is None:
            return False, "ASaoWeaponActor не найден в мире (SaoSkills не создал оружие?)"

        hilt = api.actor_location(sword)
        hand = to_hand(hilt)
        api.hand(side, hand[0], hand[1], hand[2], pitch=-30)
        api.wait(0.2)
        api.grip(side, 1.0)
        line = api.wait_for(r"Меч взят грипом", 1.5)
        if line:
            api.wait(0.2)
            api.log("%s (попытка %d): %s" % (log_what, attempt + 1, line))
            return True, line

        # Меч мог откатиться/упасть: шаг к нему и новая попытка.
        api.grip(side, 0.0)
        api.stick("L", y=1.0)
        api.wait(0.25)
        api.stick("L", y=0.0)
    return False, "грип не взял меч за %d попытки (GrabDistance=%.0f см)" % (
        attempts, GRAB_DISTANCE_CM)


def release_sword(side="R"):
    api.grip(side, 0.0)
    api.wait(0.4)


def bone_world_space():
    """
    Значение EBoneSpaces для «мировых» координат.

    В 5.8 это namespace-энум (SkinnedMeshComponent.h:135), и Python отдаёт его
    значения в SCREAMING_SNAKE: `unreal.BoneSpaces.WORLD_SPACE` (проверено в игре:
    dir(BoneSpaces) = ['COMPONENT_SPACE', 'WORLD_SPACE', ...]; ни WORLD, ни
    WorldSpace не существуют). int/str не нативизируются — нужен именно элемент.
    """
    spaces = getattr(unreal, "BoneSpaces", None)
    for name in ("WORLD_SPACE", "WorldSpace", "WORLD", "World"):
        if spaces is not None and hasattr(spaces, name):
            return getattr(spaces, name)
    raise RuntimeError("нет unreal.BoneSpaces.WORLD_SPACE: %r" % (dir(spaces),))


def hand_pose_component(side="L"):
    """UPoseableMeshComponent видимой кисти (LeftHandMesh/RightHandMesh)."""
    if unreal is None:
        return None
    want = {"HandLeftMesh", "LeftHandMesh"} if side.upper().startswith("L") \
        else {"HandRightMesh", "RightHandMesh"}
    pawn = api.player()

    def _find():
        for comp in pawn.get_components_by_class(unreal.PoseableMeshComponent):
            if comp is not None and comp.get_name() in want:
                return comp
        return None

    try:
        return api._call(_find)
    except Exception as exc:  # noqa: BLE001
        api.log("компонент кисти %s не найден: %s" % (side, exc))
        return None


def fingertip_world(side="L"):
    """
    Мировая точка кончика указательного пальца ВИДИМОЙ кисти (кость index_03_*).

    Это ровно та точка, которой меню считает касание и упор в панель
    (VRPlayerPawn.cpp: ClampHandsToMenuPanel → SetFingertipsForHand), поэтому
    по ней проверяется «палец не проходит сквозь панель» без новых exec-команд.
    """
    if unreal is None:
        return None
    bone = "index_03_l" if side.upper().startswith("L") else "index_03_r"
    space = bone_world_space()
    pawn = api.player()
    want = {"HandLeftMesh", "LeftHandMesh"} if side.upper().startswith("L") \
        else {"HandRightMesh", "RightHandMesh"}

    def _read():
        for comp in pawn.get_components_by_class(unreal.PoseableMeshComponent):
            if comp is None or comp.get_name() not in want:
                continue
            return comp.get_bone_location_by_name(bone, space)
        return None

    try:
        return api._call(_read)
    except Exception as exc:  # noqa: BLE001
        api.log("кончик пальца %s не прочитан: %s" % (side, exc))
        return None


def bone_world(component, bone_name):
    """Мировая точка произвольной кости компонента (через тот же BoneSpaces)."""
    if unreal is None or component is None:
        return None
    space = bone_world_space()

    def _read():
        return component.get_bone_location_by_name(bone_name, space)

    try:
        return api._call(_read)
    except Exception as exc:  # noqa: BLE001
        api.log("кость %s не прочитана: %s" % (bone_name, exc))
        return None


def bone_names(component):
    """Список костей компонента (для диагностики/поиска имени)."""
    if unreal is None or component is None:
        return []
    try:
        return api._call(lambda: [str(component.get_bone_name(i))
                                  for i in range(component.get_num_bones())])
    except Exception:  # noqa: BLE001
        return []


def dot(a, b):
    return float(a.x) * b[0] + float(a.y) * b[1] + float(a.z) * b[2]


def health_of(actor):
    """HP актора через его UHealthComponent (BlueprintPure GetHealth)."""
    if unreal is None or actor is None:
        return None

    def _read():
        comp = actor.get_component_by_class(unreal.HealthComponent)
        return float(comp.get_health()) if comp else None

    try:
        return api._call(_read)
    except Exception as exc:  # noqa: BLE001
        api.log("HP %s не прочитан: %s" % (actor, exc))
        return None


def haptic_lines(duration=1.2):
    """Собрать все `PlaytestRig: haptic side=<side> amplitude=..` за окно."""
    pattern = r"PlaytestRig: haptic side=(\w+) amplitude=([0-9.]+)"
    return [(match.group(1).lower(), float(match.group(2)))
            for _, match in read_lines(pattern, duration, silent=0.3)]


# --------------------------------------------------------------------------
# Разбор состояний из лога
# --------------------------------------------------------------------------

def read_targets(timeout=1.5):
    """SaoTarget.Status -> {name: (hp, max_hp)}. Каждая строка: `[i] Name hp=a/b ...`."""
    api.exec_command("SaoTarget.Status")
    pattern = r"\[\d+\] (\S+) hp=([0-9.]+)/([0-9.]+)"
    found = {}
    for line, match in read_lines(pattern, timeout, silent=0.4):
        found[match.group(1)] = (float(match.group(2)), float(match.group(3)))
    return found


# Разбор урона БЕЗ имени цели: имя добавляется в шаблон на месте.
BLADE_BREAKDOWN_RE = (
    r"base (?P<base>[\d.]+) x speed (?P<speed>[\d.]+) "
    r"\((?P<speed_mps>[\d.]+) m/s\) x coverage (?P<cov>[\d.]+) \((?P<cov_cm>[\d.]+) cm\) "
    r"x zone (?P<zone>\w+) (?P<zone_mul>[\d.]+) = (?P<final>[\d.]+) "
    r"\(applied (?P<applied>[\d.]+)")


def read_blade_hits(target=None, timeout=1.6):
    """
    Собрать все строки `BLADE HIT <target>: base ... x zone ... = ... (applied ...)`.

    target=None — любые цели (тогда имя берётся из строки). Это убирает гонку
    `wait_for("BLADE HIT")`: строки читаются пачкой и фильтруются по имени,
    поэтому HP можно сверять именно с той целью, по которой был удар.
    """
    pattern = (r"BLADE HIT %s: " % re.escape(target)) if target else r"BLADE HIT (?P<target>\S+): "
    hits = []
    for line, match in read_lines(pattern + BLADE_BREAKDOWN_RE, timeout, silent=0.4):
        hits.append({
            "target": target if target else match.group("target"),
            "zone": match.group("zone"),
            "zone_mul": float(match.group("zone_mul")),
            "speed_mps": float(match.group("speed_mps")),
            "coverage_cm": float(match.group("cov_cm")),
            "applied": float(match.group("applied")),
            "final": float(match.group("final")),
            "line": line,
        })
    return hits


def save_json(name, payload):
    """Короткая сводка рядом с логом: Saved/Playtests/<name>.json."""
    path = None
    try:
        base = None
        try:
            base = os.path.join(unreal.Paths.project_saved_dir(), "Playtests")
        except Exception:  # noqa: BLE001 — в игре Paths может быть не тот
            log_path = os.environ.get("PLAYTEST_LOG", "")
            base = os.path.dirname(log_path) if log_path else None
        if not base:
            return None
        os.makedirs(base, exist_ok=True)
        path = os.path.join(base, "%s.json" % name)
        with open(path, "w", encoding="utf-8") as fh:
            json.dump(payload, fh, ensure_ascii=False, indent=2, default=str)
        api.log("JSON сводки: %s" % path)
    except Exception as exc:  # noqa: BLE001 — сводка не должна валить сценарий
        api.log("JSON сводки не записан: %s" % exc)
    return path


def run(main):
    """
    Единая точка входа сценария.

    Исключение в сценарии — это FAIL с traceback, а не выход 6 «скрипт не дошёл
    до finish()»: иначе агент видит «нет результата» и не знает, где упало.
    """
    try:
        main()
    except Exception:  # noqa: BLE001
        api.log_error("[scenario] исключение:\n%s" % traceback.format_exc())
        api.check("сценарий дошёл до конца без исключений", False, "traceback в логе выше")
    return api.finish()