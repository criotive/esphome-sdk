"""The setup Wi-Fi's password and name, and the Wi-Fi network typed into its portal.

The setup network opens with the device's local password (`local_password`) and stays locked with a
random one while there is none: its portal accepts a firmware upload, so it is never open.

It also keeps every network the device knows: the platform's list, the ones typed at the device and the
ones compiled in. ESPHome alone keeps a single typed one, saves it before trying it, and drops all the
others for it. The platform can order a change of network, which goes back when it does not work.
"""

from typing import Any

import esphome.codegen as cg
from esphome.components import ota, sensor, text_sensor, wifi
import esphome.config_validation as cv
from esphome.const import CONF_ID
from esphome.core import CORE, CoroPriority, coroutine_with_priority

CODEOWNERS = ["Arthur Komatsu"]
DEPENDENCIES = ["esp32", "wifi", "captive_portal", "local_password"]
AUTO_LOAD = ["json", "sensor", "text_sensor"]

CONF_NETWORK_SENSOR = "network_sensor"
CONF_NETWORKS_VERSION_SENSOR = "networks_version_sensor"
CONF_CHANGE_SENSOR = "change_sensor"
CONF_BLUETOOTH_SENSOR = "bluetooth_sensor"

# MAX_SAVED_NETWORKS and MAX_TYPED_NETWORKS in networks.h, and the current one.
RUNTIME_NETWORKS = 31

setup_wifi_ns = cg.esphome_ns.namespace("setup_wifi")
SetupWifi = setup_wifi_ns.class_("SetupWifi", cg.Component)

# No COMPONENT_SCHEMA: an overridden setup_priority could start the network before it is locked.
CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(SetupWifi),
        cv.Optional(CONF_NETWORK_SENSOR): text_sensor.text_sensor_schema(),
        cv.Optional(CONF_NETWORKS_VERSION_SENSOR): sensor.sensor_schema(accuracy_decimals=0),
        cv.Optional(CONF_CHANGE_SENSOR): sensor.sensor_schema(accuracy_decimals=0),
        cv.Optional(CONF_BLUETOOTH_SENSOR): sensor.sensor_schema(accuracy_decimals=0),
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
    cg.add_define("USE_SETUP_WIFI")
    ota.request_ota_state_listeners()
    CORE.add_job(_sensors_to_code, var, config)


# Its own job, after safe_mode: an entity's MQTT side crashes in safe mode, where MQTT does not exist.
@coroutine_with_priority(CoroPriority.COMPONENT)
async def _sensors_to_code(var: cg.MockObj, config: dict[str, Any]) -> None:
    if network := config.get(CONF_NETWORK_SENSOR):
        cg.add(var.set_network_sensor(await text_sensor.new_text_sensor(network)))
    for key in (CONF_NETWORKS_VERSION_SENSOR, CONF_CHANGE_SENSOR, CONF_BLUETOOTH_SENSOR):
        if item := config.get(key):
            cg.add(getattr(var, f"set_{key}")(await sensor.new_sensor(item)))
