# Кадр в момент попадания: полоса попадания (pale red) должна быть видна на клинке.
import api

api.head(0, 0, 160, 0, 0, 0)
api.wait(0.8)
api.exec_command("SaoCombat.Equip R")
api.wait(0.4)

# Стоим у мишени (старт ~5 м), бьём справа налево по корпусу.
api.hand("R", 40, -45, 120, pitch=-15)
api.wait(0.3)
api.curve("R", (40, 50, 120), duration=0.10, steps=4, pitch=-25)
api.wait(0.05)
api.shot("hitmark_moment")
api.wait(0.4)
api.shot("hitmark_after")

api.exec_command("SaoCombat.Status")
api.wait_for("SaoCombat.Status]", 2.0)
api.finish()