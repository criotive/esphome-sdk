"""Password-protect the web_server dashboard with credentials that arrive at runtime.

The password is not compiled in: it comes from the `ciotcfg` record written at flash time, or from a
`dashboard_password` system command pushed over MQTT, which is kept in NVS and wins over the record
only while that record is unchanged (its CRC matches). A fleet sharing one image therefore shares no
password, and a board re-flashed for another organization never keeps the previous one.

Fail-closed: without a password the dashboard answers a "no password yet" page, never the
dashboard. ESPHome's own check passes every request while no credentials are set, which is why the
gate lives here. While the captive portal is active, the dashboard's requests go to the portal.
"""

from typing import Any

import esphome.codegen as cg
from esphome.components import sensor, web_server
import esphome.config_validation as cv
from esphome.const import CONF_ID, CONF_WEB_SERVER_ID

CODEOWNERS = ["Arthur Komatsu"]
DEPENDENCIES = ["esp32", "web_server"]
AUTO_LOAD = ["sensor"]

CONF_GENERATION_SENSOR = "generation_sensor"

dashboard_auth_ns = cg.esphome_ns.namespace("dashboard_auth")
DashboardAuth = dashboard_auth_ns.class_("DashboardAuth", cg.Component)

# No COMPONENT_SCHEMA: an overridden setup_priority could register the dashboard's handler first.
CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(DashboardAuth),
        cv.GenerateID(CONF_WEB_SERVER_ID): cv.use_id(web_server.WebServer),
        cv.Optional(CONF_GENERATION_SENSOR): sensor.sensor_schema(accuracy_decimals=0),
    },
)


async def to_code(config: dict[str, Any]) -> None:
    """Register the gate and switch on ESPHome's digest auth, whose credentials it sets at runtime."""
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_web_server(await cg.get_variable(config[CONF_WEB_SERVER_ID])))
    if generation := config.get(CONF_GENERATION_SENSOR):
        cg.add(var.set_generation_sensor(await sensor.new_sensor(generation)))
    cg.add_define("USE_DASHBOARD_AUTH")
    cg.add_define("USE_WEBSERVER_AUTH")
    cg.add_define("USE_WEBSERVER_AUTH_DIGEST")
