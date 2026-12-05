# Проверка вибрации контроллеров: игра шлёт хаптику при нажатии кнопки меню
# (SaoVRMenuActor::PlayPressHaptic → PlayerController::PlayHapticEffect),
# плагин перехватывает её своим input-устройством и пишет в лог.
#
# Без перехвата вызов уходил бы в настоящее XR-устройство, которого нет,
# и тест не мог бы отличить «мотор отозвался» от «ничего не было».

import api

log = api.log

api.head(0, 0, 160, 0, 0, 0)
api.hand("R", 40, 10, 165, pitch=-20)
api.wait(1.0)

# 1. Хаптика до нажатия: счётчик должен быть пуст (или неизменен).
api.exec_command("Playtest.Haptics")
before = api.wait_for("haptics total=(\\d+)", timeout=2.0)
log("до нажатия: %s" % (before or "нет строки"))

# 2. Открыть меню свайпом — потом ткнуть пальцем в кнопку.
api.grip("R", 1.0)
api.wait(0.4)
api.curve("R", (40, 10, 110), duration=0.36, pitch=-40)
opened = api.wait_for("Menu opened", timeout=3.0)
api.check("меню открылось", opened is not None, opened or "")

api.grip("R", 0.0)
api.wait(0.3)

# 3. Кнопка меню под пальцем: касание пальцем вызывает PlayPressHaptic.
api.exec_command("SaoMenuTouch 1")
api.wait(0.5)

haptic = api.wait_for("PlaytestRig: haptic side=", timeout=2.0)
api.check("нажатие вызвало вибрацию", haptic is not None, haptic or "вибрации нет")

# 4. Сводка: счётчик вырос, сторона известна.
api.exec_command("Playtest.Haptics")
summary = api.wait_for("haptics total=\\d+ last_side=\\w+ last_amplitude=[0-9.]+", timeout=2.0)
api.check("сводка хаптики доступна", summary is not None, summary or "нет строки")

api.finish()