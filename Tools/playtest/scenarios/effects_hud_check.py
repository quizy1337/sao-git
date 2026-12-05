# Проверка ветра/эффектов и HUD в покое: не должно быть полос при intensity=0,
# HP-бар должен быть полным при живом игроке.
import api

api.head(0, 0, 160, 0, 0, 0)
api.wait(1.0)

api.exec_command("SaoEffects.Status")
api.wait_for("SaoEffects.Status]", 2.0)
api.exec_command("SaoHudStatus")
api.wait_for("hud status", 2.0)
api.exec_command("SaoHpStatus")
api.wait_for("hp", 2.0)

api.shot("effects_rest")
api.finish()