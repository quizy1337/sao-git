# Проверка: авто-экспозиция съедает филл/грейд? Снимаем старт с выключенной адаптацией.
import api

api.head(0, 0, 160, 0, 0, 0)
api.wait(1.0)
api.shot("exp_01_auto")

api.exec_command("r.DefaultFeature.AutoExposure 0")
api.wait(0.8)
api.shot("exp_02_noauto")

api.exec_command("r.EyeAdaptationQuality 0")
api.wait(0.8)
api.shot("exp_03_noeye")

api.exec_command("r.DefaultFeature.AutoExposure 1")
api.wait(0.5)
api.finish()