# ВРЕМЕННЫЙ сценарий: серия кадров эффекта для сборки видео.
# Игра замедлена через slomo 0.2 (динамика эффекта боевая), поэтому скриншоты
# ловят весь полёт кристаллов. После сборки видео файл удаляется.

import os
import time

import api
import _rig


PREFIX = "invseq"
MAX_FRAMES = 60
MAX_SECONDS = 12.0


def _shots_dir():
    try:
        import unreal
        return os.path.join(unreal.Paths.project_saved_dir(), "Playtests", "Shots")
    except Exception:  # noqa: BLE001
        log_path = os.environ.get("PLAYTEST_LOG", "")
        base = os.path.dirname(os.path.dirname(log_path)) if log_path else ""
        return os.path.join(base, "Shots")


def _shot_sync(name, timeout=2.0):
    """Скриншот и ожидание готового файла: следующий кадр не затирает предыдущий."""
    directory = _shots_dir()
    try:
        os.makedirs(directory, exist_ok=True)
    except OSError:
        pass
    path = os.path.join(directory, name + ".png")
    try:
        if os.path.exists(path):
            os.remove(path)
    except OSError:
        pass

    api.exec_command("Playtest.Shot %s" % name)
    deadline = time.time() + timeout
    last_size = -1
    while time.time() < deadline:
        if os.path.exists(path):
            size = os.path.getsize(path)
            if size > 0 and size == last_size:
                return True
            last_size = size
        time.sleep(0.01)
    return False


def main():
    api.head(0, 0, 160, 0, 0, 0)
    api.wait(0.4)
    api.exec_command("SaoCombat.Equip R")
    api.wait_for(r"\[SaoCombat\.Equip\] hand=Right grabbed=1", 3.0)

    api.exec_command("SaoMenuOpen")
    api.wait(0.8)

    # Замедляем ВСЮ игру: динамика Niagara остаётся боевой, а между скриншотами
    # успевает пройти всего ~7 мс игрового времени.
    api.exec_command("slomo 0.05")
    api.wait(0.2)
    # Прогрев конвейера скриншотов: первый кадр после спавна не ждёт 0.5 с.
    _shot_sync("invseq_warm")

    # Стор: предмет исчезает, на его месте рождаются кристаллы.
    api.exec_command("SaoInventorySelfTest")

    captured = 0
    started = time.time()
    for index in range(MAX_FRAMES):
        if time.time() - started > MAX_SECONDS:
            break
        if not _shot_sync("%s_%03d" % (PREFIX, index)):
            api.log("video capture: кадр %d не сохранился за 2 с" % index)
            break
        captured += 1

    elapsed = time.time() - started
    api.log("video capture: frames=%d elapsed=%.2f fps=%.2f slomo=0.2" %
            (captured, elapsed, captured / max(elapsed, 0.001)))
    api.check("кадры эффекта сняты", captured >= 20, "frames=%d" % captured)


if __name__ == "__main__":
    _rig.run(main)