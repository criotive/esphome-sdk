"""Serve the web_server dashboard only while MQTT is down, and never in place of the captive portal.

A connected device is driven from the platform, so its dashboard is closed: the HTTP listener is
stopped. When MQTT drops it starts again, which leaves a device that lost the platform reachable on
the LAN. While the fallback access point is up, every request the dashboard would claim goes to the
captive portal instead, because both share one HTTP server and the dashboard's handler cannot be
unregistered.
"""

from typing import Any

import esphome.codegen as cg
from esphome.components import web_server
import esphome.config_validation as cv
from esphome.const import CONF_ID, CONF_WEB_SERVER_ID

CODEOWNERS = ["Arthur Komatsu"]
DEPENDENCIES = ["esp32", "mqtt", "web_server"]

offline_web_server_ns = cg.esphome_ns.namespace("offline_web_server")
OfflineWebServer = offline_web_server_ns.class_("OfflineWebServer", cg.Component)

# No COMPONENT_SCHEMA: an overridden setup_priority could register the dashboard's handler first.
CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(OfflineWebServer),
        cv.GenerateID(CONF_WEB_SERVER_ID): cv.use_id(web_server.WebServer),
    },
)


async def to_code(config: dict[str, Any]) -> None:
    """Register the gate beside the web_server it guards."""
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_web_server(await cg.get_variable(config[CONF_WEB_SERVER_ID])))
