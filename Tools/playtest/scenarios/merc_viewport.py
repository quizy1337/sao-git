# Вид от лица игрока: камера = HMD пешки, без свободной камеры.
import api

api.wait(1.5)
api.head(0, 0, 160, -2, 0, 0)
api.hand("L", -24, 8, 105, pitch=8, yaw=-12)
api.hand("R", 24, 8, 105, pitch=8, yaw=12)
api.wait(1.0)
api.shot("merc_viewport_player")
api.finish()