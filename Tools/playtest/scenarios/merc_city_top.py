# Вид города сверху: камера HMD поднята над пешкой (пешка остаётся на площади).
import api

api.wait(1.5)
api.exec_command("SaoTravel.To 7500 8000 0 -90")
api.wait(1.5)

# 1) 45 м над площадью, взгляд вниз-вперёд.
api.head(0, 0, 4500, -45, -90, 0)
api.wait(1.2)
api.shot("merc_city_top_45m")

# 2) 90 м — кварталы вокруг площади.
api.head(0, 0, 9000, -60, -90, 0)
api.wait(1.2)
api.shot("merc_city_top_90m")

# 3) 150 м — общий план города.
api.head(0, 0, 15000, -70, -90, 0)
api.wait(1.2)
api.shot("merc_city_top_150m")

api.finish()