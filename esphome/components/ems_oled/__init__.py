"""Display OLED dell'EMS per la versione ESPHome (vedi docs/it/ESPHOME.md).

Disegna con lo stesso codice del firmware ESP-IDF: ui_pages.c, boot_anim.c e power_log.c sono
copie identiche di firmware/main (tools/esphome_sync.py), compilate con EMS_DRAW_ONLY.
"""

import logging
from pathlib import Path

import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import i2c
from esphome.const import CONF_ID

from ..ems import EmsComponent

_LOGGER = logging.getLogger(__name__)

CODEOWNERS = ["@CorridoioLungo"]
DEPENDENCIES = ["i2c", "ems", "wifi"]

ems_oled_ns = cg.esphome_ns.namespace("ems_oled")
EmsOled = ems_oled_ns.class_("EmsOled", cg.Component, i2c.I2CDevice)

SHARED = ["ui_pages.c", "ui_pages.h", "boot_anim.c", "boot_anim.h", "power_log.c", "power_log.h", "lang.h"]

CONFIG_SCHEMA = (
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(EmsOled),
            cv.GenerateID("ems_id"): cv.use_id(EmsComponent),
            # rete di emergenza: mostrata sul display durante la configurazione del WiFi
            cv.Optional("ap_ssid", default=""): cv.string,
            cv.Optional("ap_password", default=""): cv.string,
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
    .extend(i2c.i2c_device_schema(0x3C))
)


def _check_copies():
    """Avvisa se le copie non sono più uguali a firmware/main (solo dentro il repository)."""
    here = Path(__file__).resolve().parent
    src = here.parents[2] / "firmware" / "main"
    if not src.is_dir():
        return
    differ = [f for f in SHARED if (src / f).is_file() and (src / f).read_bytes() != (here / f).read_bytes()]
    if differ:
        _LOGGER.warning("ems_oled: %s diversi da firmware/main, esegui python tools/esphome_sync.py", ", ".join(differ))


async def to_code(config):
    _check_copies()
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await i2c.register_i2c_device(var, config)
    cg.add(var.set_ems(await cg.get_variable(config["ems_id"])))
    cg.add(var.set_ap(config["ap_ssid"], config["ap_password"]))
    cg.add_build_flag("-DEMS_DRAW_ONLY")
