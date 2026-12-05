# Screenshot for the HISM/merge A/B. Run via run_script.ps1 -Map <level>.
import api

api.wait(1.0)
api.exec_command("SaoPerf.Status")
api.shot("hism_shot")
api.finish()