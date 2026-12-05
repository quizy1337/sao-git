# Короткий замер производительности: 15 секунд в стартовой зоне.
import api

api.head(0, 0, 160)
api.wait(1.0)
api.exec_command("SaoPerf.Start quick_tour")
api.wait(15.0)
api.exec_command("SaoPerf.Stop")
line = api.wait_for("SAOPERF_RESULT", 40.0)
api.log("perf: %s" % (line or "нет SAOPERF_RESULT"))
api.exec_command("SaoPerf.Status")
api.wait(1.0)
api.finish()