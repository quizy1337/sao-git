# Пример playtest-скрипта: свайп рукой ПЕРЕД глазами игрока.
#
# Главное здесь — точные края видимости: кисть проверяется не «на глаз», а
# проекцией на экран (0..1 по обеим осям, как кадр камеры). Рука должна быть
# ПЕРЕД игроком и внутри кадра — только тогда жест выглядит как у живого игрока
# и меню раскрывается там, куда он смотрит.
#
# Запуск:
#   .\run_script.ps1 -Script examples\menu_swipe.py

import api

log = api.log

log("старт: свайп рукой в кадре камеры")

# 1. Стоя, правая рука перед лицом — в кадре (по Z подобрано под FOV 90°).
api.head(0, 0, 160, 0, 0, 0)
api.hand("R", 40, 10, 165, pitch=-20)
api.hand("L", 28, -18, 115, pitch=-35)
api.wait(1.0)

api.exec_command("SaoHandsStatus")
api.wait_for("hand right: anim=", timeout=2.0)

# 2. Кисть обязана быть в кадре: проверка + подсказка при промахе.
in_frame, scr, loc = api.hand_frame_report("R")
log("правая рука: мир (%.1f, %.1f, %.1f), экран (%.3f, %.3f), FOV=%.1f°" % (
    loc.x, loc.y, loc.z, scr.x, scr.y, api.camera_fov()))
api.check("правая кисть в кадре камеры", in_frame, "экран (%.3f, %.3f)" % (scr.x, scr.y))

# 3. Грип и свайп вниз: жест целиком проходит в видимой зоне.
api.grip("R", 1.0)
api.wait(0.4)

api.curve("R", (40, 10, 110), duration=0.36, pitch=-40)
api.hand_frame_report("R")

opened = api.wait_for("Menu opened", timeout=3.0)
api.check("жест открыл меню", opened is not None, opened or "")

# 4. Меню тоже проверяем проекцией: оно должно быть в кадре, а не «где-то рядом».
menus = api.actors("SaoVRMenuActor")
if menus:
    menu_loc = api.actor_location(menus[0])
    menu_scr = api.screen_pos(menu_loc)
    menu_inside = api.in_view_point(menu_loc, 0.0)
    distance = api.distance_cm(api.camera_location(), menu_loc)
    log("меню: экран (%.3f, %.3f), в кадре=%s, дистанция %.1f см" % (
        menu_scr.x, menu_scr.y, menu_inside, distance))
    api.check("меню в кадре камеры", menu_inside, "экран (%.3f, %.3f)" % (menu_scr.x, menu_scr.y))
    api.check("меню на рабочей дистанции (30..250 см)", 30.0 <= distance <= 250.0,
              "%.1f см" % distance)
else:
    api.check("актор меню существует", False, "не найден")

api.shot("menu_swipe")
api.finish()