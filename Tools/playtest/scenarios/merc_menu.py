# Меню целиком: отладочное открытие перед глазами (SaoMenuOpen), затем кадр.
import api

api.wait(1.5)
api.head(0, 0, 160, 0, 0, 0)
api.wait(0.8)

api.exec_command("SaoMenuOpen")
opened = api.wait_for("Menu opened", timeout=3.0)
api.check("меню открылось", opened is not None, opened or "")

api.wait(1.2)  # выезд панели
api.shot("merc_menu")
api.finish()