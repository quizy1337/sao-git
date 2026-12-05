# Инвентарь: предмет у открытого меню исчезает, попадает в данные и возвращается.
#
# Что доказывает:
#   * предмет, отпущенный у панели, принят бекендом (SelfTest RESULT PASS),
#     скрыт, помечен «в инвентаре», а Niagara-эффект поймал геометрию (particles>0);
#   * данные инвентаря доступны подменю (SaoInventory.Status items=1 type=Weapon);
#   * возврат снимает предмет с парковки (Retrieve ok=1, items=0).
#
# Запуск:
#   .\run_script.ps1 -Script scenarios\inventory_absorb.py -TimeoutSec 300

import re

import api
import _rig

log = api.log


def main():
    log("inventory: укладка у меню, эффект по геометрии, возврат")

    api.head(0, 0, 160, 0, 0, 0)
    api.wait(0.5)

    api.exec_command("SaoCombat.Equip R")
    equip = api.wait_for(r"\[SaoCombat\.Equip\] hand=Right grabbed=1", 3.0)
    api.check("меч в правой руке", equip is not None, equip or "нет строки SaoCombat.Equip")

    api.exec_command("SaoMenuOpen")
    api.wait(0.6)

    api.exec_command("SaoInventorySelfTest")
    # SelfTest и строка эффекта приходят ПОДРЯД: wait_for съел бы absorb как «хвост»
    # строки SelfTest, поэтому читаем весь блок одним read_lines.
    block_lines = _rig.read_lines(r"(SaoInventory\.SelfTest|SaoInventory\] absorb)", 6.0, silent=0.6)
    block = " ".join(line for line, _ in block_lines)
    api.check("укладка у меню прошла (SelfTest PASS)", "RESULT PASS" in block, block)
    api.check("Niagara-эффект создан по геометрии предмета", "absorb:" in block and "emitters=" in block,
              block or "нет строк SelfTest/absorb")
    api.wait(0.05)
    api.shot("inventory_absorb_0")
    api.wait(0.30)
    api.shot("inventory_absorb_1")
    api.wait(0.40)
    api.shot("inventory_absorb_2")

    api.exec_command("SaoInventoryStatus")
    # Статус печатается ДВУМЯ строками: сводка items=N last=R и по строке на предмет.
    # wait_for вернул бы только первую, поэтому собираем весь блок.
    status_lines = _rig.read_lines(r"SaoInventory\.Status\]", 2.0, silent=0.35)
    status = " ".join(line for line, _ in status_lines)
    items = re.search(r"items=(\d+)", status)
    api.check("в инвентаре ровно один предмет", items is not None and int(items.group(1)) == 1,
              status or "нет SaoInventory.Status")
    api.check("тип предмета сохранён (Weapon)", "type=Weapon" in status, status)

    api.exec_command("SaoInventoryRetrieve")
    retrieved = api.wait_for(r"SaoInventory\.Retrieve\] ok=1", 3.0)
    api.check("предмет возвращён из инвентаря", retrieved is not None,
              retrieved or "нет SaoInventory.Retrieve ok=1")

    api.exec_command("SaoInventoryStatus")
    after_lines = _rig.read_lines(r"SaoInventory\.Status\]", 2.0, silent=0.35)
    after = " ".join(line for line, _ in after_lines)
    api.check("инвентарь снова пуст", "items=0" in after, after or "нет items=0")


if __name__ == "__main__":
    _rig.run(main)