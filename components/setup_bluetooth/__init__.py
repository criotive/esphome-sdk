"""Wi-Fi setup over Bluetooth, for whoever knows the device's local password.

It speaks Improv, as the cable does, next to a service of its own where the password is proved without
travelling. ESPHome's own `improv_ble` is not used: it gives the permission to the device and not to the
phone that earned it, and forgets the known networks when a new one does not connect.
"""

from typing import Any

import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.const import CONF_ID

CODEOWNERS = ["Arthur Komatsu"]
DEPENDENCIES = ["esp32", "wifi", "local_password", "setup_wifi"]
AUTO_LOAD = ["esp32_ble_server", "hmac_sha256"]

setup_bluetooth_ns = cg.esphome_ns.namespace("setup_bluetooth")
SetupBluetooth = setup_bluetooth_ns.class_("SetupBluetooth", cg.Component)

# No COMPONENT_SCHEMA: before Wi-Fi's setup, every device would look like one without a network.
CONFIG_SCHEMA = cv.Schema({cv.GenerateID(): cv.declare_id(SetupBluetooth)})


# At the default priority, after safe_mode: a device in safe mode never turns Bluetooth on.
async def to_code(config: dict[str, Any]) -> None:
    """Register the component and tell `setup_wifi` that the firmware has it."""
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add_define("USE_SETUP_BLUETOOTH")
