# Весь город сверху: несколько высот, строго вниз.
import api

api.wait(1.5)
api.exec_command("SaoTravel.To 7500 8000 0 -90")
api.wait(1.5)

for name, z in (("300m", 30000), ("600m", 60000), ("900m", 90000)):
    api.head(0, 0, z, -89, -90, 0)
    api.wait(1.5)
    api.shot("merc_city_all_%s" % name)

api.finish()