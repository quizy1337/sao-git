# Меню крупным планом: открыть перед глазами и приблизить голову (меню world-anchored).
import api

api.wait(1.5)
api.head(0, 0, 160, 0, 0, 0)
api.wait(0.8)

api.exec_command("SaoMenuOpen")
opened = api.wait_for("Menu opened", timeout=3.0)
api.check("меню открылось", opened is not None, opened or "")
api.wait(1.0)

# Шаг вперёд головой на 55 см: дистанция до панели ~60 см, меню крупным планом.
api.head(55, 0, 160, 0, 0, 0)
api.wait(1.0)
api.shot("merc_menu_closeup")
api.finish()