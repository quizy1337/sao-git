# Проверка «пост-обработка убрана»: кадры без наших пост-процесс-материалов.
# Уровень L_TownOfBeginnings сохранён без PostProcessVolume (City_PPV / SkyPost_PPV).
# Порядок аргументов api.head: (x, y, z, pitch, yaw, roll).
import api

api.wait(1.0)
api.head(0, 0, 160, -2, 0, 0)
api.wait(0.5)
api.shot("nopost_start")

POSES = [
    (15000, -600, 0, 0, -8, "nopost_avenue"),
    (-30253, -26879, 0, -25, -4, "nopost_market"),
    (-14550, -1150, 0, -43, -8, "nopost_bench"),
    (16200, 15000, 0, 180, 0, "nopost_fountain"),
]

for x, y, gz, yaw, pitch, name in POSES:
    api.exec_command("SaoTravel.To %.0f %.0f %.0f %.0f" % (x, y, gz, yaw))
    api.wait(1.0)
    api.head(0, 0, 160, pitch, 0, 0)
    api.wait(0.8)
    api.shot(name)

# Контроль: в мире не должно остаться ни одного PostProcessVolume.
leftovers = api.actors("PostProcessVolume")
api.check("no PostProcessVolume in world", len(leftovers) == 0,
          "found %d" % len(leftovers))

api.finish()
