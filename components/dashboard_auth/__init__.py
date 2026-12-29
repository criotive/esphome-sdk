"""Password-protect the web_server dashboard with the device's `local_password`.

Fail-closed: without a password the dashboard answers a "no password yet" page, never the
dashboard. ESPHome's own check passes every request while no credentials are set, which is why the
gate lives here. While the captive portal is active, the dashboard's requests go to the portal.
"""

from typing import Any

import esphome.codegen as cg
from esphome.components import web_server
import esphome.config_validation as cv
from esphome.const import CONF_ID, CONF_WEB_SERVER_ID

CODEOWNERS = ["Arthur Komatsu"]
DEPENDENCIES = ["esp32", "web_server", "local_password"]

dashboard_auth_ns = cg.esphome_ns.namespace("dashboard_auth")
DashboardAuth = dashboard_auth_ns.class_("DashboardAuth", cg.Component)

# No COMPONENT_SCHEMA: an overridden setup_priority could register the dashboard's handler first.
CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(DashboardAuth),
        cv.GenerateID(CONF_WEB_SERVER_ID): cv.use_id(web_server.WebServer),
    },
)


async def to_code(config: dict[str, Any]) -> None:
    """Register the gate and switch on ESPHome's digest auth, whose credentials it sets at runtime."""
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_web_server(await cg.get_variable(config[CONF_WEB_SERVER_ID])))
    cg.add_define("USE_WEBSERVER_AUTH")
    cg.add_define("USE_WEBSERVER_AUTH_DIGEST")
