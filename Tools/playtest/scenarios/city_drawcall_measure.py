# Copyright quizy. Сценарий: замер draw calls стерео-кадра в ЧЕТЫРЁХ точках города.
#
# Зачем: приёмка плана city-drawcall-700 — `draw_p95 <= 700` (и `draw_med <= 550`)
# в трёх местах: спавн, центральная площадь, парк с высоты. Одной точки
# недостаточно: план прямо оговаривает, что замер на спавне — не приговор городу.
# Четвёртая точка (p_final_mirror) нужна отдельно: критерий Р1 говорит «p95
# ВКЛЮЧАЯ кадры захвата зеркала», а при ActivationRadiusCm=260 ни спавн (3.54 м
# от зеркала), ни площадь, ни парк захвата не включают — без неё Р1 не доказан.
# Порядок: spawn -> plaza -> park -> at_mirror; зеркало последним, чтобы кадры
# захвата и нагрев от него не влияли на первые три точки.
#
# Чем считается: штатным USaoPerfSubsystem — `SaoPerf.Start <label>` / `SaoPerf.Stop`.
# Draw calls берутся из GNumDrawCallsRHI[0] покадрово (SaoPerfSubsystem.cpp:300-306),
# то есть включают теневые проходы, base pass, прозрачность и захват зеркала.
# Сводка печатается одной строкой `SAOPERF_RESULT ... draw_med=... draw_p95=...`
# (SaoPerfSubsystem.cpp:427-431), CSV — в Saved/Profiling/ (SaoPerfSubsystem.cpp:343-349):
#   SaoPerf_<label>_<YYYYmmdd_HHMMSS>_summary.csv  и  ..._frames.csv
# (каталог именно `Saved/Profiling`, НЕ `Saved/Playtests/runs` — это каталог логов).
#
# Точки — координаты из существующего тура, не выдуманные (см. POINTS ниже).
# Захват зеркала идёт, пока игрок ближе ActivationRadiusCm
# (SaoMirrorActor.cpp:227; значение — Config/DefaultGame.ini [SaoVR.Mirror]).
# ПОСЛЕ Фазы 1 там 260 см, а зеркало стоит в 3.54 м от PlayerStart (комментарий
# в ini прямо это оговаривает), то есть на спавне now near=0 и захвата нет —
# это и есть цель Фазы 1, а не поломка. Поэтому «near на спавне» по умолчанию
# только сообщается (near=1 требуется, если выставить SAO_MEASURE_MIRROR_NEAR=1:
# так снимался baseline с ActivationRadiusCm=400).
# Проверка строкой: `SaoMirrorStatus` -> `[SaoMirror] near=.. menu=.. distance=..`
# (VRPlayerPawn.cpp:950-967, SaoMirrorActor.cpp:494-504). В точке p_final_mirror
# требуются и near=1, и menu=1; там же считается прокси кадров захвата по
# покадровому frames.csv (отдельного счётчика проходов зеркала в SaoPerf нет).
#
# Скриншоты для MAE до/после: Saved/Playtests/Shots/<label>.png (PlaytestRigInput.cpp:208-225),
# имена предсказуемые: p_final_spawn.png, p_final_plaza.png, p_final_park.png,
# p_final_mirror.png.
# Снимок делается ПОСЛЕ SaoPerf.Stop: кодирование PNG — это hitch, и в окно
# замера он попадать не должен. Поза при этом не менялась.
#
# Запуск (стерео 4128x2208 = 2064x2208 на глаз, как в Docs/PCVR-Performance.md:11):
#   $env:PLAYTEST_SCRIPT = '<repo>\Tools\playtest\scenarios\city_drawcall_measure.py'
#   $env:PLAYTEST_LOG    = '<repo>\Saved\Playtests\runs\city_drawcall_measure_<stamp>.log'
#   $env:PLAYTEST_API_DIR = '<repo>\Tools\playtest'
#   UnrealEditor.exe <uproject> /Game/SaoAssets/City/L_TownOfBeginnings `
#     -game -emulatestereo -ForceRes -ResX=4128 -ResY=2208 -windowed -nosplash -unattended `
#     -Playtest -PlaytestVR -SaoPerfWarmup=0 -SaoPerfSeconds=0 -abslog=<лог>
# `-nohmd` НЕ передавать: позу головы даёт синтетический HMD плагина PlaytestRig
# (Plugins/PlaytestRig/.../XR/PlaytestRigXR.cpp), а `-nohmd` его выключает.
# `-PlaytestVR` обязателен: в Config/DefaultEngine.ini [PlaytestRig] XR=False.
# Паспорт `SAOPERF env` в 5.8 печатает `eye=0x0 views=0` — это НЕ моно:
# r.StereoEmulationWidth/Height/Views объявлены нулём и -emulatestereo их не
# ставит (UnrealEngine.cpp:4283-4285), а глаз = viewport/2 и 2 вида даёт
# FFakeStereoRenderingDevice (UnrealEngine.cpp:4590, :4273). Поэтому стерео
# проверяется по viewport=4128x2208, а не по полю eye.
# `-SaoPerfWarmup=0 -SaoPerfSeconds=0` убирают собственный прогрев/авто-стоп
# подсистемы (SaoPerfSubsystem.cpp:72-81): окно целиком задаёт сценарий.
# Если флаги забыли — сценарий это увидит по строке `SAOPERF start ... warmup=`,
# подождёт лишнее и предупредит; замер останется валидным.
#
# Переопределяемое окружением: SAO_MEASURE_WARMUP (с, 6), SAO_MEASURE_SECONDS (с, 15,
# для p_final_mirror не меньше 6), SAO_MEASURE_POINTS (список меток через запятую —
# прогнать одну точку повторно), SAO_MEASURE_MIRROR_NEAR (0/1 — требовать near на
# спавне вместо «сообщить»), SAO_MEASURE_SHOTS_DIR (куда ждать PNG без PLAYTEST_LOG).

import os
import re
import traceback

import api
import _rig

# --- окна замера -----------------------------------------------------------
# Прогрев в сценарии — на случай, когда движковый warmup выключен: PSO/шейдеры
# нового вида компилируются именно здесь, и первый кадр после телепорта не
# должен попасть в выборку.
WARMUP_SECONDS = float(os.environ.get("SAO_MEASURE_WARMUP", "6.0"))
MEASURE_SECONDS = float(os.environ.get("SAO_MEASURE_SECONDS", "15.0"))
SETTLE_SECONDS = 0.75          # как в туре: пешка встаёт на пол после телепорта
RESULT_TIMEOUT = 30.0          # Stop пишет CSV и только потом печатает RESULT
SHOT_WAIT_SECONDS = 0.6        # PNG пишется движком на следующих кадрах
MIN_SAMPLES = 30               # меньше — это не замер, а «нет кадров»

# --- приёмка плана (city-drawcall-700-plan.md, критерий приёмки) -----------
DRAW_P95_BUDGET = 700.0
DRAW_MED_BUDGET = 550.0
FRAME_MED_BUDGET_MS = 11.1
FRAME_P95_BUDGET_MS = 13.9

# Эталонное окружение: 4128x2208 в окне = 2064x2208 на глаз, 2 вида
# (Docs/PCVR-Performance.md:11-14). viewport проверяется жёстко, eye — справочно:
# `r.StereoEmulationWidth/Height` в 5.8 объявлены нулём и паспорт честно печатает 0x0.
EXPECTED_VIEWPORT = (4128, 2208)

# Высота глаз в flat-режиме: пешка ставит камеру ровно на столько
# (VRPlayerPawn.cpp:189). Используется, когда камеру нечем поднять выше.
EYE_CM = 160.0

# Режим камеры: "flat" (XR-системы нет, камера прибита к 160 см) | "tracked" |
# "unknown". Заполняется в main() по логу, до первого замера.
CAMERA = {"mode": "unknown", "evidence": ""}

# Точки: (label, x, y, ground_z, yaw, head_z, pitch, откуда координаты)
# Координаты — из Tools/playtest/scenarios/city_500m_ue_tour.py и из сборки
# уровня, чтобы кадры «до/после» совпадали с уже снятыми туром, а не были
# придуманы заново.
POINTS = (
    ("p_final_spawn", -8350.0, 12400.0, 2.2, 180.0, 160.0, -10.0,
     "PlayerStart_City: Tools/city_build/ue_500m_build_level.py spawn_gameplay() "
     "(ps_b=(-83.5,-124.0) -> UE (-8350,12400), yaw 180 к центру парка); "
     "поза спавна — city_500m_ue_tour.py:197 (head 160, pitch -10). "
     "Зеркало SaoMirror_TrainingPark в 3.54 м от PlayerStart: при "
     "ActivationRadiusCm=400 (baseline) near=1 и захват в кадре; при 260 "
     "(после Фазы 1) near=0 — точка меряет город без захвата, это и есть дельта."),
    ("p_final_plaza", 700.0, -10100.0, 0.0, -135.0, 540.0, -28.0,
     "центральная площадь: city_500m_ue_tour.py:277 (07_fountain_dry_trees, "
     "сухой фонтан у ратуши, обзор с 5.4 м). Точка внутри TownHall_Plaza "
     "|X|<=20.5 м, Y 90..128 м (Tools/city_build/city_500m_spatial.py:193-194)."),
    ("p_final_park", -7350.0, 12400.0, 0.0, 180.0, 1100.0, -29.0,
     "парк: city_500m_ue_tour.py:252 (02_training_park_overview) — вид с 11 м "
     "на тренировочный парк и город, в кадре деревья + дома."),
    # Четвёртая точка — единственная, где захват зеркала гарантированно в кадре:
    # критерий Р1 говорит «p95 включая кадры захвата», а при ActivationRadiusCm=260
    # спавн (3.54 м) и площадь с парком его не включают. Стоим в 1.8 м.
    # Геометрия: зеркало mir_b=(-84.5,-127.4) Blender -> UE (-8450, 12740)
    # (ue_500m_build_level.py spawn_gameplay(): mir_b + spawn SaoMirror_TrainingPark;
    # преобразование — MIRROR_Y в ue500_coords.py:12-22). PlayerStart -> UE
    # (-8350, 12400) оттуда же. Вектор зеркало->старт в UE: (+100, -340) см,
    # длина 354 см — та же 3.54 м, что в комментарии ini.
    # 1.8 м по этому вектору: (-8399, 12567); смотреть В зеркало — обратный
    # вектор, yaw = atan2(+0.959, -0.282) = 106.4° (тот же yaw у тура, :253).
    # Меню: 1.8 м < MenuDistanceCm=260 -> menu=1 (SaoMirrorActor.cpp:251).
    ("p_final_mirror", -8399.0, 12567.0, 2.2, 106.4, 160.0, -12.0,
     "at_mirror: 1.8 м перед зеркалом SaoMirror_TrainingPark, взгляд в зеркало "
     "(yaw 106.4 как в city_500m_ue_tour.py:253). near=1 и menu=1 обязательны: "
     "1.8 м < ActivationRadiusCm и < MenuDistanceCm=260 (Config/DefaultGame.ini [SaoVR.Mirror])."),
)

RESULT_RE = re.compile(
    r"SAOPERF_RESULT label=(?P<label>\S+) samples=(?P<samples>\d+) "
    r"frame_avg=(?P<frame_avg>[\d.]+) frame_med=(?P<frame_med>[\d.]+) "
    r"frame_p95=(?P<frame_p95>[\d.]+) game_med=(?P<game_med>[\d.]+) "
    r"render_med=(?P<render_med>[\d.]+) gpu_med=(?P<gpu_med>[\d.]+) "
    r"gpu_p95=(?P<gpu_p95>[\d.]+) draw_med=(?P<draw_med>[\d.]+) "
    r"draw_p95=(?P<draw_p95>[\d.]+) prim_med=(?P<prim_med>[\d.]+) "
    r"prim_p95=(?P<prim_p95>[\d.]+) summary=(?P<summary>.+?) frames=(?P<frames>.+)$")

START_RE = re.compile(r"warmup=(?P<warmup>[\d.]+)s seconds=(?P<seconds>[\d.]+)s")
# Формат строки: `near=N menu=N distance=.. captureHz=.. [view=..cm shadows=..]
# target=.. material=.. widget=..`. view=/shadows= появились в Фазе 1
# (SaoMirrorActor.cpp GetStatusString) — берём их, если они есть: это прямое
# доказательство, что ключи CaptureMaxViewDistanceCm/bCaptureShadows применились.
MIRROR_RE = re.compile(r"\[SaoMirror\] near=(?P<near>\d) menu=(?P<menu>\d) "
                       r"distance=(?P<distance>[\d.]+)")
MIRROR_VIEW_RE = re.compile(r"view=(?P<view>\d+)cm shadows=(?P<shadows>\d)")
SHOT_RE = re.compile(r"PlaytestRig: screenshot '(?P<path>.+)'")

_ENV_LOGGED = {"done": False}


def shot_path_for(name):
    """Путь скриншота по тем же правилам, что в PlaytestRigInput.cpp:210-223."""
    shots_dir = os.environ.get("SAO_MEASURE_SHOTS_DIR", "")
    if not shots_dir:
        log_path = os.environ.get("PLAYTEST_LOG", "")
        # <repo>/Saved/Playtests/runs/x.log -> <repo>/Saved/Playtests/Shots
        if log_path:
            shots_dir = os.path.join(os.path.dirname(os.path.dirname(log_path)), "Shots")
    return os.path.join(shots_dir, name + ".png") if shots_dir else None


def drain_log():
    """
    Выбросить накопленный буфер лога перед командой.

    Почему обязательно: `api.wait_for` возвращает ПЕРВОЕ совпадение из очереди,
    а очередь копится с прошлых ожиданий. Проверено на прогоне 2026-12-04:
    `SaoMirrorStatus` напечатал near=1, а проверка получила near=0 из строки
    на 2 секунды старше — точки у зеркала падали FAIL при живом near=1.
    """
    reader = getattr(api, "_read_log", None)
    if reader is None:
        return 0
    try:
        return len(reader() or [])
    except Exception:  # noqa: BLE001 — слив диагностики не должен валить замер
        return 0


def mirror_status(expect_near=None, point_label=""):
    """
    Состояние зеркала одной строкой (`SaoMirrorStatus`).

    Возвращает dict или None; никогда не бросает — отсутствие строки не должно
    валить замер. expect_near задаёт требование к near (0/1) или None = только
    сообщить: near зависит от ActivationRadiusCm в ini и Фаза 1 его снизила.

    Берётся ПОСЛЕДНЯЯ строка окна, а не первая: буфер лога не пуст после
    предыдущих ожиданий, и старая строка near=0 иначе подменяет свежую near=1.
    """
    try:
        drain_log()
        api.exec_command("SaoMirrorStatus")
        matches = _rig.read_lines(r"\[SaoMirror\] near=\d", 3.0, silent=0.35)
    except Exception as exc:  # noqa: BLE001 — диагностика важнее строгости
        api.warn("SaoMirrorStatus не отработал: %s" % exc)
        return None

    line = matches[-1][0] if matches else None
    if line is None:
        api.warn("нет строки `[SaoMirror] near=...` — проверить зеркало не удалось "
                 "(команда SaoMirrorStatus живёт на пешке, VRPlayerPawn.cpp:950)")
        return None

    match = MIRROR_RE.search(line)
    if match is None:
        api.log("SaoMirror: %s" % line)
        return None

    # ВНИМАНИЕ: третье поле в строке `distance=` — это НЕ сантиметры, а MenuAlpha
    # (0..1): GetStatusString печатает MenuAlpha под меткой distance.
    # Дистанцию до зеркала берём из геометрии точки, а не отсюда.
    info = {"line": line, "near": int(match.group("near")),
            "menu": int(match.group("menu")), "menu_alpha": float(match.group("distance"))}
    # Поля Фазы 1: view= — реальный MaxViewDistanceOverride захвата, shadows= —
    # остались ли теневые проходы. Если строки нет (старая сборка) — просто нет ключей.
    view = MIRROR_VIEW_RE.search(line)
    if view is not None:
        info["capture_view_cm"] = int(view.group("view"))
        info["capture_shadows"] = int(view.group("shadows"))
        api.log("MIRROR capture: view=%dcm shadows=%d (ожидание Фазы 1: 1200 и 0)"
                % (info["capture_view_cm"], info["capture_shadows"]))
        if point_label != "p_final_mirror":
            api.log("MIRROR capture: ключи Фазы 1 в рантайме живые (view/shadows в статусе)")
    api.log("MIRROR %s near=%d menu=%d menu_alpha=%.2f | %s"
            % (point_label or "точка", info["near"], info["menu"],
               info["menu_alpha"], line))

    if expect_near is None:
        # Ожидание не задано: сообщаем и трактуем результат, но не валим замер —
        # near зависит от ActivationRadiusCm в ini, а его меняет Фаза 1.
        if info["near"] == 0:
            api.log("MIRROR %s: захвата в кадре нет (ближе ActivationRadiusCm не подошли) — "
                    "это ожидаемо при ActivationRadiusCm=260; с baseline, снятым при 400, "
                    "сравнивать можно только с этой оговоркой" % (point_label or "точка"))
        else:
            api.log("MIRROR %s: захват идёт, draw calls зеркала входят в замер"
                    % (point_label or "точка"))
        return info

    api.check("зеркало в ожидаемом состоянии (near=%d) в точке %s"
              % (expect_near, point_label or "?"),
              info["near"] == expect_near,
              "near=%d menu=%d (последняя строка буфера) — ожидался near=%d; "
              "ActivationRadiusCm из Config/DefaultGame.ini [SaoVR.Mirror]"
              % (info["near"], info["menu"], expect_near))
    return info


def take_shot(name):
    """Скриншот точки; путь берём из лога плагина, чтобы отчёт был точным."""
    try:
        api.shot(name)
        line = api.wait_for(SHOT_RE.pattern, 5.0)
        path = None
        if line is not None:
            found = SHOT_RE.search(line)
            path = found.group("path") if found else None
        api.wait(SHOT_WAIT_SECONDS)

        expected = shot_path_for(name)
        if expected and path is None:
            path = expected
        api.log("SHOT %s -> %s" % (name, path or "(путь не подтверждён логом)"))
        if expected:
            exists = os.path.isfile(expected) and os.path.getsize(expected) > 1000
            if not exists:
                api.warn("скриншот %s ещё не на диске (пишется на следующих кадрах?)" % expected)
        return path
    except Exception as exc:  # noqa: BLE001 — кадр не должен валить замер
        api.warn("скриншот %s не сделан: %s" % (name, exc))
        return None


def required_near(label):
    """
    Ожидаемый near для точки: None (только сообщить) или 0/1 (проверять).

    p_final_mirror — всегда 1: 1.8 м меньше и 260, и 400 см, тут захват обязан
    идти, иначе точка не доказывает ничего.
    p_final_spawn — по умолчанию не проверяется: при ActivationRadiusCm=260
    distance 3.54 м даёт near=0, и требовать 1 значило бы гарантированный FAIL
    на верном коде. SAO_MEASURE_MIRROR_NEAR=1 включает strict-режим (так
    снимался baseline при 400 см), 0 — требовать «захвата на спавне нет».
    """
    if label == "p_final_mirror":
        return 1

    raw = os.environ.get("SAO_MEASURE_MIRROR_NEAR", "").strip()
    if raw in ("", "any"):
        return None
    if label != "p_final_spawn":
        return None
    return 1 if raw in ("1", "true", "yes") else 0


def frames_hot(result):
    """
    Сколько кадров выделялись по draw calls — прокси «в кадре шёл захват зеркала».

    SaoPerf пишет покадровый CSV (SaoPerfSubsystem.cpp:400-413, колонки
    frame,frame_ms,game_ms,render_ms,gpu_ms,drawcalls,primitives), но НЕ разделяет
    проходы: draw_med/draw_p95 считаются по GNumDrawCallsRHI[0], куда захват
    входит одной суммой. Отдельного счётчика «draw зеркального прохода» в
    подсистеме нет, поэтому честный ответ — сравнение с медианой: при CaptureHz=12
    кадры захвата идут примерно каждый 3-8-й кадр, и они должны выбиваться вверх.
    """
    path = (result.group("frames") or "").strip().strip('"')
    if not path or not os.path.isfile(path):
        return None
    try:
        values = []
        with open(path, "r", encoding="utf-8", errors="replace") as handle:
            header = handle.readline()
            for line in handle:
                parts = line.strip().split(",")
                if len(parts) < 6:
                    continue
                try:
                    values.append(float(parts[5]))
                except ValueError:
                    continue
        if not values:
            return None
        ordered = sorted(values)
        median = ordered[len(ordered) // 2]
        hot = [value for value in values if value > median * 1.2]
        return {"file": path, "frames": len(values),
                "draw_median": median, "draw_max": ordered[-1],
                "hot_frames": len(hot), "hot_ratio": round(len(hot) / float(len(values)), 3)}
    except OSError as exc:
        api.warn("frames.csv не прочитан: %s" % exc)
        return None


def check_env(line):
    """
    Проверить паспорт окружения, а не «на глаз».

    Почему нельзя требовать eye=2064x2208 из строки: SaoPerf печатает размер глаза
    из CVar `r.StereoEmulationWidth/Height`, а они объявлены со значением 0
    (UnrealEngine.cpp:4283-4285) и `-emulatestereo` их не выставляет. Реальный
    размер задаёт `FFakeStereoRenderingDevice(GSystemResolution.ResX / 2,
    GSystemResolution.ResY)` (UnrealEngine.cpp:4590), NumViews по умолчанию 2
    (:4273). Поэтому при -ResX=4128 глаз = 2064x2208, а в паспорте honest 0x0.
    Проверяем то, что действительно доказывает стерео: viewport=ResXxResY.
    """
    size = re.search(r"viewport=(?P<w>\d+)x(?P<h>\d+)", line)
    eye = re.search(r"eye=(?P<w>\d+)x(?P<h>\d+)", line)
    views = re.search(r"views=(?P<n>\d+)", line)
    if size is None:
        api.warn("паспорт без viewport= — окружение не подтверждено")
        return

    width, height = int(size.group("w")), int(size.group("h"))
    expected_eye = (width // 2, height)
    api.check("паспорт замера: viewport=%dx%d" % (EXPECTED_VIEWPORT[0], EXPECTED_VIEWPORT[1]),
              (width, height) == EXPECTED_VIEWPORT,
              "viewport=%dx%d — числа несравнимы с эталоном 1224/1874 "
              "(Docs/PCVR-Performance.md:11-14)" % (width, height))

    eye_w = int(eye.group("w")) if eye else 0
    eye_h = int(eye.group("h")) if eye else 0
    if eye_w == 0 or eye_h == 0:
        api.log("ENV eye=0x0 — это НЕ моно: -emulatestereo даёт глаз %dx%d "
                "(viewport/2, UnrealEngine.cpp:4590) и %s видов (:4273)"
                % (expected_eye[0], expected_eye[1], views.group("n") if views else "2"))
    elif (eye_w, eye_h) != expected_eye:
        api.warn("паспорт eye=%dx%d расходится с viewport/2 = %dx%d"
                 % (eye_w, eye_h, expected_eye[0], expected_eye[1]))


def detect_camera_mode():
    """
    Может ли камера вообще подняться выше 160 см в этом запуске.

    Проверено прогоном 2026-12-04 (p3_merged_tour_20261204_053919.log):
      `LogPlaytestRig: PlaytestRig: XR=on hmdModule=registered system=none`
      `LogSaoVR: Warning: VR pawn: no HMD connected, running flat, camera lifted to 160 cm`
    При `GEngine->XRSystem == nullptr` пешка уходит в flat-ветку и ПРИБИВАЕТ
    камеру к 160 см относительно пола пешки (VRPlayerPawn.cpp:176-190), поэтому
    `Playtest.Head 0 0 540 ...` пишет позу в state рига, но камеру не двигает:
    её некому читать (поза отдаётся через GetCurrentPose, XR-системы нет).
    Определяем это по самому логу, а не догадкой: строка печатается один раз
    в BeginPlay, до старта скрипта.

    Возвращает (mode, evidence): "flat" | "tracked" | "unknown".
    """
    log_path = os.environ.get("PLAYTEST_LOG", "")
    if not log_path or not os.path.isfile(log_path):
        return "unknown", "PLAYTEST_LOG не задан — режим камеры не определить"

    try:
        with open(log_path, "r", encoding="utf-8", errors="replace") as handle:
            text = handle.read()
    except OSError as exc:
        return "unknown", "лог не прочитан: %s" % exc

    flat_marker = "no HMD connected, running flat"
    none_marker = "system=none"
    if flat_marker in text:
        return "flat", "лог: `VR pawn: no HMD connected, running flat, camera lifted to 160 cm`"
    if none_marker in text:
        return "flat", "лог: `PlaytestRig: XR=on hmdModule=registered system=none`"
    if "tracking origin = LocalFloor" in text:
        return "tracked", "лог: `VR pawn: tracking origin = LocalFloor (HMD connected)`"
    return "unknown", "в логе нет ни flat-, ни LocalFloor-строки"


def measure_point(point):
    """Телепорт -> поза -> прогрев -> SaoPerf.Start/Stop -> скриншот. Возвращает сводку точки.

    Руки НЕ трогаем вообще: в этом файле нет ни одного api.hand/grip/trigger/curve/
    button (проверяется грепом). Поэтому синтетических нажатий по меню зеркала
    не бывает — оно может открыться только само по близости (MenuDistanceCm),
    и точка завершается независимо от того, ответило оно на что-то или нет.
    """
    label, x, y, ground_z, yaw, head_z, pitch, note = point

    # В flat-режиме камера прибита к 160 см (см. detect_camera_mode): просить
    # 540/1100 бессмысленно — поза уйдёт в state рига и будет проигнорирована.
    # Тогда мерим честно со 160 см и говорим об этом одной строкой, чтобы
    # никто не подписал результат как «с 5.4 м».
    effective_head_z = head_z
    if CAMERA["mode"] == "flat" and head_z > EYE_CM:
        effective_head_z = EYE_CM
        api.log("CAMERA flat: точка %s заказана с head_z=%.0f, меряем со %.0f см "
                "(камера прибита пешкой в flat-режиме)" % (label, head_z, EYE_CM))

    api.log("POINT %s: x=%.0f y=%.0f gz=%.1f yaw=%.1f head_z=%.0f pitch=%.1f | %s"
            % (label, x, y, ground_z, yaw, effective_head_z, pitch, note))

    # 1) Позиция. SaoTravel.To <X> <Y> <GroundZ> [yaw] ставит пешку и её yaw
    #    (SaoCombatConsole.cpp:198-226); голова — отдельно, Playtest.Head.
    api.exec_command("SaoTravel.To %.1f %.1f %.1f %.1f" % (x, y, ground_z, yaw))
    api.wait(SETTLE_SECONDS)
    # api.head() всегда шлёт шесть значений (api.py:203-205), а Playtest.Head
    # требует именно шесть (PlaytestRigModule.cpp:26-37, 62-70): меньше — usage
    # и поза не меняется. Передаём явно, чтобы не зависеть от дефолтов.
    api.head(0, 0, effective_head_z, pitch, 0, 0)
    api.wait(SETTLE_SECONDS)

    cam = api.camera_location()
    rot = api.camera_rotation()
    api.log("CAM %s = (%.0f, %.0f, %.0f) rot=(P=%.1f, Y=%.1f)"
            % (label, cam.x, cam.y, cam.z, rot.pitch, rot.yaw))

    # Телепорт мог не сработать (нет пешки) — тогда молча замерили бы другое место.
    flat = ((float(cam.x) - x) ** 2 + (float(cam.y) - y) ** 2) ** 0.5
    api.check("пешка в точке %s (по X/Y, допуск 200 см)" % label, flat <= 200.0,
              "cam=(%.0f, %.0f) цель=(%.0f, %.0f) расхождение %.0f см"
              % (cam.x, cam.y, x, y, flat))
    # Поза головы: проверка ДВУСТОРОННЯЯ, с эффективной высотой.
    # Считаем против effective_head_z, а не против заказанной: в flat-режиме
    # выше 160 см камера физически не поднимается, и требовать 540 значило бы
    # валить прогон за то, что движок не умеет (причина — в detect_camera_mode).
    # Допуск по Z узкий (40 см или 15 %): он должен поймать именно «камера не
    # там», а не съесть полсотни сантиметров дрейфа.
    target_z = ground_z + effective_head_z
    tolerance = max(40.0, effective_head_z * 0.15)
    api.check("камера на высоте точки %s (%.0f ± %.0f см)" % (label, target_z, tolerance),
              abs(float(cam.z) - target_z) <= tolerance,
              "cam.z=%.0f, ожидалось %.0f (ground_z=%.1f + head_z=%.0f). "
              "Расхождение больше допуска = поза не применилась"
              % (cam.z, target_z, ground_z, effective_head_z))

    mirror = mirror_status(expect_near=required_near(label), point_label=label)
    if label == "p_final_mirror" and mirror is not None:
        # Для этой точки важно не только «захват идёт», но и что меню открыто:
        # так проверяется сам механизм дистанций (MenuDistanceCm=260), а не факт «near».
        # Дистанцию берём из геометрии точки (1.8 м), а не из строки: её поле
        # `distance=` — это MenuAlpha, а не сантиметры (см. mirror_status).
        api.check("меню зеркала открыто (menu=1) в 180 см от зеркала",
                  mirror["menu"] == 1,
                  "menu=%d menu_alpha=%.2f при MenuDistanceCm=260"
                  % (mirror["menu"], mirror["menu_alpha"]))

    # 2) Прогрев на месте: PSO/шейдеры этого вида компилируются здесь.
    api.wait(WARMUP_SECONDS)

    # 3) Замер.
    api.exec_command("SaoPerf.Start %s" % label)
    start_line = api.wait_for(r"SAOPERF start label=%s\b" % re.escape(label), 5.0)
    api.check("SaoPerf.Start %s принят подсистемой" % label, start_line is not None,
              start_line or "нет `SAOPERF start ...` — SaoPerfSubsystem не активен")
    if start_line is None:
        # Точка всё равно «завершена»: следующий шаг не должен зависеть от неё,
        # а маркер нужен, чтобы прогон дошёл до RESULT и JSON.
        api.log("[measure] %s done" % label)
        return {"label": label, "error": "SaoPerf.Start не подтверждён", "cam": None}

    internal_warmup = 0.0
    internal_seconds = 0.0
    match = START_RE.search(start_line)
    if match is not None:
        internal_warmup = float(match.group("warmup"))
        internal_seconds = float(match.group("seconds"))
    api.log("SAOPERF window label=%s internal_warmup=%.1fs internal_seconds=%.1fs"
            % (label, internal_warmup, internal_seconds))

    if internal_warmup > 0.05:
        api.log("внимание: движковый warmup=%.1f с тоже вычтен из окна — ждём %s"
                % (internal_warmup,
                   "лишние %.1f с" % internal_warmup))
    if 0.0 < internal_seconds <= internal_warmup + MEASURE_SECONDS:
        api.warn("движковый авто-стоп (seconds=%.1f) сработает раньше SaoPerf.Stop: "
                 "запускать без -SaoPerfSeconds (или с -SaoPerfSeconds=0)" % internal_seconds)

    # Точка у зеркала короче 6 с не наберёт кадров захвата: при CaptureHz=12
    # (Config/DefaultGame.ini [SaoVR.Mirror]) это ~72 захвата — с запасом на
    # то, что p95 считается по всем пробам окна.
    if label == "p_final_mirror" and MEASURE_SECONDS < 6.0:
        api.warn("окно точки у зеркала %.1f с < 6 с: кадров захвата будет мало "
                 "(CaptureHz=12), критерий Р1 может не подтвердиться" % MEASURE_SECONDS)

    # Паспорт окружения печатается один раз и только на первом Start — именно он
    # доказывает, что замер шёл в стерео 2064x2208 на глаз, MSAA 4x, screenpct=100.
    if not _ENV_LOGGED["done"]:
        env_line = api.wait_for(r"SAOPERF env viewport=", 2.0)
        _ENV_LOGGED["done"] = True
        if env_line is None:
            api.warn("нет строки `SAOPERF env ...` — окружение замера не подтверждено")
        else:
            api.log("ENV %s" % env_line)
            check_env(env_line)
            _ENV_LOGGED["env"] = env_line

    api.wait(internal_warmup + MEASURE_SECONDS)

    api.exec_command("SaoPerf.Stop")
    result_line, result = _rig.wait_match(RESULT_RE.pattern, RESULT_TIMEOUT)
    api.check("сводка замера %s получена (SAOPERF_RESULT)" % label, result is not None,
              result_line or "нет `SAOPERF_RESULT` (кадров нет? warmup больше окна?)")

    # 4) Скриншот — после Stop, чтобы кодирование PNG не попало в выборку.
    shot = take_shot(label)

    payload = {"label": label,
               "point": {"x": x, "y": y, "ground_z": ground_z, "yaw": yaw,
                         "head_z_requested": head_z, "head_z_effective": effective_head_z,
                         "pitch": pitch},
               "camera_mode": CAMERA["mode"],
               "cam": {"x": float(cam.x), "y": float(cam.y), "z": float(cam.z)},
               "mirror": mirror, "shot": shot,
               "internal_warmup_s": internal_warmup, "internal_seconds": internal_seconds}
    if result is None:
        payload["error"] = "no SAOPERF_RESULT"
        api.log("[measure] %s done" % label)
        return payload

    samples = int(result.group("samples"))
    draw_med = float(result.group("draw_med"))
    draw_p95 = float(result.group("draw_p95"))
    frame_med = float(result.group("frame_med"))
    frame_p95 = float(result.group("frame_p95"))
    hot = frames_hot(result)

    payload.update({
        "samples": samples,
        "frame_med_ms": frame_med, "frame_p95_ms": frame_p95,
        "game_med_ms": float(result.group("game_med")),
        "render_med_ms": float(result.group("render_med")),
        "gpu_med_ms": float(result.group("gpu_med")),
        "draw_med": draw_med, "draw_p95": draw_p95,
        "prim_med": float(result.group("prim_med")),
        "prim_p95": float(result.group("prim_p95")),
        "summary": result.group("summary"), "frames": result.group("frames"),
        "hot_frames": hot,
    })

    if hot is not None:
        api.log("[measure] %s frames: %d кадров, draw med=%.0f max=%.0f, "
                "выше медианы на 20%%: %d (%.0f%%) — прокси кадров с захватом зеркала"
                % (label, hot["frames"], hot["draw_median"], hot["draw_max"],
                   hot["hot_frames"], hot["hot_ratio"] * 100.0))

    api.log("[measure] %s result samples=%d draw_med=%.0f draw_p95=%.0f "
            "frame_med=%.2fms frame_p95=%.2fms | csv=%s"
            % (label, samples, draw_med, draw_p95, frame_med, frame_p95,
               result.group("summary")))

    api.check("замер %s валиден: samples >= %d" % (label, MIN_SAMPLES),
              samples >= MIN_SAMPLES,
              "samples=%d (мало: окно съедено warmup? запущено без -SaoPerfWarmup=0?)" % samples)
    api.check("бюджет %s: draw_p95 <= %.0f" % (label, DRAW_P95_BUDGET),
              draw_p95 <= DRAW_P95_BUDGET, "draw_p95=%.0f (med %.0f)" % (draw_p95, draw_med))
    api.check("бюджет %s: draw_med <= %.0f" % (label, DRAW_MED_BUDGET),
              draw_med <= DRAW_MED_BUDGET, "draw_med=%.0f" % draw_med)
    api.check("бюджет %s: frame_med <= %.1f мс" % (label, FRAME_MED_BUDGET_MS),
              frame_med <= FRAME_MED_BUDGET_MS, "frame_med=%.2f мс" % frame_med)
    api.check("бюджет %s: frame_p95 <= %.1f мс" % (label, FRAME_P95_BUDGET_MS),
              frame_p95 <= FRAME_P95_BUDGET_MS, "frame_p95=%.2f мс" % frame_p95)

    api.log("[measure] %s done" % label)
    return payload


def select_points():
    """SAO_MEASURE_POINTS=p_final_plaza — прогнать только эти точки (идемпотентно)."""
    wanted = [name.strip() for name in os.environ.get("SAO_MEASURE_POINTS", "").split(",")
              if name.strip()]
    if not wanted:
        return list(POINTS)

    known = {point[0] for point in POINTS}
    unknown = [name for name in wanted if name not in known]
    if unknown:
        api.warn("неизвестные метки в SAO_MEASURE_POINTS: %s (есть %s)"
                 % (unknown, sorted(known)))
    return [point for point in POINTS if point[0] in wanted]


def main():
    api.log("=== city drawcall measure: 4 точки, стерео ===")
    api.log("окна: warmup=%.1f с, замер=%.1f с, рук не трогаем (одинаково до/после)"
            % (WARMUP_SECONDS, MEASURE_SECONDS))

    # Режим камеры — до всего остального: от него зависит, какие высоты точек
    # вообще достижимы. Причина проверяется по логу, а не предполагается.
    CAMERA["mode"], CAMERA["evidence"] = detect_camera_mode()
    api.log("CAMERA_MODE %s — %s" % (CAMERA["mode"], CAMERA["evidence"]))
    if CAMERA["mode"] == "flat":
        api.warn("камера прибита к %.0f см (XR-системы нет в этом запуске): точки с "
                 "заказанной высотой больше %.0f см будут сняты со %.0f см и помечены "
                 "в отчёте как eye-level. Чтобы получить высотные кадры, нужен запуск, "
                 "где GEngine->XRSystem существует — это вне сценария"
                 % (EYE_CM, EYE_CM, EYE_CM))

    # Тремор выключен: кадр до/после сравнивается по геометрии, а не по дрожанию позы.
    api.human(False)
    # Как в туре: SaoSkills досоздаёт стол/меч, дюммики и кисти устаиваются.
    api.wait(4.0)

    # Состояние зеркала ДО перемещений: на спавне пешка уже стоит в PlayerStart,
    # поэтому это и есть ответ на вопрос «захват в точке 1 был или нет».
    mirror_spawn = mirror_status(expect_near=required_near("p_final_spawn"), point_label="p_final_spawn")

    points = select_points()
    api.check("выбрана хотя бы одна точка", len(points) > 0,
              "метки=%s" % [point[0] for point in points])

    results = []
    for point in points:
        try:
            results.append(measure_point(point))
        except Exception:  # noqa: BLE001 — одна сломанная точка не отменяет остальные
            api.log_error("[measure] %s исключение:\n%s" % (point[0], traceback.format_exc()))
            api.check("точка %s измерена без исключений" % point[0], False,
                      "traceback в логе выше")
            results.append({"label": point[0], "error": "exception"})

    measured = [item for item in results if "draw_p95" in item]
    api.check("замерены все выбранные точки (%d)" % len(points),
              len(measured) == len(points),
              "готово %d из %d: %s" % (len(measured), len(points),
                                       [item.get("label") for item in results]))

    # Одной строкой — то, что читает агент/человек в отчёте.
    api.log("[measure] summary %s" % " | ".join(
        "%s: draw_p95=%.0f draw_med=%.0f frame_med=%.2f%s"
        % (item["label"], item["draw_p95"], item["draw_med"], item["frame_med_ms"],
           "" if item.get("point", {}).get("head_z_effective", 0)
           == item.get("point", {}).get("head_z_requested", 0)
           else " (eye-level %.0f см)" % item["point"]["head_z_effective"])
        for item in measured))

    _rig.save_json("city_drawcall_measure", {
        "warmup_s": WARMUP_SECONDS, "measure_s": MEASURE_SECONDS,
        "camera_mode": CAMERA["mode"], "camera_evidence": CAMERA["evidence"],
        "budget": {"draw_p95": DRAW_P95_BUDGET, "draw_med": DRAW_MED_BUDGET,
                   "frame_med_ms": FRAME_MED_BUDGET_MS,
                   "frame_p95_ms": FRAME_P95_BUDGET_MS},
        "env": _ENV_LOGGED.get("env"),
        "mirror_at_spawn": mirror_spawn,
        "csv_dir": "Saved/Profiling",
        "shots_dir": "Saved/Playtests/Shots",
        "points": results,
    })


_rig.run(main)