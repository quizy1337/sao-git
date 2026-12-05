# MP-perf: 8 synthetic avatars in front of the player.
#
# Запуск (внутри игры через PlaytestRig, 1280x720, НЕ стерео-гейт):
#   .\run_script.ps1 -Script ..\..\playtest\scenarios\mp_perf.py
#
# Этот сценарий — визуальная/структурная проверка: 8 аватаров, status,
# скриншот, self-test (компоненты + живой трейл). Числа GPU-гейта берутся из
# Tools/city_build/mp_stereo_matrix.ps1: там отдельный процесс на конфиг,
# 4128x2208 эмулированного стерео и SaoPerf.

import api

api.log("MP perf: 8 avatars, status + shot + self-test")

# 1. Чистое состояние и спавн восьми аватаров перед игроком.
api.exec_command("SaoMP.Clear")
api.exec_command("SaoMP.Spawn 8")
spawn = api.wait_for("SaoMP spawn n=8 ok=8", 10.0)
api.check("8 avatars spawned", spawn is not None, spawn or "")

# Status надо сначала запросить: Spawn сам его не печатает.
api.exec_command("SaoMP.Status")
status = api.wait_for("SaoMP status avatars=8", 5.0)
api.check("status sees 8 avatars", status is not None, status or "")

# 2. Дать трейлу набрать сэмплы на качании меча.
api.wait(1.2)
api.exec_command("SaoMP.Status")
api.wait_for("SaoMP status avatars=8", 5.0)

# 3. Кадр для визуальной проверки (состав тела, меч, трейл, аура).
shot = api.shot("mp8_avatars")
api.log("shot requested: %s" % shot)

# 4. Self-test проверяет компоненты и GetNumSamples() > 0 у всех восьми.
api.exec_command("SaoMP.SelfTest")
selftest = api.wait_for("SaoMP.SelfTest] PASS 8 FAIL 0", 8.0)
api.check("self-test: components + live trail", selftest is not None, selftest or "")

api.exec_command("SaoMP.Clear")
api.finish()