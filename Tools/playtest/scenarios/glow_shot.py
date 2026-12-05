# Кадры свечения клинка: жёлтый/синий сразу после включения (не после затухания).
import api

api.head(0, 0, 160, 0, 0, 0)
api.wait(0.8)
api.exec_command("SaoCombat.Equip R")
api.wait(0.4)

api.exec_command("SaoCombat.GlowSet blue")
api.wait(0.15)
api.shot("glow_blue_now")

api.exec_command("SaoCombat.GlowSet yellow")
api.wait(0.15)
api.shot("glow_yellow_now")

api.exec_command("SaoCombat.GlowSet off")
api.wait(0.15)
api.shot("glow_off_now")
api.finish()