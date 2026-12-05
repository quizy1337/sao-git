# ВРЕМЕННЫЙ сценарий: контрольные кадры эффекта крупными кристаллами.
# После проверки удаляется; боевой сценарий — inventory_absorb.py.

import re

import api
import _rig

log = api.log


def main():
    api.head(0, 0, 160, 0, 0, 0)
    api.wait(0.4)
    api.exec_command("SaoCombat.Equip R")
    api.wait_for(r"\[SaoCombat\.Equip\] hand=Right grabbed=1", 3.0)

    api.exec_command("SaoMenuOpen")
    api.wait(0.5)

    # Крупнее и дольше боевых значений, чтобы кадр вообще успел поймать эффект.
    api.exec_command("Sao.Inventory.FxDuration 3")
    api.exec_command("Sao.Inventory.FxShardSize 2.5")
    api.exec_command("SaoInventorySelfTest")

    # Ранний кадр: частицы ещё лежат на поверхности предмета.
    api.wait(0.15)
    api.shot("inventory_absorb_surface")
    # Средний кадр: уже летят к панели.
    api.wait(0.5)
    api.shot("inventory_absorb_mid")

    block_lines = _rig.read_lines(r"(SaoInventory\.SelfTest|SaoInventory\] absorb)", 6.0, silent=0.6)
    block = " ".join(line for line, _ in block_lines)
    api.check("SelfTest PASS", "RESULT PASS" in block, block)
    api.check("absorb-строка есть", "absorb:" in block, block)


if __name__ == "__main__":
    _rig.run(main)