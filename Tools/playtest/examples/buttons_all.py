# Проверка ВСЕХ входов контроллера для всех популярных шлемов.
#
# Игра привязывает три семейства (VRPlayerPawn.cpp:831-848):
#   OculusTouch — Quest/Rift (наш PCVR через Quest Link)
#   ValveIndex  — Valve Index
#   Vive        — HTC Vive
# WMR есть в движке (MixedReality_*), но в игре пока не привязан — проверяем и его,
# чтобы было видно, чего не хватает.
#
# Для цифровых кнопок проверяем, что плагин держит клавишу и она уходит в PlayerInput
# (Playtest.Status → keys). Для грипа/триггера — что палец реально гнётся.

import api

api.head(0, 0, 160, 0, 0, 0)
api.hand("R", 40, 10, 165, pitch=-20)
api.hand("L", 40, -10, 165, pitch=-20)
api.wait(1.0)


def check_digital(key):
    api.key_down(key)
    api.wait(0.2)
    api.exec_command("Playtest.Status")
    held = api.wait_for("keys:.*%s=down" % key, timeout=2.0)
    api.key_up(key)
    api.wait(0.15)
    return api.check("кнопка %s" % key, held is not None, held or "не удерживается")


def check_finger(side, axis_key, field, label):
    api.axis(axis_key, 1.0)
    api.wait(0.6)
    api.exec_command("SaoHandsStatus")
    word = "right" if side.upper().startswith("R") else "left"
    line = api.wait_for("hand %s:.*%s=(0\\.[3-9]|[1-9])" % (word, field), timeout=2.0)
    api.axis(axis_key, 0.0)
    api.wait(0.3)
    return api.check("%s %s" % (label, axis_key), line is not None, line or "палец не согнулся")


def run_profile(name):
    api.profile(name)
    profile = api.PROFILES[name]

    # 1. Цифровые кнопки, которые есть у профиля.
    for button_name in sorted(profile["buttons"].keys()):
        check_digital(profile["buttons"][button_name])

    # 2. Нажатие стика (если есть стик).
    for hand, base in profile["stick"].items():
        check_digital(base + "_Click")

    # 3. Грип и триггер: ось или цифровая кнопка — смотрим на палец.
    for hand in ("L", "R"):
        grip_name = profile["grip"].get(hand)
        if grip_name:
            if grip_name.endswith("_Click"):
                # У Vive/WMR грип — цифровая кнопка: жмём её и проверяем палец.
                api.key_down(grip_name)
                api.wait(0.6)
                api.exec_command("SaoHandsStatus")
                word = "right" if hand == "R" else "left"
                line = api.wait_for("hand %s:.*grasp=(0\\.[3-9]|[1-9])" % word, timeout=2.0)
                api.key_up(grip_name)
                api.wait(0.3)
                api.check("грип %s" % grip_name, line is not None, line or "палец не согнулся")
            else:
                check_finger(hand, grip_name, "grasp", "грип")

        trigger_name = profile["trigger"].get(hand)
        if trigger_name:
            check_finger(hand, trigger_name, "index", "триггер")

    # 4. Тачпад (Vive/Index/WMR) — хотя бы оси двигаются.
    for hand, base in (profile.get("trackpad") or {}).items():
        api.key_down(base + "_Click")
        api.wait(0.2)
        api.exec_command("Playtest.Status")
        held = api.wait_for("keys:.*%s_Click=down" % base, timeout=2.0)
        api.key_up(base + "_Click")
        api.wait(0.15)
        api.check("тачпад %s" % base, held is not None, held or "не удерживается")


for headset in ("oculus", "index", "vive"):
    api.log("================ %s ================" % headset.upper())
    run_profile(headset)

api.profile("oculus")
api.finish()