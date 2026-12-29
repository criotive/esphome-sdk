"""The setup Wi-Fi's password and name, and the Wi-Fi network typed into its portal.

The setup network opens with the device's local password (`local_password`) and stays locked with a
random one while there is none: its portal accepts a firmware upload, so it is never open.

It also keeps every network the device knows: the ones typed at it and the ones compiled in. ESPHome
alone keeps a single typed one, saves it before trying it, and drops all the others for it.
"""

from typing import Any

import esphome.codegen as cg
from esphome.components import text_sensor, wifi
import esphome.config_validation as cv
from esphome.const import CONF_ID
from esphome.core import CORE, CoroPriority, coroutine_with_priority

CODEOWNERS = ["Arthur Komatsu"]
DEPENDENCIES = ["esp32", "wifi", "captive_portal", "local_password"]
AUTO_LOAD = ["text_sensor"]

CONF_NETWORK_SENSOR = "network_sensor"

# MAX_TYPED_NETWORKS in setup_wifi.h, and the current one.
RUNTIME_NETWORKS = 11

setup_wifi_ns = cg.esphome_ns.namespace("setup_wifi")
SetupWifi = setup_wifi_ns.class_("SetupWifi", cg.Component)

# No COMPONENT_SCHEMA: an overridden setup_priority could start the network before it is locked.
CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(SetupWifi),
        cv.Optional(CONF_NETWORK_SENSOR): text_sensor.text_sensor_schema(),
    },
)


# After `wifi` and before `safe_mode`: a device in safe mode runs only what comes before safe_mode,
# and there the setup network would otherwise come up open.
@coroutine_with_priority(CoroPriority.NETWORK_SERVICES)
async def to_code(config: dict[str, Any]) -> None:
    """Lock the setup network first thing at boot, then register the component that opens it."""
    var = cg.new_Pvariable(config[CONF_ID])
    cg.add(var.lock())
    await cg.register_component(var, config)
    # With one network in the YAML, the scan would look only for its name.
    cg.add_define("USE_WIFI_MULTI_SSID")
    # From ESPHome 2026.12 the list has a fixed size.
    if request := getattr(wifi, "request_wifi_network_slots", None):
        request(RUNTIME_NETWORKS)
    if network := config.get(CONF_NETWORK_SENSOR):
        CORE.add_job(_network_sensor_to_code, var, network)


# Its own job, after safe_mode: an entity's MQTT side crashes in safe mode, where MQTT does not exist.
@coroutine_with_priority(CoroPriority.COMPONENT)
async def _network_sensor_to_code(var: cg.MockObj, config: dict[str, Any]) -> None:
    cg.add(var.set_network_sensor(await text_sensor.new_text_sensor(config)))
