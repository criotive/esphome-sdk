"""The device's local access password, used by its dashboard and its setup Wi-Fi.

It is never compiled in: it comes from the `ciotcfg` record written at flash time, or from a
`dashboard_password` system command pushed over MQTT, which is kept in NVS and wins over the record
only while that record is unchanged (its CRC matches). A fleet sharing one image therefore shares no
password, and a board re-flashed for another organization never keeps the previous one.
"""

from typing import Any

import esphome.codegen as cg
from esphome.components import sensor
import esphome.config_validation as cv
from esphome.const import CONF_ID

CODEOWNERS = ["Arthur Komatsu"]
DEPENDENCIES = ["esp32"]
AUTO_LOAD = ["sensor"]

CONF_GENERATION_SENSOR = "generation_sensor"

local_password_ns = cg.esphome_ns.namespace("local_password")
LocalPassword = local_password_ns.class_("LocalPassword", cg.Component)

# No COMPONENT_SCHEMA: its users read the password in setup(), so it must stay ahead of them.
CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(LocalPassword),
        cv.Optional(CONF_GENERATION_SENSOR): sensor.sensor_schema(accuracy_decimals=0),
    },
)


async def to_code(config: dict[str, Any]) -> None:
    """Register the component and the sensor that reports which password is in use."""
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    if generation := config.get(CONF_GENERATION_SENSOR):
        cg.add(var.set_generation_sensor(await sensor.new_sensor(generation)))
    cg.add_define("USE_LOCAL_PASSWORD")
