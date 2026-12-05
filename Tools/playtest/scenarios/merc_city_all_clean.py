# Весь город сверху, чистый кадр: руки уведены из кадра, камера на 600 м.
import api

api.wait(1.5)
api.exec_command("SaoTravel.To 7500 8000 0 -90")
api.wait(1.5)

# Руки вниз-за спину, чтобы не торчали перед камерой.
api.hand("L", -60, 0, -200)
api.hand("R", 60, 0, -200)
api.wait(0.5)

api.head(0, 0, 60000, -89, -90, 0)
api.wait(1.5)
api.shot("merc_city_all_600m_clean")
api.finish()