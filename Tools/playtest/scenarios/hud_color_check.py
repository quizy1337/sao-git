# Проверка HP-бара игрока: полный, половина, четверть.
import api

api.head(0, 0, 160, 0, 0, 0)
api.wait(1.0)
api.exec_command("SaoHpStatus")
api.wait_for("hp", 2.0)
api.exec_command("SaoHudStatus")
api.wait_for("HUD status", 2.0)
api.shot("hud_full")

api.exec_command("SaoHpDamage 40")
api.wait(0.6)
api.shot("hud_60")
api.exec_command("SaoHpDamage 45")
api.wait(0.6)
api.shot("hud_15")
api.exec_command("SaoHpSet 100")
api.wait(0.6)
api.shot("hud_restored")
api.finish()