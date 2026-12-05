# Copyright quizy. API полного управления игроком из Python-скрипта.
#
# Скрипт исполняется ВНУТРИ игры (UnrealEditor.exe -game) и делает ровно то, что
# делает живой игрок: двигает голову и кисти, жмёт грип/триггер/стики/клавиши,
# читает состояние мира. Ввод идёт через тот же PlayerInput, что у настоящего
# контроллера (плагин PlaytestRig), поэтому игра не знает, что шлема нет.
#
# Пример:
#     import api
#     api.head(0, 0, 160)
#     api.hand("R", 30, 20, 120, pitch=-40)
#     api.grip("R", 1.0)
#     api.curve("R", (30, 20, 70), 0.3)
#     api.wait_for("Menu opened", 2.0)
#     api.check("меню открылось", api.wait_for("menu status: visible=1", 2.0) is not None)
#     api.finish()
#
# Координаты — сантиметры в tracking space: X вперёд, Y вправо, Z вверх, начало —
# пол под игроком. Для стоящего игрока голова ≈ (0, 0, 160), кисть ≈ (±18, 28, 115).

from collections import deque
import os
import re
import sys
import time

import unreal

_lib = unreal.PlaytestRigLibrary
_log_path = os.environ.get("PLAYTEST_LOG", "")
_log_pos = {"pos": 0}
_line_queue = deque()
_results = []
_hand = {}
_rot = {}


# --------------------------------------------------------------------------
# Ядро
# --------------------------------------------------------------------------

def wait(seconds):
    """Ждать указанное игровое время (sleep не блокирует поток игры)."""
    end = time.time() + float(seconds)
    while time.time() < end:
        time.sleep(0.02)


def exec_command(command):
    """
    Консольная команда игры: Playtest.*, SaoMenuStatus, SaoTarget.* и т.д.
    Из потока скрипта уходит через мост в игровой поток (по кадру), иначе все
    команды схлопнулись бы в один кадр и игра не увидела бы ни свайпа, ни удержания.
    """
    command = str(command)
    bridge = sys.modules.get("_bridge")
    if bridge is not None and bridge.is_running():
        bridge.submit(command)
    else:
        _lib.exec_command(command)
    return command


def _call(fn, *args):
    """Выполнить обращение к Unreal API: в игровом потоке, через мост."""
    bridge = sys.modules.get("_bridge")
    if bridge is not None and bridge.is_running():
        return bridge.submit_call(fn, *args)
    return fn(*args)


def log(message):
    unreal.log("[playtest] %s" % message)


def log_error(message):
    unreal.log_error("[playtest] %s" % message)


def _poll_log_lines():
    """Дочитать завершённые строки лога (до последнего '\\n') в _line_queue."""
    if not _log_path or not os.path.isfile(_log_path):
        return
    try:
        with open(_log_path, "rb") as fh:
            fh.seek(0, os.SEEK_END)
            size = fh.tell()
            if size < _log_pos["pos"]:
                _log_pos["pos"] = 0
            fh.seek(_log_pos["pos"])
            raw = fh.read()
    except OSError:
        return
    last_nl = raw.rfind(b"\n")
    if last_nl < 0:
        return
    complete = raw[:last_nl + 1]
    if _log_pos["pos"] == 0 and complete.startswith(b"\xef\xbb\xbf"):
        complete = complete[3:]
    _log_pos["pos"] += last_nl + 1
    text = complete.decode("utf-8", errors="replace")
    for raw_line in text.split("\n"):
        line = raw_line.rstrip("\r")
        if line.strip():
            _line_queue.append(line)


def _read_log():
    """Прочитать новые строки игрового лога, включая буфер _line_queue (нужен -abslog / PLAYTEST_LOG)."""
    _poll_log_lines()
    if not _line_queue:
        return []
    lines = list(_line_queue)
    _line_queue.clear()
    return lines


def wait_for(pattern, timeout=5.0):
    """
    Ждать строку лога по regex. Возвращает найденную строку или None.
    Читает построчно из _line_queue и не теряет следующие строки того же куска.
    """
    rx = re.compile(pattern)
    deadline = time.time() + float(timeout)
    while True:
        for polled in (False, True):
            if polled:
                _poll_log_lines()
            while _line_queue:
                line = _line_queue.popleft()
                if rx.search(line):
                    return line
        if time.time() >= deadline:
            return None
        time.sleep(0.05)


def read_lines(seconds=0.5):
    """
    Все новые строки лога за указанное время (список).

    Сначала забирает неразобранные строки из _line_queue (оставленные
    предыдущим wait_for), затем дочитывает новые завершённые строки до конца окна.
    """
    end = time.time() + float(seconds)
    collected = []
    while True:
        collected.extend(_read_log())
        if time.time() >= end:
            return collected
        time.sleep(0.05)


def check(name, condition, detail=""):
    """
    Утверждение скрипта: PASS/FAIL в лог и в итог.

    При FAIL по видимости/позе печатается WARNING с подсказкой — чтобы агент,
    который пишет скрипт, сразу видел, ЧТО именно поправить (рука вне кадра,
    меню вне кадра, слишком далеко и т.п.), а не просто «что-то не так».
    """
    ok = bool(condition)
    _results.append((name, ok, detail))
    text = "%s  %s%s" % ("PASS" if ok else "FAIL", name, (" — " + str(detail)) if detail else "")
    (unreal.log if ok else unreal.log_error)("[playtest] %s" % text)

    if not ok:
        lowered = name.lower()
        if "кадр" in lowered or "видит" in lowered:
            unreal.log_warning(
                "[playtest] WARNING: объект не в кадре камеры. Проверь позу: "
                "для глаза игрока X — вперёд, Y — вправо, Z — вверх от пола; "
                "голова обычно (0,0,160), кисть (±18..40, 5..25, 110..175). "
                "Трекер в VR смотрит вперёд — позы сзади и за пределами кадра нереалистичны.")
        elif "дистанц" in lowered:
            unreal.log_warning(
                "[playtest] WARNING: неверная дистанция. Меню живёт на 35..250 см от глаз; "
                "ближе/дальше оно либо не откроется, либо сразу закроется по CloseDistanceCm.")

    return ok


def finish(expected_min=1):
    """Итог: пишет сводку, которую ловит раннер."""
    min_checks = max(1, int(expected_min))
    if len(_results) < min_checks:
        check(
            "нет выполненных проверок" if len(_results) == 0 else "выполнены все ожидаемые проверки",
            False,
            "checks=%d (ожидалось >= %d)" % (len(_results), min_checks),
        )
    passed = sum(1 for _, ok, _ in _results if ok)
    failed = len(_results) - passed
    verdict = "PASS" if (failed == 0 and len(_results) > 0) else "FAIL"
    unreal.log("[playtest] RESULT %s (checks=%d, failed=%d)" % (verdict, len(_results), failed))
    return verdict


# --------------------------------------------------------------------------
# Игрок: голова и руки
# --------------------------------------------------------------------------

def head(x, y, z, pitch=0.0, yaw=0.0, roll=0.0):
    """Поза HMD."""
    return exec_command("Playtest.Head %s %s %s %s %s %s" % (x, y, z, pitch, yaw, roll))


# --------------------------------------------------------------------------
# Человечность: тремор, дрейф, задержки, нелинейность жеста.
#
# Живой игрок не держит руку идеально: у него дрожание 8–12 Гц амплитудой
# 0.2–0.8 см, поза медленно уплывает, реакция запаздывает на 80–250 мс,
# а жест начинается с разгона, идёт быстрее в середине и с перелётом в конце.
# Тест без этого проверяет «робота», а не игрока.
# --------------------------------------------------------------------------

HUMAN = {
    "enabled": True,
    "tremor_cm": 0.35,      # амплитуда дрожания руки
    "tremor_hz": 9.5,       # частота тремора (физиологический тремор 8–12 Гц)
    "head_tremor_cm": 0.15,  # голова дрожит слабее рук
    "latency_ms": (80, 220),  # задержка реакции на решение
    "curve_jitter_cm": 0.6,   # боковой увод жеста
    "overshoot": 0.04,        # перелёт в конце жеста, доля пути
    "_thread": None,
    "_stop": False,
}

# Истина, если тремор делает сам плагин (XR-слой). Тогда api не дублирует шум.
_PLUGIN_TREMOR = True


def human(enabled=True, tremor_cm=None, latency_ms=None):
    """
    Включить/выключить человеческие несовершенства.

    Сам тремор живёт В ПЛАГИНЕ (XR-слой): поза из GetCurrentPose()/IMotionController
    уже дрожит, поэтому его видят все сценарии и скрипты без настройки. Здесь мы
    только переключаем его и добавляем свою задержку реакции на действие.
    Выключить тремор: human(False) или флаг -PlaytestNoTremor.
    """
    HUMAN["enabled"] = bool(enabled)
    if tremor_cm is not None:
        HUMAN["tremor_cm"] = float(tremor_cm)
    if latency_ms is not None:
        HUMAN["latency_ms"] = tuple(latency_ms)

    exec_command("Playtest.Human %d" % (1 if enabled else 0))
    log("человечность: %s (тремор плагина, задержка %s мс)" % (
        "вкл" if enabled else "выкл", HUMAN["latency_ms"]))
    return HUMAN["enabled"]


def _noise(amplitude):
    """Гауссов шум с заданной амплитудой (стандартное отклонение)."""
    import random
    return random.gauss(0.0, amplitude)


def _tremor_offset():
    """Текущее смещение от тремора: две синусоиды + шум (как у живой руки)."""
    import math
    import time as _t
    if not HUMAN["enabled"] or HUMAN["tremor_cm"] <= 0.0:
        return (0.0, 0.0, 0.0)
    now = _t.time()
    phase = 2.0 * math.pi * HUMAN["tremor_hz"] * now
    amp = HUMAN["tremor_cm"]
    return (
        amp * (0.6 * math.sin(phase) + 0.4 * _noise(0.5)),
        amp * (0.6 * math.sin(phase * 1.27 + 1.1) + 0.4 * _noise(0.5)),
        amp * 0.5 * (math.sin(phase * 0.83 + 2.3) + _noise(0.5)),
    )


def react():
    """Человеческая задержка перед действием (80–220 мс по умолчанию)."""
    import random
    if not HUMAN["enabled"]:
        return
    lo, hi = HUMAN["latency_ms"]
    time.sleep(random.uniform(lo, hi) / 1000.0)


def hand(side, x, y, z, pitch=0.0, yaw=0.0, roll=0.0, tremor=True):
    """
    Поза кисти. side: 'L'/'R'. Координаты — от пола под игроком, X вперёд.

    При включённой человечности (по умолчанию) к позе примешивается тремор:
    живой игрок не удерживает руку идеально. Отключить: hand(..., tremor=False).

    Если X <= 0 (рука за спиной) или Z выше головы — это нереалистично для VR:
    трекер смотрит вперёд, и такой жест игра не увидит. Пишем warning сразу,
    чтобы ошибка в скрипте была видна без разбора логов.
    """
    if float(x) <= 0.0:
        warn("рука позади игрока (X=%.1f): в VR трекер спереди, жест не будет виден. "
             "Поставь X вперёд (например 20..45 см)." % float(x))
    if float(z) > 210.0:
        warn("рука выше головы (Z=%.1f): потолок трекинга и кадра кончается раньше. "
             "Держи Z в 90..180 см." % float(z))

    key = side.upper()[0]
    _hand[key] = (float(x), float(y), float(z))
    _rot[key] = (float(pitch), float(yaw), float(roll))

    dx, dy, dz = _tremor_offset() if (tremor and not _PLUGIN_TREMOR) else (0.0, 0.0, 0.0)
    return exec_command("Playtest.Hand %s %s %s %s %s %s %s" % (
        side, x + dx, y + dy, z + dz, pitch, yaw, roll))


def curve(side, target, duration=0.3, steps=12, pitch=None):
    """
    Провести кисть в точку по кадрам — как живая рука.

    При включённой человечности жест получается «человеческим»:
      * разгон в начале и торможение в конце (а не равномерная скорость);
      * небольшой боковой увод (рука не идёт по линейке);
      * перелёт в конце и возврат (overshoot — типично для человека);
      * тремор поверх всего (см. HUMAN).
    Отключить: human(False).
    """
    import math
    import random

    key = side.upper()[0]
    fx, fy, fz = _hand.get(key, (30.0, 28.0, 120.0))
    fp, fyaw, froll = _rot.get(key, (-35.0, 0.0, 0.0))
    tx, ty, tz = target
    tp = fp if pitch is None else float(pitch)

    if duration < 0.15:
        warn("жест быстрее 0.15 с: детектор свайпа (>=0.18 м, <=0.60 с) может не успеть "
             "увидеть движение. Возьми duration 0.25..0.45 с.")
    if duration > 0.8:
        warn("жест медленнее 0.8 с: свайп меню считается только до 0.60 с — "
             "уменьши duration.")

    # Перелёт: конец чуть дальше цели, затем возврат на последнем шаге.
    overshoot = HUMAN["overshoot"] if HUMAN["enabled"] else 0.0
    ex = fx + (tx - fx) * (1.0 + overshoot)
    ey = fy + (ty - fy) * (1.0 + overshoot)
    ez = fz + (tz - fz) * (1.0 + overshoot)

    # Боковой увод жеста (перпендикулярно движению), плавно нарастает и спадает.
    jitter = HUMAN["curve_jitter_cm"] if HUMAN["enabled"] else 0.0
    jy = random.uniform(-jitter, jitter)
    jx = random.uniform(-jitter * 0.3, jitter * 0.3)

    for i in range(1, steps + 1):
        t = i / float(steps)
        # Человеческий профиль скорости: медленный старт, разгон, торможение.
        s = 0.5 - 0.5 * math.cos(math.pi * t)
        bump = math.sin(math.pi * t) if i < steps else 0.0

        x = fx + (ex - fx) * s + jx * bump
        y = fy + (ey - fy) * s + jy * bump
        z = fz + (ez - fz) * s
        if i == steps:
            # Финальный кадр — точно в цель (после перелёта).
            x, y, z = tx, ty, tz

        hand(side, x, y, z, fp + (tp - fp) * s, fyaw, froll)
        wait(duration / float(steps))


# --------------------------------------------------------------------------
# Контроллеры и клавиатура
# --------------------------------------------------------------------------

def axis(key, value):
    """Держать ось: 'OculusTouch_Right_Grip_Axis', 'Gamepad_LeftX', 'MouseX'."""
    return exec_command("Playtest.Axis %s %s" % (key, value))


def grip(side, value):
    """
    Грип контроллера (0..1): гнёт средний/безымянный/мизинец.

    Шлём и аналоговую ось, и цифровое нажатие — как настоящий драйвер: игра
    гнёт пальцы по нажатию (проверено: Grip_Axis=1.0 не активировал действие,
    а Grip_Click дал gripAlpha=1.00).
    """
    key = grip_key(side)
    axis(key, value)

    click_key = key.replace("_Axis", "_Click")
    if click_key != key:
        if float(value) > 0.5:
            key_down(click_key)
        else:
            key_up(click_key)
    return key


def trigger(side, value):
    """Триггер контроллера (0..1): гнёт указательный палец. Имя зависит от профиля шлема."""
    return axis(trigger_key(side), value)


def stick(side, x=0.0, y=0.0):
    """Стик: y — вперёд/назад, x — вбок (движение и поворот игрока)."""
    base = stick_key(side)
    if not base:
        warn("у профиля '%s' нет стика — используй trackpad()" % current["profile"])
        return None
    axis(base + "_X", x)
    return axis(base + "_Y", y)


def trackpad(side, x=0.0, y=0.0):
    """Тачпад (Vive/Index/WMR): замена стика на старых контроллерах."""
    hand = "L" if side.upper().startswith("L") else "R"
    base = (_prof().get("trackpad") or {}).get(hand)
    if not base:
        warn("у профиля '%s' нет тачпада" % current["profile"])
        return None
    axis(base + "_X", x)
    return axis(base + "_Y", y)


def key_down(key):
    return exec_command("Playtest.Key %s down" % key)


def key_up(key):
    return exec_command("Playtest.Key %s up" % key)


def key_press(key, seconds=0.1):
    return exec_command("Playtest.Pulse %s %s" % (key, seconds))


# --------------------------------------------------------------------------
# Мир
# --------------------------------------------------------------------------

def actors(class_name):
    """Акторы класса по имени: 'SaoTargetDummy', 'SaoHostilityCharacter', 'VRPlayerPawn'."""
    cls = getattr(unreal, class_name, None)
    if cls is None:
        raise RuntimeError("нет класса unreal.%s" % class_name)
    return _call(_lib.find_actors_by_class, cls)


def player():
    return _call(_lib.get_player_pawn)


def player_location():
    return _call(_lib.get_player_location)


def player_yaw():
    return _call(_lib.get_player_yaw)


def distance_cm(a, b):
    """Расстояние между двумя точками в см."""
    return _call(_lib.distance_cm, a, b)

def camera_location():
    """Позиция камеры игрока (мир, см)."""
    return _call(_lib.get_camera_location)


def camera_rotation():
    """Поворот камеры игрока."""
    return _call(_lib.get_camera_rotation)


def angle_to(actor):
    """Угол между взглядом игрока и направлением на актор, градусы (0 — по центру)."""
    return _call(_lib.get_angle_to_actor, actor)


def in_view(actor, max_angle_deg=30.0, max_distance_cm=0.0):
    """Актор реально в поле зрения игрока (а не просто существует)."""
    return _call(_lib.is_actor_in_view, actor, max_angle_deg, max_distance_cm)

def hand_location(side):
    """Мировая позиция кисти (компонент контроллера)."""
    return _call(_lib.get_hand_location, side.upper().startswith("R"))


def hand_in_view(side, max_angle_deg=45.0):
    """
    Кисть в поле зрения игрока: перед камерой и в пределах конуса.
    Трекер спереди — жест «за спиной» игра не увидит, и меню откроется не там.
    """
    return _call(_lib.is_hand_in_view, side.upper().startswith("R"), max_angle_deg)

def actor_location(actor):
    """Мировая позиция актора (безопасно: через игровой поток)."""
    return _call(lambda: actor.get_actor_location())


def angle_to_point(point):
    """Угол между взглядом игрока и направлением на точку, градусы."""
    def _calc():
        cam = _lib.get_camera_location()
        rot = _lib.get_camera_rotation()
        # Чистая арифметика по компонентам: у Vector в UE Python нет .normalized().
        dx = point.x - cam.x
        dy = point.y - cam.y
        dz = point.z - cam.z
        length = (dx * dx + dy * dy + dz * dz) ** 0.5
        if length < 0.001:
            return 0.0
        fwd = rot.get_forward_vector()
        dot = (fwd.x * dx + fwd.y * dy + fwd.z * dz) / length
        dot = max(-1.0, min(1.0, dot))
        return __import__("math").degrees(__import__("math").acos(dot))
    return _call(_calc)

def camera_fov():
    """Горизонтальный FOV камеры игрока, градусы."""
    return _call(_lib.get_camera_fov)


def screen_pos(point):
    """Точная проекция точки на экран: (x, y) в 0..1, либо (-1, -1) если за камерой."""
    return _call(_lib.project_to_screen, point)


def in_view_point(point, margin=0.0):
    """Точка реально видна камерой (внутри кадра с запасом margin)."""
    return _call(_lib.is_point_in_view, point, margin)


def hand_screen(side):
    """Экранные координаты кисти (0..1) или (-1,-1) — точные края видимости."""
    return _call(_lib.get_hand_screen_position, side.upper().startswith("R"))

def warn(message):
    """Предупреждение в лог: видно и человеку, и агенту, который пишет скрипт."""
    unreal.log_warning("[playtest] WARNING: %s" % message)


def hand_frame_report(side, margin=0.08):
    """
    Проверить, что кисть в кадре камеры, и при промахе дать ПОДСКАЗКУ, как чинить.
    Возвращает (in_frame, screen_pos, location).
    """
    loc = hand_location(side)
    scr = hand_screen(side)
    in_frame = bool(_call(_lib.is_point_in_view, loc, margin))

    if not in_frame:
        hint = "кисть вне кадра камеры (экран %.3f, %.3f). " % (scr.x, scr.y)
        if scr.x < 0:
            hint += "Уведи руку вперёд (X) и/или сдвинь вправо-влево (Y). "
        elif scr.y < 0:
            hint += "Рука выше кадра: ОПУСТИ её по Z (примерно на 20-40 см) или уведи вперёд. "
        elif scr.y > 1:
            hint += "Рука ниже кадра: ПОДНИМИ её по Z. "
        else:
            hint += "Сдвинь руку вперёд (X) и подбери Y/Z так, чтобы экран был 0.1..0.9. "
        hint += "В VR трекер смотрит вперёд: жест вне кадра нереалистичен, и меню откроется не перед глазами."
        warn(hint)

    return in_frame, scr, loc

# Полный набор входов Oculus Touch (имена — из InputCoreTypes.cpp движка 5.8):
#   кнопки:  A/B (правая), X/Y (левая), Menu (левая)
#   стики:   нажатие (Thumbstick_Click) + оси X/Y
#   грип:    ось Grip_Axis + цифровой Grip_Click
#   триггер: ось Trigger_Axis + цифровой Trigger_Click
#   касания: A_Touch, B_Touch, X_Touch, Y_Touch, Trigger_Touch, Thumbstick_Touch
_BUTTON_NAMES = {
    "a": "Right_A",
    "b": "Right_B",
    "x": "Left_X",
    "y": "Left_Y",
    "menu": "Left_Menu",
    "stick": "%s_Thumbstick",
    "stick_touch": "%s_Thumbstick_Touch",
    "grip_click": "%s_Grip_Click",
    "trigger_click": "%s_Trigger_Click",
    "trigger_touch": "%s_Trigger_Touch",
    "a_touch": "Right_A_Touch",
    "b_touch": "Right_B_Touch",
    "x_touch": "Left_X_Touch",
    "y_touch": "Left_Y_Touch",
}


def button_key(side, name):
    """Имя клавиши движка для кнопки контроллера (side: 'L'/'R')."""
    hand = "Left" if side.upper().startswith("L") else "Right"
    template = _BUTTON_NAMES.get(name.lower())
    if template is None:
        raise RuntimeError("неизвестная кнопка '%s': есть %s" % (name, sorted(_BUTTON_NAMES)))
    if "%s" in template:
        return "OculusTouch_" + (template % hand)
    return "OculusTouch_" + template


def button_down(side, name):
    """Нажать кнопку контроллера: 'a','b','x','y','menu','stick','grip_click','trigger_click'."""
    return key_down(button_key(side, name))


def button_up(side, name):
    """Отпустить кнопку контроллера."""
    return key_up(button_key(side, name))


def button(side, name, seconds=0.15):
    """Нажать и отпустить кнопку контроллера (как короткое касание)."""
    button_down(side, name)
    wait(seconds)
    button_up(side, name)
    return button_key(side, name)


def dpad(side, direction):
    """Крестовина стика: 'up'/'down'/'left'/'right' — цифровые Thumbstick_* кнопки."""
    hand = "Left" if side.upper().startswith("L") else "Right"
    return key_down("OculusTouch_%s_Thumbstick_%s" % (hand, direction.capitalize()))

# --------------------------------------------------------------------------
# Профили шлемов: имена клавиш у Oculus, Valve Index, Vive и WMR разные.
# Игра привязывает OculusTouch/ValveIndex/Vive (см. VRPlayerPawn.cpp:831-848),
# поэтому скрипт может «стать» любым из них — ввод идёт через тот же PlayerInput.
# --------------------------------------------------------------------------

PROFILES = {
    "oculus": {
        "buttons": {
            "a": "OculusTouch_Right_A_Click", "b": "OculusTouch_Right_B_Click",
            "x": "OculusTouch_Left_X_Click", "y": "OculusTouch_Left_Y_Click",
            "menu": "OculusTouch_Left_Menu_Click",
        },
        "stick": {"L": "OculusTouch_Left_Thumbstick", "R": "OculusTouch_Right_Thumbstick"},
        "grip": {"L": "OculusTouch_Left_Grip_Axis", "R": "OculusTouch_Right_Grip_Axis"},
        "trigger": {"L": "OculusTouch_Left_Trigger_Axis", "R": "OculusTouch_Right_Trigger_Axis"},
        "trackpad": None,
    },
    "index": {
        "buttons": {
            "a": "ValveIndex_Right_A_Click", "b": "ValveIndex_Right_B_Click",
            "x": "ValveIndex_Left_A_Click", "y": "ValveIndex_Left_B_Click",
            "menu": "ValveIndex_Left_System_Click",
        },
        "stick": {"L": "ValveIndex_Left_Thumbstick", "R": "ValveIndex_Right_Thumbstick"},
        "grip": {"L": "ValveIndex_Left_Grip_Axis", "R": "ValveIndex_Right_Grip_Axis"},
        "trigger": {"L": "ValveIndex_Left_Trigger_Axis", "R": "ValveIndex_Right_Trigger_Axis"},
        "trackpad": {"L": "ValveIndex_Left_Trackpad", "R": "ValveIndex_Right_Trackpad"},
    },
    "vive": {
        "buttons": {
            "menu": "Vive_Left_Menu_Click",
        },
        "stick": {},  # у Vive нет стика — только тачпад
        "grip": {"L": "Vive_Left_Grip_Click", "R": "Vive_Right_Grip_Click"},
        "trigger": {"L": "Vive_Left_Trigger_Axis", "R": "Vive_Right_Trigger_Axis"},
        "trackpad": {"L": "Vive_Left_Trackpad", "R": "Vive_Right_Trackpad"},
    },
    "wmr": {
        "buttons": {"menu": "MixedReality_Left_Menu_Click"},
        "stick": {"L": "MixedReality_Left_Thumbstick", "R": "MixedReality_Right_Thumbstick"},
        "grip": {"L": "MixedReality_Left_Grip_Click", "R": "MixedReality_Right_Grip_Click"},
        "trigger": {"L": "MixedReality_Left_Trigger_Axis", "R": "MixedReality_Right_Trigger_Axis"},
        "trackpad": {"L": "MixedReality_Left_Trackpad", "R": "MixedReality_Right_Trackpad"},
    },
}

current = {"profile": "oculus"}


def profile(name=None):
    """Выбрать профиль шлема ('oculus', 'index', 'vive', 'wmr') или узнать текущий."""
    if name is not None:
        key = name.lower()
        if key not in PROFILES:
            raise RuntimeError("нет профиля '%s': есть %s" % (name, sorted(PROFILES)))
        current["profile"] = key
        log("профиль шлема: %s" % key)
    return current["profile"]


def _prof():
    return PROFILES[current["profile"]]


def grip_key(side):
    hand = "L" if side.upper().startswith("L") else "R"
    return _prof()["grip"].get(hand) or "OculusTouch_%s_Grip_Axis" % ("Left" if hand == "L" else "Right")


def trigger_key(side):
    hand = "L" if side.upper().startswith("L") else "R"
    return _prof()["trigger"].get(hand) or "OculusTouch_%s_Trigger_Axis" % ("Left" if hand == "L" else "Right")


def stick_key(side):
    hand = "L" if side.upper().startswith("L") else "R"
    return _prof()["stick"].get(hand)

def prop(actor, name):
    """Свойство актора строкой: hp, bMenuVisible и т.п."""
    return _call(_lib.get_actor_property, actor, name)


# --------------------------------------------------------------------------
# Снимки
# --------------------------------------------------------------------------

def shot(name):
    """Скриншот в Saved/Playtests/Shots/<name>.png."""
    return exec_command("Playtest.Shot %s" % name)