"""Componente ESPHome dell'EMS (vedi docs/it/ESPHOME.md).

Le entità per Home Assistant sono definite in YAML (template); qui si collegano al componente,
che le legge (parametri, prese) o ci pubblica le misure e lo stato.
"""

import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import (
    binary_sensor,
    number,
    select,
    sensor,
    switch,
    text,
    text_sensor,
    uart,
)
from esphome.const import CONF_ID

CODEOWNERS = ["@CorridoioLungo"]
DEPENDENCIES = ["uart"]
AUTO_LOAD = ["sensor", "text_sensor", "binary_sensor", "switch", "select", "number", "text"]
MULTI_CONF = False

ems_ns = cg.esphome_ns.namespace("ems")
EmsComponent = ems_ns.class_("EmsComponent", cg.Component, uart.UARTDevice)

LOAD_COUNT = 6

# Stesso ordine degli enum in ems.h
SENSORS = [
    "grid_power", "pv_power", "house_power", "surplus", "voltage", "grid_current", "pv_current",
    "frequency", "grid_import", "grid_export", "pv_energy", "modbus_errors",
]
TEXTS = ["status", "last_event", "grid_model", "pv_model"]
BINARIES = ["shedding", "measure_problem", "battery_priority"]
PARAMS = [
    "margin_w", "on_delay_s", "off_import_w", "off_delay_s", "min_on_s", "min_off_s", "shed_w",
    "idle_retry_s", "probe_min_w", "battery_soc_on", "battery_soc_hyst",
]
INPUTS = ["battery_soc", "battery_power"]
SWITCHES = ["invert_grid", "invert_pv"]

LOAD_FIELDS = {
    "relay": switch.Switch,
    "mode": select.Select,
    "used": switch.Switch,
    "priority": number.Number,
    "name": text.Text,
    "power": sensor.Sensor,
    "wait": sensor.Sensor,
    "state": text_sensor.TextSensor,
    "on": binary_sensor.BinarySensor,
}

LOAD_SCHEMA = cv.Schema(
    {cv.Required("relay"): cv.use_id(switch.Switch)}
    | {cv.Optional(k): cv.use_id(t) for k, t in LOAD_FIELDS.items() if k != "relay"}
)


def _ids(keys, cls):
    return {cv.Optional(k): cv.use_id(cls) for k in keys}


CONFIG_SCHEMA = (
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(EmsComponent),
            cv.Optional("grid_address", default=1): cv.int_range(min=1, max=247),
            cv.Optional("pv_address", default=2): cv.int_range(min=1, max=247),
            cv.Optional("english", default=False): cv.boolean,
            cv.Optional("sensors", default={}): cv.Schema(_ids(SENSORS, sensor.Sensor)),
            cv.Optional("text_sensors", default={}): cv.Schema(_ids(TEXTS, text_sensor.TextSensor)),
            cv.Optional("binary_sensors", default={}): cv.Schema(_ids(BINARIES, binary_sensor.BinarySensor)),
            cv.Optional("parameters", default={}): cv.Schema(_ids(PARAMS, number.Number)),
            cv.Optional("battery", default={}): cv.Schema(_ids(INPUTS, sensor.Sensor)),
            cv.Optional("switches", default={}): cv.Schema(_ids(SWITCHES, switch.Switch)),
            cv.Required("loads"): cv.All(cv.ensure_list(LOAD_SCHEMA), cv.Length(min=1, max=LOAD_COUNT)),
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
    .extend(uart.UART_DEVICE_SCHEMA)
)

FINAL_VALIDATE_SCHEMA = uart.final_validate_device_schema("ems", baud_rate=2400, require_rx=True, require_tx=True)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await uart.register_uart_device(var, config)
    cg.add(var.set_addresses(config["grid_address"], config["pv_address"]))
    cg.add(var.set_english(config["english"]))
    if config["english"]:
        cg.add_build_flag("-DCONFIG_EMS_LANG_EN=1")   # testi del display (lang.h, come il firmware ESP-IDF)

    for group, keys, setter in (
        ("sensors", SENSORS, "set_sensor"),
        ("text_sensors", TEXTS, "set_text"),
        ("binary_sensors", BINARIES, "set_binary"),
        ("parameters", PARAMS, "set_param"),
        ("battery", INPUTS, "set_input"),
        ("switches", SWITCHES, "set_switch"),
    ):
        for i, key in enumerate(keys):
            if key in config[group]:
                obj = await cg.get_variable(config[group][key])
                cg.add(getattr(var, setter)(i, obj))

    for i, load in enumerate(config["loads"]):
        for key in LOAD_FIELDS:
            if key in load:
                obj = await cg.get_variable(load[key])
                cg.add(getattr(var, f"set_load_{key}")(i, obj))
