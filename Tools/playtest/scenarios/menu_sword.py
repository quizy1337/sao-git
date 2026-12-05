# Меню и меч: с мечом в руке меню не открывается; пустой рукой — открывается.
#
# Запуск:
#   .\run_script.ps1 -Script scenarios\menu_sword.py -TimeoutSec 180

import api

log = api.log
api.head(0, 0, 160)
api.wait(0.4)

api.exec_command("SaoCombat.Equip R")
api.wait(1.0)

# 1. В правой руке меч — свайп правой рукой не должен открыть меню.
api.hand("R", 40, 10, 165, pitch=-20)
api.wait(0.3)
api.grip("R", 1.0)
api.wait(0.3)
api.curve("R", (40, 10, 110), duration=0.36, pitch=-40)
api.wait(0.8)

api.exec_command("SaoMenuStatus")
menu_after_sword = api.wait_for("menu status:", 3.0) or ""
api.check("с мечом в руке меню не открылось", "visible=0" in menu_after_sword, menu_after_sword)

# 2. Освобождаем правую руку и открываем меню левой — пустой.
api.grip("R", 0.0)
api.wait(0.3)
api.hand("L", 40, 10, 165, pitch=-20)
api.wait(0.4)
api.grip("L", 1.0)
api.wait(0.4)
api.curve("L", (40, 10, 110), duration=0.36, pitch=-40)

opened = api.wait_for("Menu opened", 4.0)
api.check("меню открылось левой рукой", opened is not None, opened or "")
if opened:
    api.check("лог подтверждает левую руку", "left index finger" in opened, opened)

api.exec_command("SaoMenuStatus")
menu_after_left = api.wait_for("menu status:", 3.0) or ""
api.check("меню видно после открытия", "visible=1" in menu_after_left, menu_after_left)

api.shot("menu_left_hand")
api.finish()