# Система логирования SAO VR: состояние, самотест, проливка флуда.
#
# Требование quizy: логировать всё, но не давать логам расти на пару мегабайт в
# секунду. Поэтому проверяем не «команда ответила», а измеренную скорость записи
# в архив: после трёх секунд непрерывного флуда реально записанные байты обязаны
# остаться под потолком, а счётчик отброшенных — вырасти (иначе фильтр не работает,
# а просто молчит).
#
# Запуск:
#   .\run_script.ps1 -Script scenarios\logs.py
#
# Что именно делает каждая команда — Source/sao_VR/Logging/SaoLogConsole.cpp.

import re

import api


def wait_line(name, pattern, timeout=10.0):
    """Ждать в игровом логе строку по regex. Возвращает строку или None."""
    line = api.wait_for(pattern, timeout)
    api.check(name, line is not None, line if line else ("нет строки " + pattern))
    return line


api.head(0, 0, 160)
api.wait(1.0)

# --- 1. Состояние: архив открыт, лимиты пришли из [SaoVR.Logging] -------------
api.exec_command("SaoLog.Status")
status = wait_line("SaoLog.Status отвечает", r"\[SaoLog\.Status\] файл=")

file_limit = -1
if status:
    m = re.search(r"лимит_файла=(-?\d+)", status)
    file_limit = int(m.group(1)) if m else -1
    game_limit = re.search(r"лимит_игры=(-?\d+)", status)
    api.check("архивный файл открыт", "<нет>" not in status, status)
    # Потолок в коде жёстко зажат на 1 МиБ/с — проверяем, что конфиг его не пробил.
    api.check("лимит архива 0 < x <= 1 МиБ/с", 0 < file_limit <= 1024 * 1024,
              "лимит_файла=%d" % file_limit)
    api.check("лимит игрового контура не больше 1 МиБ/с",
              game_limit is not None and 0 <= int(game_limit.group(1)) <= 1024 * 1024,
              game_limit.group(0) if game_limit else "нет поля")
else:
    api.check("архивный файл открыт", False, "нет ответа SaoLog.Status")
    api.check("лимит архива 0 < x <= 1 МиБ/с", False, "нет ответа SaoLog.Status")
    api.check("лимит игрового контура не больше 1 МиБ/с", False, "нет ответа SaoLog.Status")

# --- 2. Самотест: ротация, лимиты, схлопывание дублей ------------------------
api.exec_command("SaoLog.SelfTest")
selftest = wait_line("самотест логов дошёл до конца",
                     r"\[SaoLog\.SelfTest\] PASS \d+ FAIL \d+", timeout=25.0)
if selftest:
    m = re.search(r"PASS (\d+) FAIL (\d+)", selftest)
    passed, failed = (int(m.group(1)), int(m.group(2))) if m else (0, -1)
    api.check("самотест логов без FAIL", failed == 0, selftest)
    api.check("самотест проверил не меньше 8 пунктов", passed >= 8, selftest)
else:
    api.check("самотест логов без FAIL", False, "самотест не завершился")
    api.check("самотест проверил не меньше 8 пунктов", False, "самотест не завершился")

# --- 3. Контур 1 (макросы SAO_LOG*) в деле: ходьба стиком --------------------
# Строка "locomotion:" теперь печатается только через SAO_LOG, поэтому её наличие
# в логе доказывает, что макросы работают в реальном коде, а не только в самотесте.
start = api.player_location()
api.stick("L", x=0.0, y=1.0)
api.wait(1.8)
api.stick("L", x=0.0, y=0.0)
api.wait(0.4)
end = api.player_location()
moved = api.distance_cm(start, end)
api.log("стик: пройдено %.1f см" % moved)

block = api.read_lines(1.0)
loco = [ln for ln in block if "locomotion:" in ln]
if moved > 20.0:
    api.check("игрок сдвинулся стиком", True, "%.1f см" % moved)
    api.check("диагностика локомоции идёт через SAO_LOG", len(loco) > 0,
              "%d строк: %s" % (len(loco), loco[0] if loco else "нет"))
else:
    api.check("игрок сдвинулся стиком", False, "%.1f см" % moved)
    api.check("диагностика локомоции идёт через SAO_LOG", False,
              "пропущено: стик не сдвинул игрока")

# --- 4. Проливка: 3 секунды флуда обоих контуров -----------------------------
# Ответ команды — три строки подряд, поэтому читаем блоком (read_lines):
# wait_for() съел бы весь кусок и следующие строки ответа пропали бы.
api.exec_command("SaoLog.Stress 3 200")
block = api.read_lines(6.0)

# Деталью в check() передаём ОДНУ строку: многострочный блок в детали делает
# вывод раннера нечитаемым (он печатает строки лога целиком).
verdict_line = next((ln for ln in block if "игровой контур:" in ln and "архив:" in ln), "")
counters_line = next((ln for ln in block if "файл принял" in ln), "")
speed_line = next((ln for ln in block if "скорость: игра" in ln), "")

m = re.search(r"игровой контур: (PASS|FAIL), архив: (PASS|FAIL)", verdict_line)
api.check("проливка флуда завершилась", m is not None, verdict_line or "нет вывода SaoLog.Stress")
if m:
    api.check("оба контура держат потолок роста", "FAIL" not in m.group(0), m.group(0))
else:
    api.check("оба контура держат потолок роста", False, "нет вердикта SaoLog.Stress")

m = re.search(r"попыток (\d+), игровой контур принял (\d+) \(отброшено (\d+)\), "
              r"файл принял (\d+) \(отброшено (\d+)", counters_line)
api.check("счётчики проливки напечатаны", m is not None, counters_line)
if m:
    attempts = int(m.group(1))
    game_dropped = int(m.group(3))
    file_dropped = int(m.group(5))
    api.check("флуд был реально большой", attempts > 1000, "%d попыток" % attempts)
    api.check("игровой контур отбрасывал флуд", game_dropped > 0,
              "отброшено %d из %d" % (game_dropped, attempts))
    api.check("архив отбрасывал флуд", file_dropped > 0, "отброшено %d" % file_dropped)
else:
    api.check("флуд был реально большой", False, "нет счётчиков SaoLog.Stress")
    api.check("игровой контур отбрасывал флуд", False, "нет счётчиков SaoLog.Stress")
    api.check("архив отбрасывал флуд", False, "нет счётчиков SaoLog.Stress")

m = re.search(r"скорость: игра ([\d.]+) KiB/s.*файл ([\d.]+) KiB/s", speed_line)
api.check("скорость записи измерена", m is not None, speed_line)
if m:
    game_kib = float(m.group(1))
    file_kib = float(m.group(2))
    # Жёсткий критерий требования: ни один контур не выходит и близко к 2 МиБ/с.
    api.check("архив пишет меньше 1 МиБ/с", file_kib < 1024.0, "%.1f KiB/s" % file_kib)
    api.check("игровой контур пишет меньше 1 МиБ/с", game_kib < 1024.0, "%.1f KiB/s" % game_kib)
    if file_limit > 0:
        api.check("архив уложился в свой лимит (с допуском на всплеск)",
                  file_kib * 1024.0 <= file_limit * 2.0,
                  "%.1f KiB/s при лимите %d B/s" % (file_kib, file_limit))
    else:
        api.check("архив уложился в свой лимит (с допуском на всплеск)", False,
                  "лимит_файла=%d не прочитан из SaoLog.Status" % file_limit)
else:
    api.check("архив пишет меньше 1 МиБ/с", False, "нет скорости SaoLog.Stress")
    api.check("игровой контур пишет меньше 1 МиБ/с", False, "нет скорости SaoLog.Stress")
    api.check("архив уложился в свой лимит (с допуском на всплеск)", False, "нет скорости SaoLog.Stress")

# --- 5. Ручные команды: ротация и сброс буфера -------------------------------
api.exec_command("SaoLog.Rotate")
wait_line("ротация по команде работает",
          r"\[SaoLog\.Rotate\] архив ротирован", timeout=15.0)

api.exec_command("SaoLog.Flush")
wait_line("сброс буфера по команде работает",
          r"\[SaoLog\.Flush\] буфер сброшен", timeout=15.0)

api.finish(expected_min=21)