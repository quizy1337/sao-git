# Кадры нового леса и увеличенных предметов: старт, авеню, керб вплотную,
# двор, рынок. Координаты — те же, что в level_tour.py (план -> UE: x*100, -y*100).
import api

POINTS = [
    ("tree_start", 7500, 8000, 130, -90),
    ("tree_avenue", 15000, -600, 0, 0),
    ("tree_kerb", 15200, -1600, 0, 134),
    ("tree_courtyard", 6000, 6000, 0, 45),
    ("tree_market", 0, 33000, 0, 180),
    ("tree_park", 25000, -33000, 0, 20),
]

api.head(0, 0, 160, 0, yaw=-90)
api.wait(0.8)

for name, x, y, gz, yaw in POINTS:
    api.exec_command("SaoTravel.To %.0f %.0f %.0f %.0f" % (x, y, gz, yaw))
    api.wait(1.0)
    api.head(0, 0, 160, -2, yaw=yaw)
    api.wait(0.8)
    api.shot(name)

api.finish()