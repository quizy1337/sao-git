# Issue 1: сброс синтетического ввода (Playtest.Reset / FPlaytestRig::ResetAll)
# должен ОТПУСКАТЬ всё, что было зажато в UPlayerInput, а не только чистить
# внутреннее состояние плагина.
#
# Проверяем фактически, по двум независимым каналам:
#   1) поведение: удержание W двигает игрока, после сброса игрок стоит, а новый
#      сценарий сразу работает (повторное нажатие W снова даёт 1.00 — а значит
#      до этого значение честно ушло в 0);
#   2) движок: release-all реально отправил события отпускания, и ось пришла в 0.00.
# Повторные сбросы не должны присылать лишних событий.
#
# ВАЖНО: строки ищем по всему логу прогона, а не через api.wait_for: wait_for
# сдвигает позицию чтения и может «съесть» соседнюю строку, если она попала в тот
# же кусок файла (проверено: 0.00 приходил через 2 мс после release-all и терялся).
import os
import re

import api


def log_matches(pattern):
    """Все строки текущего лога прогона, подходящие под regex."""
    path = getattr(api, "_log_path", None)
    if not path or not os.path.isfile(path):
        return []
    rx = re.compile(pattern)
    out = []
    with open(path, "r", encoding="utf-8", errors="replace") as fh:
        for line in fh:
            if rx.search(line):
                out.append(line.rstrip())
    return out


api.head(0, 0, 160)
api.wait(0.6)

# --- 1. Цифровая клавиша реально доходит до пешки.
p0 = api.player_location()
api.key_down("W")
api.wait(1.0)
p1 = api.player_location()
moved = api.distance_cm(p0, p1)
api.log("W: игрок прошёл %.1f см" % moved)
api.check("удержание W двигает игрока", moved > 20.0, "%.1f см" % moved)

# --- 2. Сброс отпускает клавишу: событие ушло, ось стала нулём.
api.exec_command("Playtest.Reset")
api.wait(0.5)

release = log_matches(r"release-all -> [1-9]\d* событий \(")
api.check("сброс отправил release-all с событиями отпускания",
          len(release) >= 1, "%d строк: %s" % (len(release), release[:1]))

zeros = log_matches(r"input: move axis 0\.00")
api.check("W отпущена: Enhanced Input получил 0.00", len(zeros) >= 1, "%d строк" % len(zeros))

api.wait(0.7)  # дать CharacterMovement затормозить
a = api.player_location()
api.wait(0.8)
b = api.player_location()
after_key = api.distance_cm(a, b)
api.log("после Reset (W): %.1f см за 0.8 с" % after_key)
api.check("после сброса игрок стоит", after_key < 10.0, "%.1f см" % after_key)

# --- 3. После сброса можно сразу начать новый сценарий: значение оси приходит
# заново (1.00), то есть до этого оно действительно ушло в 0.
api.key_down("W")
api.wait(0.6)
ups = log_matches(r"input: move axis 1\.00")
api.check("после сброса новый сценарий сразу работает (W снова в 1.00)",
          len(ups) >= 2, "%d строк" % len(ups))
api.key_up("W")
api.wait(0.4)

# --- 4. ButtonAxis (грип/триггер) и аналоговая ось: отпускаются нулём.
api.grip("R", 1.0)
api.trigger("R", 1.0)
api.axis("OculusTouch_Left_Thumbstick_Y", 1.0)
api.wait(0.6)
api.exec_command("Playtest.Reset")
api.wait(0.5)

releases = log_matches(r"release-all -> [1-9]\d* событий \([^)]*[1-9]\d* осей\)")
api.check("сброс отпустил ButtonAxis и вернул аналоговые оси в ноль",
          len(releases) >= 1, "%d строк: %s" % (len(releases), releases[-1:]))

zeros2 = log_matches(r"input: move axis 0\.00")
api.check("аналоговая ось дошла до нуля повторно", len(zeros2) >= 2, "%d строк" % len(zeros2))

# --- 5. Повторные сбросы без побочных эффектов и без лишних событий.
api.exec_command("Playtest.Reset")
api.wait(0.4)
api.exec_command("Playtest.Reset")
api.wait(0.4)
none_left = log_matches(r"release-all -> 0 событий")
api.check("повторный Reset не отправляет лишних событий", len(none_left) >= 2, "%d строк" % len(none_left))

api.finish()