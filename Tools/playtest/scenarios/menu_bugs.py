# Copyright quizy. Сценарий: 4 бага меню (хаптика руки, меч, панель, хаптика скилла).
#
# Что доказывает:
#   1) меню, открытое ЛЕВОЙ рукой, вибрирует В ЛЕВОЙ руке
#      (`PlaytestRig: haptic side=left`), а не всегда в правой;
#   2) свайп рукой с мечом меню НЕ открывает: в логе
#      `menu: swipe ignored — sword is held in the right hand`, и `Menu opened` нет;
#   3) палец не проходит сквозь панель: кончик указательного пальца (кость
#      index_03_*, та же точка, что видит меню) остаётся СНАРУЖИ плоскости панели
#      на толщину стены PanelWallCm (1.5 см), хотя кисть просит уйти на 12 см внутрь;
#      при этом кнопка всё ещё нажимается (`Finger press on button`);
#   4) вибрация скилла идёт в руку с мечом: меч в ЛЕВОЙ руке -> side=left
#      (SaoSkillAbilityBase::PlayHaptic берёт GetHeldHand).
#
# Почему не SaoMenuTouch для (1): отладочное нажатие не знает руки и вибрирует в
# резервную (HapticHand), поэтому сторону проверяем настоящим пальцем.
#
# Запуск:
#   cd Tools\playtest
#   .\run_script.ps1 -Script scenarios\menu_bugs.py -TimeoutSec 600

import math
import re

import api
import _rig

# Точка старта свайпа левой рукой (см, tracking space: X вперёд, Y вправо, Z от пола).
SWIPE_START = (32.0, -12.0, 168.0)
SWIPE_END = (32.0, -12.0, 112.0)
# Отступ кисти от точки свайпа = половина шага рельса (ButtonPitch 150 px * 0.06 = 9 см).
BUTTON_PITCH_CM = 9.0


def menu_actor():
    menus = _rig.find_actors("SaoVRMenuActor")
    return menus[0] if menus else None


def gesture_pose():
    """Поза жеста из `SaoMenuStatus`: 'grip' (жест взведён) или 'off'."""
    # Дренируем остаток _line_queue (например, `menu gesture:` от предыдущего close_menu),
    # чтобы wait_for прочитал ответ ИМЕННО этого SaoMenuStatus, а не устаревшую строку.
    api.read_lines(0.0)
    api.exec_command("SaoMenuStatus")
    line = api.wait_for(r"menu gesture: pose=\w+", 2.0) or ""
    match = re.search(r"pose=(\w+)", line)
    return match.group(1) if match else None


def force_gesture_pose(flag):
    """
    Взвести/снять позу жеста отладочной командой.

    PlaytestRig не доставляет OculusTouch_*_Grip_Axis в Enhanced Input (grip-кода
    в плагине нет), поэтому IA_MenuGrip в тестах не активируется; lead добавил
    exec `SaoMenuGestureDebug 1|0`, который ставит позу напрямую. Проверяем не
    команду, а её следствие — `menu gesture: pose=grip` в SaoMenuStatus.
    """
    api.exec_command("SaoMenuGestureDebug %d" % (1 if flag else 0))
    api.wait(0.15)
    return gesture_pose()


def menu_frame(menu):
    """(loc, forward, right, scale) панели. Панель вертикальна, поворот только yaw."""
    loc = api.actor_location(menu)
    rotation = api._call(lambda: menu.get_actor_rotation())
    scale = float(api._call(lambda: menu.get_actor_scale3d()).x)
    yaw = math.radians(float(rotation.yaw))
    forward = (math.cos(yaw), math.sin(yaw), 0.0)   # от панели к игроку
    right = (-math.sin(yaw), math.cos(yaw), 0.0)    # локальный +Y панели
    return loc, forward, right, scale


def panel_button_world(menu, index=2):
    """
    Мировой центр кнопки: CanvasToLocal(ButtonOffsetX=60 px, (i-2)*ButtonPitch).
    Локальные единицы — пиксели канвы, в сантиметры переводит масштаб актора.
    """
    loc, forward, right, scale = menu_frame(menu)
    offset_side = -60.0 * scale          # CanvasX=60 -> local Y=-60 px
    offset_up = -(index - 2) * 150.0 * scale
    x = loc.x + right[0] * offset_side
    y = loc.y + right[1] * offset_side
    z = loc.z + offset_up
    return _vec(x, y, z)


def _vec(x, y, z):
    # Свой вектор: unreal.Vector нельзя создавать из потока сценария.
    return _rig.Vec3(x, y, z)


def set_fingertip(target_world, offset, side="L", pitch=-20.0):
    """Поставить кисть так, чтобы кончик пальца попал в target_world."""
    hx, hy, hz = _rig.to_hand(_vec(target_world.x - offset.x,
                                    target_world.y - offset.y,
                                    target_world.z - offset.z))
    api.hand(side, hx, hy, hz, pitch=pitch)
    return (hx, hy, hz)


def close_menu():
    api.exec_command("SaoMenuClose")
    api.wait(0.5)
    api.read_lines(0.0)
    api.exec_command("SaoMenuStatus")
    line = api.wait_for(r"menu status: visible=0", 3.0)
    api.wait_for(r"menu gesture:", 0.5)
    return line


def bug_haptic_left():
    """Баг 1: меню открыто левой рукой -> вибрация нажатия в левую руку."""
    api.log("--- баг 1: меню левой рукой -> хаптика слева ---")
    close_menu()

    api.hand("L", SWIPE_START[0], SWIPE_START[1], SWIPE_START[2], pitch=-20)
    api.wait(0.6)
    in_frame, scr, loc = api.hand_frame_report("L")
    api.check("левая кисть в кадре перед свайпом", in_frame,
              "экран (%.2f, %.2f), мир (%.1f %.1f %.1f)" % (scr.x, scr.y, loc.x, loc.y, loc.z))

    ctrl = api.hand_location("L")
    tip = _rig.fingertip_world("L")
    api.check("кончик пальца левой кисти читается", tip is not None,
              "кость index_03_l на LeftHandMesh недоступна — без неё нажатие не проверить")
    # Вычитание векторов — только в игровом потоке: struct-операции unreal из
    # потока сценария движок не даёт (RuntimeError про main game thread).
    offset = api._call(lambda: tip - ctrl) if tip is not None else None

    api.grip("L", 1.0)
    api.wait(0.2)
    pose = force_gesture_pose(1)
    api.log("поза жеста перед свайпом: %s" % pose)
    api.check("поза жеста взведена (SaoMenuGestureDebug 1 -> pose=grip)", pose == "grip",
              "pose=%s — exec SaoMenuGestureDebug ещё не в этой сборке"
              " или поза сбрасывается" % pose)
    api.curve("L", SWIPE_END, duration=0.36, pitch=-40)

    # Свайп и открытие — пачкой: wait_for съел бы вторую строку из того же кадра.
    swipe_line = ""
    opened = None
    for line, _ in _rig.read_lines(r"swipe down: left|Menu opened", 3.0, silent=0.5):
        if "swipe down: left" in line:
            swipe_line = line
        if "Menu opened" in line:
            opened = line
    api.check("меню открылось свайпом левой руки", opened is not None,
              opened or "нет `Menu opened`; поза жеста перед свайпом: %s" % pose)

    swipe = re.search(
        r"swipe down: left ([0-9.]+) cm in ([0-9]+) ms .*start=\((-?[\d.]+) (-?[\d.]+) (-?[\d.]+)\)",
        swipe_line or "")
    api.check("свайп распознан по РЕАЛЬНОМУ кончику пальца (>= 18 см за <= 600 мс)",
              swipe is not None and float(swipe.group(1)) >= 18.0,
              swipe_line or "нет строки `swipe down: left ... cm ... ms ... start=(...)`")
    api.check("жест меню активен при зажатом грипе (pose=grip)", pose == "grip",
              "pose=%s — это блокер ввода IA_MenuGrip, а не проверяемый баг;"
              " дальше меню открываем debug-командой SaoMenuOpen" % pose)
    force_gesture_pose(0)
    if opened is None:
        # Жест не сработал (баг ввода) — остальные баги меню проверяем на панели,
        # открытой отладочной командой: хаптика/палец/упор от способа открытия не зависят.
        api.log("жест не открыл меню: продолжаю проверки через SaoMenuOpen")
        api.exec_command("SaoMenuOpen")
        opened = api.wait_for(r"Menu opened", 3.0)
        if opened is None:
            return None
    if offset is None:
        return None

    menu = menu_actor()
    api.check("актор меню найден", menu is not None, "api.actors('SaoVRMenuActor') пуст")
    if menu is None:
        return None

    if swipe is not None:
        start = _vec(float(swipe.group(3)), float(swipe.group(4)), float(swipe.group(5)))
        menu_loc = api.actor_location(menu)
        eye = api.camera_location()
        # Панель ставится ПО НАПРАВЛЕНИЮ свайпа, а дистанция зажимается
        # [MinSwipeOpenDistanceCm=55, Max=140] (SaoVRMenuActor.cpp:103), поэтому
        # сверяем угол, а не абсолютное расстояние: при старте в 36 см от глаз
        # меню законно уезжает на 55 см вдоль той же прямой.
        ax, ay = start.x - eye.x, start.y - eye.y
        bx, by = menu_loc.x - eye.x, menu_loc.y - eye.y
        a_len = math.sqrt(ax * ax + ay * ay)
        b_len = math.sqrt(bx * bx + by * by)
        cos_angle = (ax * bx + ay * by) / max(a_len * b_len, 1e-6)
        angle = math.degrees(math.acos(max(-1.0, min(1.0, cos_angle))))
        api.check("меню встало по направлению свайпа (дистанция зажата 55..140 см)",
                  angle <= 3.0 and 54.0 <= b_len <= 141.0,
                  "угол %.1f°, дистанция от глаз %.0f см (старт свайпа %.0f см)"
                  % (angle, b_len, a_len))
        api.check("высота панели = высота точки свайпа", abs(menu_loc.z - start.z) <= 2.0,
                  "меню z=%.1f, старт z=%.1f" % (menu_loc.z, start.z))

    box = panel_button_world(menu, 2)
    loc, forward, right, scale = menu_frame(menu)

    press_line = ""
    haptic_line = ""
    for attempt, depth in enumerate((1.5, 0.8, 2.2)):
        set_fingertip(_vec(box.x + forward[0] * depth,
                           box.y + forward[1] * depth,
                           box.z), offset)
        api.wait(0.9)          # MenuTime > 0.42 с + время на кадр касания
        # Нажатие и хаптику читаем одним окном: wait_for съел бы вторую строку
        # из того же кадра (они пишутся подряд).
        for line, _ in _rig.read_lines(
                r"Finger press on button|PlaytestRig: haptic side=", 1.4, silent=0.4):
            if "Finger press on button" in line:
                press_line = line
            if "haptic side=" in line:
                haptic_line = line
        if press_line:
            api.log("нажатие получилось с попытки %d (палец на %.1f см от плоскости)"
                    % (attempt + 1, depth))
            break

    press = press_line or None
    api.check("палец левой руки нажал кнопку меню", press is not None,
              "нет `Finger press on button <n>` — палец не дошёл до кнопки"
              " (проверь PanelWallCm/PressDistanceCm и геометрию канвы)")

    side = None
    if haptic_line:
        side = re.search(r"haptic side=(\w+)", haptic_line).group(1).lower()
    api.check("вибрация нажатия ушла в ЛЕВУЮ руку (открыта левой)",
              side == "left",
              (haptic_line or "нет `PlaytestRig: haptic side=...`")
              + (" — была рука %s" % side if side else ""))
    api.shot("menu_left_press")
    return {"press": press, "side": side}


def bug_sword_blocks_menu():
    """
    Баг 2: меч в руке -> свайп ЭТОЙ рукой меню не открывает.

    Guard блокирует только руку с оружием (вторая рука меню открывает законно),
    поэтому меч берём в ЛЕВУЮ и свайпаем левой — иначе тест ловит не тот путь.
    """
    api.log("--- баг 2: свайп рукой с мечом меню не открывает ---")
    close_menu()
    api.exec_command("SaoCombat.Equip L")
    equip = api.wait_for(r"\[SaoCombat\.Equip\] (hand=Left grabbed=1|already held=Left)", 2.5)
    api.check("меч в ЛЕВОЙ руке", equip is not None,
              equip or "нет `[SaoCombat.Equip] hand=Left grabbed=1`")
    if equip is None:
        return None

    api.hand("L", 40, -10, 165, pitch=-20)
    api.wait(0.6)
    api.grip("L", 1.0)
    api.wait(0.2)
    pose = force_gesture_pose(1)
    api.log("поза жеста с мечом в руке: %s" % pose)
    api.check("поза жеста взведена и с мечом в руке (pose=grip)", pose == "grip",
              "pose=%s — без жеста свайп не распознаётся, проверка запрета"
              " меню с мечом заблокирована" % pose)
    api.curve("L", (40, -10, 110), duration=0.36, pitch=-40)

    # Свайп, отказ и открытие — одним окном, ДО любого SaoMenuStatus:
    # wait_for/SaoMenuStatus съедают весь кадр и теряют соседние строки.
    swipe_line = ""
    ignored = None
    opened = None
    for line, _ in _rig.read_lines(
            r"swipe down: left|menu: swipe ignored|Menu opened", 2.5, silent=0.5):
        if "swipe down: left" in line:
            swipe_line = line
        elif "swipe ignored" in line:
            ignored = line
        elif "Menu opened" in line:
            opened = line
    force_gesture_pose(0)

    api.check("свайп левой рукой с мечом распознан", swipe_line != "",
              swipe_line or "нет строки `swipe down: left ...`")
    api.check("свайп с мечом отклонён guard-ом",
              ignored is not None and "sword is held in the left hand" in (ignored or ""),
              ignored or "нет `menu: swipe ignored — sword is held in the left hand`")
    api.check("меню НЕ открылось с мечом в свайпающей руке", opened is None,
              opened or "")

    api.exec_command("SaoMenuStatus")
    visible = api.wait_for(r"menu status: visible=(\d)", 2.0)
    api.check("меню реально скрыто после свайпа с мечом",
              visible is not None and "visible=0" in visible,
              visible or "нет `menu status: visible=0`")
    api.shot("menu_sword_blocked")
    return {"swipe": swipe_line, "ignored": ignored, "visible": visible}


def bug_panel_wall():
    """Баг 3: палец не проходит сквозь панель, кнопка при этом нажимается."""
    api.log("--- баг 3: палец упирается в панель ---")
    close_menu()
    api.exec_command("SaoMenuOpen")
    opened = api.wait_for(r"Menu opened", 3.0)
    api.check("меню открыто отладочной командой (SaoMenuOpen)", opened is not None,
              opened or "нет `Menu opened` — проверь SaoMenuOpen")

    menu = menu_actor()
    if opened is None or menu is None:
        return None

    api.hand("L", SWIPE_START[0], SWIPE_START[1], SWIPE_START[2], pitch=-20)
    api.wait(0.4)
    ctrl = api.hand_location("L")
    tip = _rig.fingertip_world("L")
    if tip is None:
        api.check("кончик пальца читается (нужен для проверки панели)", False,
                  "кость index_03_l недоступна")
        return None
    offset = api._call(lambda: tip - ctrl)

    loc, forward, right, scale = menu_frame(menu)
    box = panel_button_world(menu, 2)
    # Просим кисть уйти на 12 см ВНУТРЬ панели (игрок на +forward от плоскости).
    deep_tip = _vec(box.x - forward[0] * 12.0, box.y - forward[1] * 12.0, box.z)
    set_fingertip(deep_tip, offset)
    api.wait(0.5)

    now = _rig.fingertip_world("L")
    api.check("кончик пальца после упора читается", now is not None, "нет данных кости")
    if now is None:
        return None

    dist = _rig.dot(_vec(now.x - loc.x, now.y - loc.y, now.z - loc.z), forward)
    api.check("палец НЕ прошёл сквозь панель (остался снаружи плоскости)",
              dist >= 1.0,
              "кончик в %.2f см от плоскости; кисть просила войти на 12 см,"
              " значит упор не сработал" % dist)
    api.check("упор держит палец у стены (~1.5 см), а не отбрасывает далеко",
              1.0 <= dist <= 6.0,
              "кончик в %.2f см от плоскости (PanelWallCm=1.5)" % dist)

    # Кнопка всё ещё нажимается отладочным путём: упор не сломал ввод.
    api.exec_command("SaoMenuTouch 1")
    press = api.wait_for(r"Finger press on button 1", 2.0)
    api.check("кнопка нажимается при поднятой стене панели", press is not None,
              press or "нет `Finger press on button 1` после SaoMenuTouch 1")
    # Сразу вычитываем хаптику этого нажатия (она в резервной руке), иначе она
    # попадёт в окно проверки хаптики скилла и даст ложный right.
    _rig.read_lines(r"PlaytestRig: haptic side=", 1.0, silent=0.25)
    api.shot("menu_panel_wall")
    return {"tip_distance_cm": dist, "panel_wall_expected": 1.5}


def bug_skill_haptic_hand():
    """Баг 4: вибрация скилла идёт в руку с мечом (меч в левой)."""
    api.log("--- баг 4: хаптика скилла идёт в руку с мечом ---")
    close_menu()
    # Меч мог остаться в левой руке с бага 2/3 — Equip L тогда ответит already held.
    _rig.release_sword("R")
    api.wait(0.3)
    api.exec_command("SaoCombat.Equip L")
    equip = api.wait_for(r"\[SaoCombat\.Equip\] (hand=Left grabbed=1|already held=Left)", 2.5)
    api.check("меч в ЛЕВОЙ руке", equip is not None,
              equip or "нет `[SaoCombat.Equip] hand=Left grabbed=1` (меч занят правой?)")
    if equip is None:
        return None

    # Меню закрыто и кисть уходит в левый слот LeftUpper (-49.5, -49.5, 135) с зажатым курком.
    api.trigger("L", 1.0)
    api.hand("L", -49.5, -49.5, 135, pitch=-10)
    started = api.wait_for(r"Заряд начат", 2.5)
    api.check("заряд в левом слоте левой рукой (с курком)", started is not None,
              started or "нет `Заряд начат` — левая рука не попала в LeftUpper")

    # Хаптика заряда и строка готовности — ОДНИМ окном: haptic_lines съел бы
    # `Скилл заряжен` из того же кадра, и проверка готовности ложно падала.
    sides = []
    ready = ""
    for line, match in _rig.read_lines(
            r"PlaytestRig: haptic side=(\w+) amplitude=([0-9.]+)|Скилл заряжен", 2.8, silent=0.45):
        if "haptic side=" in line and match.group(1):
            sides.append((match.group(1).lower(), float(match.group(2))))
        elif "Скилл заряжен" in line:
            ready = line
    left = sum(1 for side, _ in sides if side == "left")
    right = sum(1 for side, _ in sides if side == "right")
    api.check("вибрация заряда идёт (есть строки PlaytestRig: haptic side=...)",
              len(sides) > 0, "строк хаптики нет за 2.8 с: %s" % (sides,))
    api.check("вибрация заряда ушла в ЛЕВУЮ руку (меч слева)",
              left > 0 and right == 0,
              "left=%d right=%d (ожидание: только left)" % (left, right))
    api.check("заряд дошёл до готовности (хаптика готовности тоже слева)", ready != "",
              ready or "нет `Скилл заряжен` за 2.8 с")
    api.shot("skill_haptic_left")
    api.trigger("L", 0.0)
    return {"left": left, "right": right, "sides": sides}


def main():
    api.log("=== menu_bugs: 4 бага меню ===")
    api.head(0, 0, 160, 0, 0, 0)
    api.wait(0.8)

    results = {}
    results["haptic_left"] = bug_haptic_left()
    results["sword"] = bug_sword_blocks_menu()
    results["panel"] = bug_panel_wall()
    results["skill_haptic"] = bug_skill_haptic_hand()
    _rig.save_json("menu_bugs", results)


_rig.run(main)