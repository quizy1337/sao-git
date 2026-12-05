# Весь город сверху: руки уведены ЗА голову, вне конуса камеры.
import api

api.wait(1.5)
api.exec_command("SaoTravel.To 7500 8000 0 -90")
api.wait(1.5)

api.hand("L", -200, -80, 0)
api.hand("R", -200, 80, 0)
api.wait(0.8)

api.head(0, 0, 60000, -89, -90, 0)
api.wait(1.5)
api.shot("merc_city_all_600m_nohands")
api.finish()