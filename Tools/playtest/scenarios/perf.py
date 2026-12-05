# Copyright quizy. Сценарий: перф-бюджет VR (draw calls, primitives, FPS).
#
# Что доказывает (числа, а не «стало лучше»):
#   * игра держит бюджет кадра на целевом железе: медианный frame_ms <= 11.1 (90 Гц)
#     и p95 <= 13.9 мс;
#   * draw calls p95 <= 600 и primitives p95 <= 1.5M — это цель агента оптимизации
#     (Docs/recon/level.md:327, SaoPerfSubsystem.cpp:350-352);
#   * замер снят штатным USaoPerfSubsystem (SaoPerf.Start/Stop), а не «на глазок»:
#     в ответе `SAOPERF_RESULT ... draw_p95=... prim_p95=... summary=<csv> frames=<csv>`.
#
# Бюджеты — параметры: правь константы ниже, когда агент оптимизации назовёт цель.
# Если прогнать без шлема/в другом разрешении — числа не переносимы на шлем, об этом
# сценарий пишет в отчёт (env viewport/AA из `SAOPERF env ...`).
#
# Запуск:
#   cd Tools\playtest
#   .\run_script.ps1 -Script scenarios\perf.py -TimeoutSec 600

import re

import api
import _rig

# --- бюджеты (менять здесь, если цель другая) ------------------------------
FRAME_BUDGET_MS = 11.1        # 90 Гц (Quest Link); для 72 Гц поставить 13.9
FRAME_P95_BUDGET_MS = 13.9    # редкие кадры тоже не должны вылетать из 72 Гц
DRAW_CALL_BUDGET = 600.0      # draw calls p95 (цель task-5)
PRIMITIVE_BUDGET = 1500000.0  # primitives p95 (цель task-5)
MIN_SAMPLES = 30              # меньше — замер не считается

WARMUP_SECONDS = 5.0          # SaoPerfWarmup по умолчанию
MEASURE_SECONDS = 3.0         # сколько копим после прогрева

RESULT_RE = re.compile(
    r"SAOPERF_RESULT label=(?P<label>\S+) samples=(?P<samples>\d+) "
    r"frame_avg=(?P<frame_avg>[\d.]+) frame_med=(?P<frame_med>[\d.]+) "
    r"frame_p95=(?P<frame_p95>[\d.]+) game_med=(?P<game_med>[\d.]+) "
    r"render_med=(?P<render_med>[\d.]+) gpu_med=(?P<gpu_med>[\d.]+) "
    r"gpu_p95=(?P<gpu_p95>[\d.]+) draw_med=(?P<draw_med>[\d.]+) "
    r"draw_p95=(?P<draw_p95>[\d.]+) prim_med=(?P<prim_med>[\d.]+) "
    r"prim_p95=(?P<prim_p95>[\d.]+) summary=(?P<summary>.+?) frames=(?P<frames>.+)$")

STATUS_RE = re.compile(
    r"SAOPERF status label=(?P<label>\S+) running=(?P<running>\d) frames=(?P<frames>\d+) "
    r"frame_med=(?P<frame_med>[\d.]+)ms game_med=(?P<game_med>[\d.]+)ms "
    r"render_med=(?P<render_med>[\d.]+)ms gpu_med=(?P<gpu_med>[\d.]+)ms")

ENV_RE = re.compile(r"SAOPERF env viewport=(?P<viewport>\S+) eye=(?P<eye>\S+) "
                    r"aa=(?P<aa>\d+) msaa=(?P<msaa>\d+) screenpct=(?P<screenpct>[\d.]+)")


def fps_from_ms(ms):
    return 1000.0 / ms if ms > 0.0 else 0.0


def main():
    api.log("=== perf: бюджет VR (frame/draw calls/primitives) ===")
    api.head(0, 0, 160, 0, 0, 0)
    api.wait(0.8)

    # Штатные stat-панели: для скриншота и ручной сверки, числа берём из SaoPerf.
    api.exec_command("stat unit")
    api.exec_command("stat rhi")
    api.wait(0.6)
    api.shot("perf_stat_unit_rhi")
    api.exec_command("stat none")
    api.wait(0.2)

    api.exec_command("SaoPerf.Start playtest_perf")
    started = api.wait_for(r"SAOPERF start label=playtest_perf", 3.0)
    api.check("замер SaoPerf начат", started is not None,
              started or "нет `SAOPERF start ...` — подсистема SaoPerf недоступна")
    if started is None:
        _rig.save_json("perf", {"error": "SaoPerf.Start недоступен"})
        return

    env_line = api.wait_for(ENV_RE.pattern, 2.0)
    api.log("окружение замера: %s" % (env_line or "(нет строки SAOPERF env)"))

    # Прогрев 5 с отбрасывается движком, поэтому ждём warmup + окно замера.
    api.wait(WARMUP_SECONDS + MEASURE_SECONDS + 1.0)

    api.exec_command("SaoPerf.Status")
    status_line, status = _rig.wait_match(STATUS_RE.pattern, 3.0)
    api.check("SaoPerf.Status читается во время замера", status is not None,
              status_line or "нет `SAOPERF status ...`")
    if status is not None:
        api.check("кадры копятся (frames > 0)", int(status.group("frames")) > 0,
                  "frames=%s" % status.group("frames"))

    api.exec_command("SaoPerf.Stop")
    result_line, result = _rig.wait_match(RESULT_RE.pattern, 15.0)
    api.check("замер завершён и сводка получена", result is not None,
              result_line or "нет `SAOPERF_RESULT ...` — кадров нет"
              " (warmup 5 с больше окна прогона?)")
    if result is None:
        _rig.save_json("perf", {"error": "no SAOPERF_RESULT", "status": status_line})
        return

    samples = int(result.group("samples"))
    frame_med = float(result.group("frame_med"))
    frame_p95 = float(result.group("frame_p95"))
    gpu_med = float(result.group("gpu_med"))
    draw_med = float(result.group("draw_med"))
    draw_p95 = float(result.group("draw_p95"))
    prim_med = float(result.group("prim_med"))
    prim_p95 = float(result.group("prim_p95"))
    fps_med = fps_from_ms(frame_med)
    fps_p95 = fps_from_ms(frame_p95)

    api.log("SAMPLES %d | frame_med %.2f ms (%.1f fps), p95 %.2f ms (%.1f fps), gpu_med %.2f ms"
            % (samples, frame_med, fps_med, frame_p95, fps_p95, gpu_med))
    api.log("DRAW CALLS med %.0f p95 %.0f | PRIMITIVES med %.0f p95 %.0f"
            % (draw_med, draw_p95, prim_med, prim_p95))

    api.check("замер валиден: samples >= %d" % MIN_SAMPLES, samples >= MIN_SAMPLES,
              "samples=%d" % samples)
    api.check("медианный кадр в бюджете %.1f мс (%.0f fps)" % (FRAME_BUDGET_MS, fps_from_ms(FRAME_BUDGET_MS)),
              frame_med <= FRAME_BUDGET_MS,
              "frame_med=%.2f мс = %.1f fps" % (frame_med, fps_med))
    api.check("p95 кадра в бюджете %.1f мс" % FRAME_P95_BUDGET_MS,
              frame_p95 <= FRAME_P95_BUDGET_MS,
              "frame_p95=%.2f мс = %.1f fps" % (frame_p95, fps_p95))
    api.check("draw calls p95 <= %.0f" % DRAW_CALL_BUDGET, draw_p95 <= DRAW_CALL_BUDGET,
              "draw_p95=%.0f (med %.0f)" % (draw_p95, draw_med))
    api.check("primitives p95 <= %.2fM" % (PRIMITIVE_BUDGET / 1e6),
              prim_p95 <= PRIMITIVE_BUDGET,
              "prim_p95=%.0f (med %.0f)" % (prim_p95, prim_med))

    payload = {
        "samples": samples, "frame_med_ms": frame_med, "frame_p95_ms": frame_p95,
        "fps_med": round(fps_med, 1), "fps_p95": round(fps_p95, 1),
        "gpu_med_ms": gpu_med,
        "draw_med": draw_med, "draw_p95": draw_p95,
        "prim_med": prim_med, "prim_p95": prim_p95,
        "budget": {"frame_ms": FRAME_BUDGET_MS, "frame_p95_ms": FRAME_P95_BUDGET_MS,
                   "draw_calls_p95": DRAW_CALL_BUDGET, "primitives_p95": PRIMITIVE_BUDGET},
        "env": env_line, "summary": result.group("summary"),
        "frames": result.group("frames"),
    }
    _rig.save_json("perf", payload)


_rig.run(main)