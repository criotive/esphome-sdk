"""What a device must keep, checked on the final merged configuration.

A package list, `!remove`, a substitution or a mapping that replaces a list can all take a part of the
SDK away without an error. Here it does not matter how it happened.
"""

from collections.abc import Iterator
from typing import Any

import esphome.config_validation as cv
import esphome.final_validate as fv
from esphome.pins import PIN_SCHEMA_REGISTRY

_WATCHDOG_MS = 60_000
# Above the 300s rollback watchdog in modules/ota.yaml.
_BOOT_IS_GOOD_MS = 330_000

# Blocks the SDK writes whole, with the only options they may carry. An option a later ESPHome adds is
# refused until it is listed here.
_OWNED_BLOCKS = {
    "captive_portal": {"id", "web_server_base_id", "compression"},
    "setup_wifi": {"id", "network_sensor", "networks_version_sensor", "change_sensor", "bluetooth_sensor"},
    "improv_serial": {"id"},
    "dashboard_auth": {"id", "web_server_id"},
    "local_password": {"id", "generation_sensor"},
}
# What the Wi-Fi setup over Bluetooth is made of, and what is refused on its own.
_BLUETOOTH_BLOCKS = {"setup_bluetooth", "esp32_ble", "esp32_ble_server", "ble_device_base", "improv_ble"}
_SETUP_NETWORK_OPTIONS = {"id", "ssid", "ap_timeout", "ap_mode"}

# The other blocks that ESPHome lets move in the boot order.
_ORDERED_BLOCKS = ("ciotcfg", "safe_mode", "web_server")

# These win over the matching `esp32:` options.
_SDKCONFIG = ("CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE", "CONFIG_ESP_TASK_WDT")


def _ms(value: Any) -> int:
    return value.total_milliseconds if value is not None else 0


def _automation_ids(automations: Any) -> set[str]:
    return {str(item["automation_id"]) for item in automations or [] if "automation_id" in item}


def _updates(full: Any) -> Iterator[str]:
    esp32 = full["esp32"]
    if not esp32["framework"]["advanced"].get("enable_ota_rollback"):
        yield "the rollback of a bad update is off: remove `ota_rollback` and `enable_ota_rollback`"
    if _ms(esp32.get("watchdog_timeout")) < _WATCHDOG_MS:
        yield "`esp32: watchdog_timeout` is below 60s"
    for option in esp32["framework"].get("sdkconfig_options") or {}:
        if option.startswith(_SDKCONFIG):
            yield f"`sdkconfig_options` sets {option}"

    safe_mode = full.get("safe_mode") or {}
    if not safe_mode or safe_mode.get("disabled"):
        yield "`safe_mode` is off"
    elif _ms(safe_mode["boot_is_good_after"]) < _BOOT_IS_GOOD_MS or safe_mode.get("boot_is_good_on_shutdown"):
        yield "`safe_mode` confirms an update before it reached the server: remove its `boot_is_good_*` options"
    if "sdk_boot_loop_fallback" not in _automation_ids(safe_mode.get("on_safe_mode")):
        yield "the return to the previous firmware after a boot loop is gone: write `on_safe_mode` as a list"
    if "sdk_boot_rollback" not in _automation_ids(full.get("sdk_boot")):
        yield "the rollback started at boot is gone: remove `sdk_boot`"

    http = full.get("http_request") or {}
    if not http.get("verify_ssl"):
        yield "`http_request: verify_ssl` is off, so an update could come from any server"
    if http.get("watchdog_timeout") is not None and _ms(http["watchdog_timeout"]) < _WATCHDOG_MS:
        yield "`http_request: watchdog_timeout` is below 60s"
    updates = full.get("ota") or []
    if not any(item.get("platform") == "http_request" for item in updates):
        yield "`ota: platform: http_request`, which installs the platform's updates, is gone"
    if any(item.get("platform") == "esphome" and not item.get("password") for item in updates):
        yield "`ota: platform: esphome` has no password: set the substitution `ota_password`"


def _server(full: Any) -> Iterator[str]:
    mqtt = full["mqtt"]
    if mqtt["broker"] != "0.0.0.0" or mqtt.get("username") or mqtt.get("password") or mqtt.get("client_id"):
        yield "`mqtt` has a broker, username, password or client id: they come from the device's own record"
    if not mqtt["enable_on_boot"]:
        yield "`mqtt: enable_on_boot` is off"
    if mqtt["discovery"] is not True:
        yield "`mqtt: discovery` is off: remove the substitution `mqtt_discovery`"
    command = [item for item in mqtt.get("on_json_message") or [] if item["topic"] == "command"]
    if "sdk_mqtt_command" not in _automation_ids(command):
        yield "the platform's commands are not received: write `on_json_message` as a list and remove `mqtt_system_command_topic`"
    if "sdk_mqtt_confirm" not in _automation_ids(mqtt.get("on_connect")):
        yield "an update is never confirmed: write `mqtt: on_connect` as a list"


def _network(full: Any) -> Iterator[str]:
    for block in ("wifi", "mqtt", "api"):
        if block in full and _ms(full[block].get("reboot_timeout")):
            yield f"`{block}: reboot_timeout` is not 0s, so the device restarts without internet"

    wifi = full.get("wifi") or {}
    if not wifi.get("enable_on_boot"):
        yield "`wifi: enable_on_boot` is off"
    setup = wifi.get("ap") or {}
    if (
        set(setup) - _SETUP_NETWORK_OPTIONS
        or setup.get("ssid") != "criotive setup"
        or _ms(setup.get("ap_timeout")) != 30_000
        or str(setup.get("ap_mode", "fallback")).lower() != "fallback"
    ):
        yield "`wifi: ap` was changed: remove it, the SDK sets the setup Wi-Fi's name and password"

    for block, options in _OWNED_BLOCKS.items():
        if block not in full:
            yield f"`{block}` is gone"
        elif extra := sorted(map(str, set(full[block] or {}) - options)):
            yield f"`{block}` sets {', '.join(extra)}: remove it"
    for block, key, name in (
        ("setup_wifi", "network_sensor", "System Setup Network"),
        ("setup_wifi", "networks_version_sensor", "System WiFi Networks Version"),
        ("setup_wifi", "change_sensor", "System WiFi Switch Result"),
        ("setup_wifi", "bluetooth_sensor", "System Bluetooth Setup"),
        ("local_password", "generation_sensor", "System Dashboard Password Generation"),
    ):
        sensor = (full.get(block) or {}).get(key) or {}
        if sensor.get("name") != name or sensor.get("internal"):
            yield f"`{block}: {key}` was changed: the platform reads it as {name}"

    if (full.get("web_server") or {}).get("port") != 80:
        yield "`web_server` is gone or not on port 80"
    for block in _ORDERED_BLOCKS:
        if "setup_priority" in (full.get(block) or {}):
            yield f"`{block}: setup_priority` is set"


def _bluetooth(full: Any) -> Iterator[str]:
    if "improv_ble" in full:
        yield (
            "`improv_ble` (or `esp32_improv`, its old name) takes a Wi-Fi from anyone in range: "
            'remove it and set the substitution `bluetooth_setup: "true"`'
        )
    if "setup_bluetooth" not in full:
        return

    if full["esp32"]["variant"] == "ESP32S2":
        yield "the ESP32-S2 has no Bluetooth: remove the substitution `bluetooth_setup`"
    for block in sorted(map(str, full)):
        if ("ble" in block.split("_") or "bluetooth" in block) and block not in _BLUETOOTH_BLOCKS:
            yield f"`{block}` uses the Bluetooth that takes the Wi-Fi: remove it, or the substitution `bluetooth_setup`"
    # ESPHome always adds one, with the device's information.
    if len((full.get("esp32_ble_server") or {}).get("services") or []) > 1:
        yield "`esp32_ble_server` has services of its own: remove them, or the substitution `bluetooth_setup`"
    ble = full.get("esp32_ble") or {}
    if ble.get("enable_on_boot"):
        yield "`esp32_ble: enable_on_boot` is on: the SDK turns Bluetooth on when there is no Wi-Fi"
    if ble.get("max_connections") != 1:
        yield "`esp32_ble: max_connections` is not 1"


def _console(full: Any) -> Iterator[str]:
    if str(full["logger"].get("hardware_uart", "UART0")) in ("UART1", "UART2"):
        yield "`logger: hardware_uart` moves the Wi-Fi setup over USB to other pins"
    if full["esp32"]["variant"] != "ESP32":
        return
    for sensor in full.get("binary_sensor") or []:
        pin = sensor.get("pin")
        # An expander's pin carries the expander's key, and its channel 1 is not GPIO1.
        if isinstance(pin, dict) and pin.get("number") == 1 and not any(key in PIN_SCHEMA_REGISTRY for key in pin):
            yield "a button holds GPIO1, the USB console's pin: on hds_v1_1 remove `hds_v1_1_sw1_enabled`"


def require_mandatory(config: dict[str, Any]) -> dict[str, Any]:
    """Refuse a configuration without something every device must have, listing every problem."""
    full = fv.full_config.get()
    problems = [*_updates(full), *_server(full), *_network(full), *_bluetooth(full), *_console(full)]
    if problems:
        raise cv.Invalid(
            "This configuration is missing what every criotive device must have. Import "
            "modules/required.yaml and do not change what it sets:\n"
            + "\n".join(f"  - {problem}" for problem in problems)
        )
    return config
