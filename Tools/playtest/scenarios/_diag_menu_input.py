# Диагностика ввода меню: доходит ли грип до IA_MenuGrip (pose=grip/off).
# НЕ сценарий — временный инструмент.

import re

import api
import _rig

log = api.log


def menu_pose(tag):
    api.exec_command("SaoMenuStatus")
    line = api.wait_for(r"menu gesture: pose=\w+", 2.0) or ""
    match = re.search(r"pose=(\w+)", line)
    pose = match.group(1) if match else "НЕТ"
    log("%-28s menu pose=%s | %s" % (tag, pose, line))
    return pose


def hand_grip(tag):
    api.exec_command("SaoHandsStatus")
    lines = _rig.read_lines(r"hand (left|right): anim=", 1.5, silent=0.3)
    for line, _ in lines:
        log("%-28s %s" % (tag, line))
    return [line for line, _ in lines]


def main():
    api.head(0, 0, 160, 0, 0, 0)
    api.wait(1.0)
    api.hand("R", 30, 10, 120, pitch=-20)
    api.hand("L", 30, -10, 120, pitch=-20)
    api.wait(0.5)
    menu_pose("до ввода")
    hand_grip("до ввода")
    api.exec_command("Playtest.Haptics")

    log("--- правый грип через api.grip ---")
    api.grip("R", 1.0)
    api.wait(0.4)
    menu_pose("после api.grip R")
    hand_grip("после api.grip R")

    log("--- только ось грипа (без click) ---")
    api.grip("R", 0.0)
    api.wait(0.3)
    api.axis("OculusTouch_Right_Grip_Axis", 1.0)
    api.wait(0.4)
    menu_pose("ось 1.0 без click")

    log("--- только click ---")
    api.axis("OculusTouch_Right_Grip_Axis", 0.0)
    api.wait(0.3)
    api.key_down("OculusTouch_Right_Grip_Click")
    api.wait(0.4)
    menu_pose("click без оси")

    log("--- триггер явно 0 ---")
    api.trigger("R", 0.0)
    api.wait(0.3)
    menu_pose("trigger=0")

    log("--- левый грип ---")
    api.grip("L", 1.0)
    api.wait(0.4)
    menu_pose("после api.grip L")
    hand_grip("после api.grip L")

    # --- Решающий тест: настоящий свайп правой рукой по геометрии примера. ---
    log("--- свайп правой рукой (пример menu_swipe) ---")
    api.grip("R", 0.0)
    api.grip("L", 0.0)
    api.wait(0.3)
    api.hand("R", 40, 10, 165, pitch=-20)
    api.wait(0.5)
    api.grip("R", 1.0)
    api.wait(0.2)
    api.exec_command("SaoMenuGestureDebug 1")
    api.wait(0.15)
    menu_pose("после SaoMenuGestureDebug 1")
    api.curve("R", (40, 10, 110), duration=0.36, pitch=-40)
    opened_r = api.wait_for(r"Menu opened", 3.0)
    api.check("свайп правой рукой открывает меню", opened_r is not None,
              opened_r or "нет Menu opened — жест не сработал")
    swipe_r = _rig.read_lines(r"swipe down: right", 1.0, silent=0.3)
    api.check("в логе есть распознанный свайп правой рукой", len(swipe_r) > 0,
              "строк `swipe down: right` нет")
    api.exec_command("SaoMenuGestureDebug 0")

    # --- То же левой рукой (тот же жест, зеркально). ---
    log("--- свайп левой рукой ---")
    api.exec_command("SaoMenuClose")
    api.wait(0.8)
    api.grip("R", 0.0)
    api.hand("L", 40, -10, 165, pitch=-20)
    api.wait(0.5)
    api.grip("L", 1.0)
    api.wait(0.2)
    api.exec_command("SaoMenuGestureDebug 1")
    api.wait(0.15)
    menu_pose("после SaoMenuGestureDebug 1 (L)")
    api.curve("L", (40, -10, 110), duration=0.36, pitch=-40)
    opened_l = api.wait_for(r"Menu opened", 3.0)
    api.check("свайп левой рукой открывает меню", opened_l is not None,
              opened_l or "нет Menu opened — левый жест не сработал")
    swipe_l = _rig.read_lines(r"swipe down: left", 1.0, silent=0.3)
    api.check("в логе есть распознанный свайп левой рукой", len(swipe_l) > 0,
              "строк `swipe down: left` нет")
    api.exec_command("SaoMenuGestureDebug 0")

    api.exec_command("Playtest.Haptics")
    api.wait(0.3)
    api.finish()


main()
api.log("[diag] done")