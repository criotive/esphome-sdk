# criotive ESPHome SDK

Shared ESPHome configuration for criotive firmware, consumed through ESPHome's native
[`packages:`](https://esphome.io/components/packages.html) mechanism. The firmware-generation path
and the build service assemble a device's `main.yaml` by importing modules from this repository at a
pinned tag. No custom import machinery: ESPHome resolves, caches and merges the remote packages
itself.

## Start here — the recommended `main.yaml`

This is the bundle the criotive platform recommends for a board it flashes over USB and updates over
the air. It needs **one substitution, `device_name`** — the platform's build injects
`firmware_version`, and `sdk_ref` is passed through `vars:`.

```yaml
substitutions:
  device_name: greenhouse   # lower-case letters, digits and hyphens, at most 24; the MAC is appended

esp32:
  board: esp32-s3-devkitc-1   # or esp32dev, esp32-c3-devkitm-1, ...
  framework:
    type: esp-idf

packages:
  criotive:
    url: https://github.com/criotive/esphome-sdk
    ref: v0.9.0
    files:
      - path: modules/required.yaml
        vars: {sdk_ref: v0.9.0}

# The device's own entities. Each publishes under the ESPHome object_id of its name:
# "Chip Temp" -> sensor/chip_temp (see "What each module publishes").
sensor:
  - platform: internal_temperature
    name: "Chip Temp"
    update_interval: 30s
```

What that gives the device, with nothing else to supply:

- **Two ways to set the Wi-Fi, and no credential compiled in.** Improv over the USB cable, right after
  the flashing tool writes the image, on the console ESPHome picks for the variant. And a setup Wi-Fi
  with a captive portal, up after 30 s without a network, that opens with the device's local password.
  `bluetooth_setup: "true"` adds a third, Bluetooth, behind the same password.
- **MQTT identity from the `ciotcfg` partition**, written by the flashing tool: broker, credentials,
  client id, topic prefix and CA. One image serves the whole fleet.
- **Over-the-air updates through the platform's MQTT `ota` command**, and the way back: an update that
  does not reach the server within 5 minutes, or that keeps restarting, returns to the previous
  firmware. No OTA port is open on the LAN, and no OTA password exists to leak.
- **A dashboard on port 80** behind the same local password, remote restart and factory reset, and
  device info.
- **It runs without internet**: nothing restarts it because Wi-Fi or MQTT is down.
- `ref` and `vars.sdk_ref` must be the **same tag** — a tag, never a branch (ESPHome caches a
  branch clone for a day, so `main` is not "latest").

**None of it can be taken away.** The `ciotcfg` component checks the final merged configuration, so a
`!remove`, a substitution, or a mapping that replaces one of the SDK's lists is refused by `esphome
config` with every problem named. Write `on_connect`, `on_json_message` and `on_safe_mode` as **lists**
to add to the SDK's own. `components/ciotcfg/mandatory.py` is the exact list and `tests/mandatory/`
has one refused example of each.

Add a module only for a capability the device needs, such as `serial_api.yaml`. See [Modules](#modules) and
[What each module publishes](#what-each-module-publishes).

## This repository is public — nothing secret may ever be committed

This repository is **public from creation**. No credential is involved anywhere in the
fetch path, and no authentication is ever added — a private repo would force every clone to
authenticate, and a token in a generated `main.yaml` would be a token shown to the customer.

**Every credential reaches a device as a substitution, never as a value in a config in this
repository.** A value pushed to a public repo is permanent and is *not* revoked by deletion. No
substitution that carries a credential has a default: a missing required credential fails
validation loudly rather than shipping a public default password to every device that forgot to
override it.

## Supported scope: ESP32 only

The public SDK covers **xtensa-esp32** only. riscv32 (`mr60bha2dev`) and ESP8266
(`r`, `esp12`, `nodemcu32`) are out of scope and are never compile-tested here —
`ota.yaml`'s `http_request` OTA, `preferences` and parts of `wifi.yaml` genuinely differ on ESP8266.
Anyone using the SDK on an ESP8266 is off the supported path. ESP8266 can be added later if
customers ask.

Supported hardware:

| Hardware module | Board | Variant | Framework |
|---|---|---|---|
| `hds_v1_0` | `pico32` | `esp32` | `${framework_variant}` (default esp-idf) |
| `hds_v1_1` | `esp32dev` | `esp32` | `${framework_variant}` (default esp-idf) |

Each board's esp32 framework is the `framework_variant` substitution, which must stay **esp-idf**:
the SDK refuses an Arduino build (see "Hardware modules" below). Board and variant stay concrete.

## Substitution contract

`core.yaml` is the one documented place answering *"what must every firmware supply?"*. Every
parameter arrives as a YAML `substitutions:` value — **nothing is a C++ preprocessor define**, because
the build path injects no compiler flags. Substitution names are `lower_snake_case`.

**"Required" is scoped to the module that uses it.** Only `device_name`, `firmware_version` and
`sdk_ref` are required by `core.yaml` and therefore by every device.
`criotive_mqtt.yaml`, `ciotcfg.yaml`, `wifi.yaml`, `wifi_ap.yaml`, `ota.yaml`, `improv_serial.yaml` and
`deep_sleep.yaml` require nothing. A module must not make another module's inputs globally mandatory — that would defeat
opt-in composition. A device compiles only the modules it imports.

| Substitution | Required | Default | Notes |
|---|---|---|---|
| `device_name` | **yes** | — | ESPHome node name, at most 24 characters; ESPHome appends `-aabbcc` from the MAC. The MQTT topic prefix comes from `ciotcfg` |
| `firmware_version` | **yes** | — | published as a text sensor |
| `sdk_ref` | **yes** | — | must equal the package `ref`; CI-enforced |
| `wifi_ssid` | no | *(empty)* | *(`wifi.yaml`)* station slot 1 — see **Up to three WiFi networks** |
| `wifi_password` | no | *(empty)* | required once slot 1 has an SSID; **no usable default, ever** |
| `wifi_ssid_2` | no | *(empty)* | station slot 2 |
| `wifi_password_2` | no | *(empty)* | required once slot 2 has an SSID |
| `wifi_ssid_3` | no | *(empty)* | station slot 3 |
| `wifi_password_3` | no | *(empty)* | required once slot 3 has an SSID |
| `wifi_reboot_timeout` | no | `0s` _(safety)_ | *(`wifi.yaml`, `wifi_ap.yaml`)* — `0s` **disables** the WiFi reboot (offline survival) |
| `mqtt_reboot_timeout` | no | `0s` _(safety)_ | `0s` **disables** the MQTT reboot (offline survival) |
| `mqtt_discovery` | no | `true` _(convenience)_ | Home Assistant discovery |
| `bluetooth_setup` | no | `false` _(convenience)_ | *(`required.yaml`)* `true` also takes the Wi-Fi over Bluetooth, for about 340 KB of flash and 56 KB of memory — see **Wi-Fi setup over Bluetooth** |
| `deep_sleep_awake_duration` | no | `30s` _(convenience)_ | *(`deep_sleep.yaml`)* how long a wake stays up once the broker connects — see **Deep sleep** |
| `deep_sleep_sleep_duration` | no | `5min` _(convenience)_ | *(`deep_sleep.yaml`)* how long each sleep lasts |
| `deep_sleep_offline_awake_duration` | no | `120s` _(convenience)_ | *(`deep_sleep.yaml`)* how long a wake waits for the broker before sleeping anyway |
| `ota_password` | no | *(empty)* _(safety)_ | *(`ota.yaml`)* empty **removes** the native ESPHome OTA port; set it to open the port, password-protected — see **Updating over the air** |
| `ota_attempts` | no | `50` _(safety)_ | safe-mode boot attempts — larger recovery budget (ESPHome stock is `5`) |
| `ota_http_timeout` | no | `15s` _(convenience)_ | *(`ota.yaml`)* `http_request` timeout for the OTA download |
| `logger_level` | no | `NONE` _(safety)_ | the level a **connected** device logs at; logging is **off by default** — see below |
| `debug_logs_max_level` | no | `DEBUG` _(convenience)_ | the most verbose level a [debug logs window](#debug-logs-on-demand--the-mqtt-logs-command) can raise a running device to; `NONE` compiles logs out — see below |
| `logger_baud_rate` | no | `0` _(safety)_ | `0` **disables** the serial console (skips UART init); `improv_serial.yaml` turns `0` into `115200` — see below |
| `diagnostics_update_interval` | no | `60s` _(convenience)_ | *(`diagnostics.yaml`)* cadence for debug sensors a device attaches to the `debug` component — see below |
| `serial_api_tx_pin` | **yes** | — | *(`serial_api.yaml`)* UART TX pin for the serial API; **no default** — every room states it, see **Serial API** |
| `serial_api_rx_pin` | **yes** | — | *(`serial_api.yaml`)* UART RX pin for the serial API; **no default** — every room states it, see **Serial API** |

Defaults are tagged **_(safety)_** or **_(convenience)_**. A **safety** default encodes a deliberate
protective posture — offline survival (`*_reboot_timeout: 0s`), production-quiet logging
(`logger_level: NONE`, `logger_baud_rate: 0`), a larger recovery budget (`ota_attempts`) — and should
not be overridden without a specific reason; the same holds for the hardware-file safety defaults
(`framework_variant: esp-idf` and `ota_rollback: true`, which ship OTA rollback protection, and
`can_resistor_status: ALWAYS_ON`). A **convenience** default is just a sensible starting value
(`mqtt_discovery`, `ota_http_timeout`) that a device overrides freely.

The serial console's **port** is not a substitution: `core.yaml` leaves `logger: hardware_uart:`
unset, so ESPHome picks the variant's own console, and a device that needs another one writes
`logger: hardware_uart: <port>` in its own config — see **The serial console**.

**No credential has a default, and no credential is a substitution at all.** A default password in a
public repo is a default password in every device that forgets to override it — and a *supplied*
password is a password compiled into an image that can then serve only the one device it was
compiled for. Neither problem exists now: the broker, its port, the credentials, the client id, the
topic prefix, the trust anchor and the local password of the dashboard and the setup Wi-Fi all arrive
at runtime, from the `ciotcfg` partition or the broker. `ota_password`'s empty default is not a default
password: an empty value removes the port it would protect.

### Up to three WiFi networks — and the provisioning-only mode

`wifi.yaml` configures **up to three** candidate station networks, in three slots:
`wifi_ssid`/`wifi_password`, `wifi_ssid_2`/`wifi_password_2`, `wifi_ssid_3`/`wifi_password_3`. A slot
is used only when its SSID is non-empty, so a single-network device fills slot 1 and ignores the
rest, and filling slots 1 and 3 yields a two-entry list with no gap.

```yaml
substitutions:
  wifi_ssid: site-main
  wifi_password: main-network-password
  wifi_ssid_2: site-backup          # optional; omit the pair entirely to leave the slot unused
  wifi_password_2: backup-network-password
```

**Order is not priority.** ESPHome scans and connects to the best network it can see among those
configured, so the slots are alternatives rather than a fallback chain. Three is a product choice,
not a platform limit — ESPHome's own cap is `MAX_WIFI_NETWORKS = 127`.

**A slot is all-or-nothing.** Every slot is optional and defaults to empty, which is *not* a
credential default: an empty SSID is unusable, and no password is usable without its SSID. But a
password set against an **empty SSID** is a hard `esphome config` failure, via the same `1/0` guard
idiom used for required substitutions. That keeps the likely misconfiguration — a forgotten or
mistyped SSID name — loud. The case it cannot catch is a typo in *both* names of a pair, which
leaves the slot silently unused.

**Leaving every slot empty is supported**, and is how a device ships when WiFi is provisioned in the
field — through Improv or the captive portal — rather than baked into the firmware. It then needs at
least one provisioning route (`improv_serial.yaml` or `wifi_ap.yaml`); with none,
ESPHome refuses the config (`Please specify at least an SSID or an Access Point to create.`).

**No network replaces another.** On its own, ESPHome keeps one typed network, under a key tied to the
exact build when networks are compiled in, saves it before trying it, and drops all the others for it.
`setup_wifi`, which `wifi_ap.yaml` brings, keeps them all:

| Network | Kept | Tried |
|---|---|---|
| the current one: the last typed, or the last through which the device reached the platform | across restarts and updates, under ESPHome's own constant key, so an older firmware finds it after a rollback | first |
| the platform's list, up to 20 | across restarts and updates, until the device is flashed with another `ciotcfg` record | next |
| typed at the device: the last 10 that worked | across restarts and updates | next |
| compiled in, the slots above | in the image | last |

That order decides only among networks in range. Without a connection the device goes round all of
them for as long as it takes.

- A network just typed is tried alone for 30 seconds. If it does not connect, nothing changes: the
  device goes back to the others, also after a restart. An attempt under way at that moment may still
  finish; if it connects, the network works and is kept.
- A typed network enters the list only once the device has joined it. A new password for a name takes
  the place of the old one.
- A device that knows no other network keeps trying the typed one.
- Two passwords for one name take turns of 30 seconds, the current one first.
- A new list never disconnects a device. A network it drops, or gives another password, stays as the
  current one of the devices that use it until they reach the platform through another.
- A factory reset erases the typed ones and the pushed list. The compiled ones stay, and so does the
  list written with the last flash.

**The platform's list and its changes of network** come on the `command` topic:

```json
{"command":"wifi_networks","version":42,"networks":[{"ssid":"Main","password":"..."},{"ssid":"Open"}]}
{"command":"wifi_switch","operation":7,"version":42,"ssid":"Main"}
{"command":"wifi_switch","operation":8,"ssid":"Only here","password":"..."}
```

The `ciotcfg` record may carry the same list, as `wifiNetworks` and `wifiNetworksVersion`. A list is taken
whole or not at all: up to 20 different names of 1 to 32 bytes, each with a password of 8 to 63 bytes or
none.

`wifi_switch` takes a network of the list, when the device has that `version` of it, or with a `password`
(empty for an open one) a network for this device only. It is tried alone: 30 seconds to connect, and 60
more to reach the platform. If it does not work, the previous networks come back, also after a restart in
the middle. It is refused during a firmware update. `operation` only grows: a number that is not higher
than the last one is a repeated delivery, which is answered and not executed.

| Entity | Value |
|---|---|
| `system_wifi_networks_version` | the version of the list in use, `0` for none |
| `system_wifi_switch_result` | the last `operation` × 10 + its result: `1` worked, `2` did not connect, `3` connected but did not reach the platform, `4` refused. `0` before the first one |
| `system_bluetooth_setup` | `1` when the firmware takes a Wi-Fi network over Bluetooth, `0` when it does not |

### Improv — provisioning over the cable, and over Bluetooth

Three modules provision Wi-Fi on a device that has none. `modules/required.yaml` always loads two:
`modules/improv_serial.yaml` ([Improv](https://www.improv-wifi.com/) over the USB cable) and
`modules/wifi_ap.yaml` (a fallback access point with a captive portal). It loads the third,
`modules/improv_ble.yaml` (Improv over Bluetooth), when `bluetooth_setup` is `"true"`.

| | reaches the device | good for | grants whoever reaches it |
|---|---|---|---|
| `improv_serial` | the USB cable already attached | the flashing tool, the moment after it writes | Wi-Fi credentials |
| `improv_ble` | Bluetooth, from a web page, for who knows the local password | the field, no cable, and the phone stays on its own network | Wi-Fi credentials |
| `wifi_ap` | its own fallback AP, for who knows the local password | the field, no cable, from anything with Wi-Fi | Wi-Fi credentials **and a firmware upload** |

**The criotive platform's flashing tool provisions over `improv_serial`**, right after it writes the
image. The other two are for the months after, when the network changed and nobody has a cable.

**The setup Wi-Fi opens with the device's local password**, the one its dashboard uses: it arrives in
the `ciotcfg` record or in the `dashboard_password` command, and nothing is compiled in. ESPHome's
`captive_portal` auto-loads `ota.web_server` (ESPHome 2026.9.1, `captive_portal/__init__.py`), so the
portal also serves `/update`, and a replacement image can read the broker credentials in the
`ciotcfg` partition. An open network would hand that to anyone in radio range, so `setup_wifi` locks
it with a random password first thing at every boot, before `safe_mode`, and only then sets the real
one. A device with no password yet, or in safe mode, keeps it locked and is set up over the cable.
So does one whose password has 64 characters: the dashboard takes it, WPA2 stops at 63.
`scripts/check-setup-wifi-lock.sh` checks that order in the generated code.

A pushed password takes effect the next time the setup Wi-Fi comes up. After a factory reset the
device goes back to the password of its last flash, because a pushed one is kept in the storage the
reset erases.

**No password reaches the logs.** ESPHome prints the setup network's password at `CONFIG` when it
raises it, and the portal and Improv print the typed one. `debug_logs` caps those sources below that
at every level, in a debug logs window too.

Improv only offers provisioning while the device has no network it can join, so on a device whose
station slots are filled it is inert rather than broken.

**`improv_serial` opens the serial console itself.** Improv talks over the logger's port, and
`core.yaml` defaults `logger_baud_rate` to `"0"`, which never opens it. Since `0` is the one rate
Improv cannot work with, importing `improv_serial.yaml` turns `0` into `115200` and leaves any non-zero
rate a device chose alone. Import it **after** `core.yaml`: a later package's `logger:` overrides an
earlier one, so listed first it is overridden back to `0` — ESPHome then refuses the config
(`improv_serial requires the logger baud_rate to be not 0`), loudly.

**The port is the variant's own console.** `core.yaml` leaves `logger: hardware_uart:` to ESPHome's
default — the native **USB-Serial/JTAG** port on an ESP32-S3, C3, C6 or H2, **USB-CDC** on an S2,
**UART0** on an ESP32. So on an ESP32-S3-DevKitC-1 Improv answers on the port labelled **USB** (the
native one), not on the **UART** port's USB-UART bridge. A board wired only through a bridge on UART0
— some C3 and S3 boards are — sets `logger: hardware_uart: UART0` in its own config. ESPHome rejects
`improv_serial` on an S3 whose console is `USB_CDC`.

**On `hds_v1_1`, the console and SW1 are the same pin.** Both own GPIO1, and this one fails
*silently*: the board boots, and Improv never answers. So `hds_v1_1_sw1_enabled` is `false` by default,
and `ciotcfg` refuses `true`. `hds_v1_0` has no SW1 and needs nothing.

#### Wi-Fi setup over Bluetooth

Off by default, and then no Bluetooth code is in the image (`scripts/check-bluetooth.sh`). With
`bluetooth_setup: "true"` the `setup_bluetooth` component speaks Improv to a web page, which needs
Bluetooth in its browser. ESPHome's own `improv_ble` (once `esp32_improv`) is refused.

**It is on only while the device has no Wi-Fi**: from boot when the device knows no network, otherwise
after 30 s without a connection, beside the setup Wi-Fi. It turns off after 12 s connected in a row. It
stays off without a local password, in safe mode, and while less than 80 KB of memory is free.

**Whoever sends a network first proves that they know the local password**, which never goes through the
air, in a service of its own beside Improv's:

| `e62e2b3d-a0fc-4797-88e9-8c4fa40d2a3c` | | |
|---|---|---|
| `e62e2b3e-…` | read | the salt of the key, 16 random bytes, then the challenge: 16 random bytes, new on every connection and after every proof |
| `e62e2b3f-…` | write | the proof, 32 bytes in as many pieces as needed: HMAC-SHA256 of `criotive-wifi-setup-v1` followed by the challenge. Its key is the local password through PBKDF2-HMAC-SHA256: that salt, 10000 iterations, 32 bytes |
| `e62e2b40-…` | read, notify | `0` waiting, `1` accepted, `2` refused, `3` locked |

- An accepted proof lets that connection, and no other, send one network within 10 s. Anything else is
  answered with Improv's *not authorized*.
- Five refusals in a row lock it for one minute, whoever connects.
- PBKDF2 is for whoever records a proof and tries passwords against it: each one costs them 10000 rounds, more
  than on the setup Wi-Fi.
- The network is tried for 30 s, as one typed in the portal. If it does not connect, the page is told so
  (*unable to connect*) and the networks known before come back at once.
- The device is found by its name, of which 29 bytes fit in what Bluetooth announces.
- The Wi-Fi password itself goes through the air without encryption, as in every Improv device.

The device has one Bluetooth, and this takes it: `ciotcfg` refuses any other Bluetooth component beside
it, and the ESP32-S2, which has none.

**It costs flash and memory**: about 340 KB of the image, 56 KB of memory reserved even while it is off,
and up to 50 KB more while it is on. A project near its app partition fails to *link* rather than fail to
validate — `esphome config` cannot see it, so the real compile in CI (`validate.yml` on a PR,
`release-gate.yml` on main) is what proves it fits.

### A device never reboots through an outage — offline survival is an invariant

**A device MUST continue operating indefinitely while offline, without rebooting.** Field devices on
unreliable uplinks must ride out an outage rather than power-cycle through it. This is not a
preference; both reboot timeouts are pinned to `0s` for exactly this reason.

- `wifi_reboot_timeout` and `mqtt_reboot_timeout` both default to **`0s`**, which **disables** the
  respective connectivity reboot outright. Verified against ESPHome 2026.5.1 source — both components
  guard `App.reboot()` with `reboot_timeout_ != 0` (`wifi/wifi_component.cpp:867`,
  `mqtt/mqtt_client.cpp:418`), so `0s` makes the reboot branch unreachable. ESPHome's stock default
  is `15min` for both; leaving that in place would power-cycle a device every 15 minutes it is
  offline. Both stay overridable per device — only the default is pinned to `0s`.
- **No component may introduce a connectivity-driven reboot.** `ota.yaml`'s rollback watchdog is
  gated so it only ever affects a firmware image still pending verification right after an OTA — a
  confirmed image that is merely long-offline is never rolled back (see the OTA rollback section).
- **Regression guard.** `scripts/check-offline-survival.sh` (wired into `validate.yml`, with a
  self-test proving it fails on a known-bad `reboot_timeout: 15min`) fails the build if any
  `reboot_timeout` default under `modules/` or `hardware/` resolves to a non-zero value.

#### "Never auto-publish": use `update_interval: never`

A "never auto-publish" periodic sensor must **not** be expressed with a magic maximum-interval
number. ESPHome's `update_interval: never` literal says exactly that, far more clearly, and is used
at every such site here (`firmware_version`, `sensor_boots`, `ota_status`, `google_location`). Future
entities that should publish only on an explicit `publish_state()` must use `never`, not a numeric
sentinel.

### Logging is off in production by default

`logger_level` defaults to **`NONE`**: a connected device is silent and its `logger:` emits nothing
until something raises the level **deliberately** — never on by default. A chatty default is not
free: it costs CPU and (when a device also publishes logs) broker traffic on every unit that forgot
to turn it down.

**Until it connects, a device logs warnings and errors.** `debug_logs` raises the level to `WARN` first
thing in setup — ahead of `ciotcfg`, whose missing-identity error is itself a reason never to connect —
drops it to `logger_level` once MQTT connects, and raises it back whenever MQTT drops. A device that
cannot reach the platform therefore says why on its serial console, the only place anyone can read it
then. Every connection failure ESPHome's own components report is a warning or an error with its
reason, a few lines per retry; ESP-IDF's internal messages (an mbedTLS handshake step, for instance)
reach the logger at the compiled level and show only in a `DEBUG` build. Measured on a NodeMCU-32
(ESPHome 2026.9.1):

| failure | what the console shows |
|---|---|
| wrong Wi-Fi password | `Disconnected ssid='…' reason='4-Way Handshake Timeout'` |
| wrong MQTT password | `Connection refused error: 0x5` (MQTT "not authorized") |
| broker gone | `Last esp-tls error: 0x8004, … socket errno: 104 (Connection reset by peer)`, `Disconnected: TCP disconnected` |

Nothing more verbose is logged offline on purpose: console lines go into a 512-byte UART buffer that
drains at about 11.5 KB/s at 115200 baud, and a burst that outgrows it blocks the main loop — a cost
an offline device running its logic must not pay. Improv over serial keeps working: it reads only its
own framed packets from the same port.

To log at a higher level, set the substitution per device to one of ESPHome's levels — `INFO`,
`DEBUG`, `VERBOSE` or `VERY_VERBOSE`:

```yaml
substitutions:
  logger_level: DEBUG   # opt in per device; production stays NONE
```

**Running silent is not compiling silent.** ESPHome's `logger: level:` is what the binary *can* log —
statements above it are compiled out and no runtime call can bring them back — while
`logger: initial_level:` is what it logs from boot. `core.yaml` compiles at the more verbose of
`logger_level` and `debug_logs_max_level` (default `DEBUG`), so a production device carries its log
statements, emits none of them once connected, and a
[debug logs window](#debug-logs-on-demand--the-mqtt-logs-command) can switch them on without a new
build. A filtered statement costs a function call and a level comparison.

The price is flash: the log strings live in the image. A device too tight on flash to afford them
sets `debug_logs_max_level: NONE`, which compiles them out as before — and gives up debug windows.

#### The serial console — `logger_baud_rate` and `logger: hardware_uart:`

`logger_level` gates which records are ever *produced*; `logger_baud_rate` gates whether a UART
*console* exists to print them on. They are **independent**, and the console is **off by default**:
`logger_baud_rate` defaults to **`0`**, which skips UART init entirely (ESPHome 2026.5.1 guards it
with `if (this->baud_rate_ > 0)` and `0` still validates, since the field is `positive_int`
= `int_range(min=0)`). So **raising serial logs takes both knobs** — a non-`NONE` `logger_level`
*and* a non-zero `logger_baud_rate`:

```yaml
substitutions:
  logger_level: INFO       # gate record production
  logger_baud_rate: "115200"  # AND open the UART console — both are required
```

The console's **port** is ESPHome's per-variant default: `core.yaml` sets no `hardware_uart`. On the
ESP32 boards in `hardware/` that is **`UART0`**, the only console they can actually use —
`UART1`/`UART2`'s default pins are wired to flash on these modules and the logger schema exposes no
`tx_pin` override. On an ESP32-S3 or C3 it is the native USB-Serial/JTAG port. A device that needs
another port says so in its own config, which merges over `core.yaml`'s `logger:`:

```yaml
logger:
  hardware_uart: UART0   # e.g. an S3 board reached only through its USB-UART bridge
```

**A serial console and a GPIO1 button are mutually
exclusive — a hardware constraint, not a configuration choice.** `UART0`'s TX is **GPIO1 (U0TXD)**,
the same pin `hds_v1_1`'s on-board **SW1** button uses. `UART1`/`UART2`'s default pins are wired to
flash on typical modules and the logger schema exposes no `tx_pin` override, so there is no way to
keep both. **Raising `logger_baud_rate` does NOT free GPIO1** — SW1 still owns the pin whenever the
SW1 `binary_sensor` exists, so the baud rate is *not* the SW1 opt-out. The opt-out is the
compile-time **`hds_v1_1_sw1_enabled`** flag: set it `false` (unquoted) to drop SW1, and a device that
needs serial logs also sets a real `logger_baud_rate` (see the [SW1 / GPIO1](#sw1--gpio1--gated-by-a-compile-time-flag)
section for the full table). `esphome config` cannot catch the pin overlap — it is a
physical-pin conflict the schema never sees — so it is stated here as a hardware fact.

### Required substitutions fail loudly — the guard idiom

Merely *referencing* `${x}` does **not** make a substitution required. ESPHome 2026.5.1 runs the
substitution pass non-strict (`components/substitutions/__init__.py`): an undefined `${x}` only logs
a **warning** and leaves the literal text in place, so `esphome config` still exits 0 unless the
leftover literal happens to break a field's schema. Most required substitutions land in a free-form
string field that accepts the literal, so each is wrapped in a guard — and so is `device_name`,
although `esphome: name:` would reject the literal, because that schema check runs only after
`external_components` are fetched: a config missing `device_name` would otherwise fail on the
`sdk_boot` fetch first, and say nothing about the substitution it lacks:

```yaml
state: "${ firmware_version if firmware_version is defined else 1/0 }"
```

When the value is present the expression returns it unchanged; when it is missing the
`ZeroDivisionError` is re-raised as a hard `cv.Invalid` (the non-strict pass demotes `UndefinedError`
to a warning but re-raises every *other* expression error), so `esphome config` exits non-zero with
the offending expression — which names the variable — in the message. **Any module that adds a
required substitution to a free-form field must apply this guard** (`core.yaml` does so for
`firmware_version`). `tests/negative/` proves each required input fails when
omitted, and `scripts/check-negative.sh` (wired into `validate.yml`) asserts every negative fixture
exits non-zero.

### The MQTT identity comes from the `ciotcfg` partition

An SDK device is told who it is at flash time, not at compile time. `modules/ciotcfg.yaml` registers
a 128 KB data partition called `ciotcfg` and reads a record out of it at `setup_priority::BUS` —
ahead of the MQTT client's own `AFTER_WIFI` setup — writing seven values into the client before it
connects: broker address, port, username, password, client id, topic prefix, and the CA certificate
that validates the broker.

**That is why `criotive_mqtt.yaml` takes no credentials and pins no host.** It declares `broker:
"0.0.0.0"` because ESPHome's schema requires the key, and nothing else. One compiled image can
therefore serve an entire fleet, and the same image can serve more than one environment: the host and
the anchor that validates it travel together in the record instead of being derived from a
compile-time switch.

**The anchor still moves with the host** — that requirement did not go away, it moved. A broker
address and a trust anchor are not independently valid: they are signed by different private CAs, so
pairing one deployment's host with another's certificate fails every handshake. What changed is where
the pairing is enforced. It used to be a `1/0` guard in this file; it is now the responsibility of
whatever writes the record, which is the only thing that knows which deployment a given device
belongs to.

**Port `8883` does not enable TLS; `ciotcfg` does.** Before ESPHome 2026.11.0,
`mqtt_backend_esp32` selects `MQTT_TRANSPORT_OVER_SSL` at runtime when `ca_certificate_` holds a
value, so the certificate in the record is what encrypts the transport. From 2026.11.0 it selects
it at compile time under `USE_MQTT_TLS`, which `ciotcfg` defines, and validates the broker against
the record's certificate. A record without a usable `ca` is refused outright rather than downgraded.

**Failure is closed, and loud.** A missing partition, an absent or corrupt record, a format version
this firmware does not understand, or any required field blank — each disables MQTT entirely and
marks the component failed. The client is never enabled, so it never dials the placeholder address:

```
[E][ciotcfg:091]: 'ciotcfg' carries no record; the device was flashed without its credentials
[E][ciotcfg:197]:   no usable identity; MQTT is disabled
```

**The client id is no longer a substitution.** It comes from the record, and it is deliberately kept
independent of the topic prefix — some brokers require `client_id == username` and reject a mismatch
at CONNACK, and some use the client id to namespace topics, so whoever writes the record decides both
rather than deriving one from the other. Note that `set_topic_prefix()` does not rewrite the birth,
will and shutdown topics: ESPHome derives those at code generation time, so the component sets all
three explicitly from the record's prefix. Without that, every device sharing an image would report
its availability on one topic.

**A device already in the field does not gain this over the air.** The partition table is written
only by the factory image, over serial; an OTA writes inside the app slot of the table already on the
chip. Migrating an existing device means a cable.

### Debug logs on demand — the MQTT `logs` command

A device publishes its logs only inside a **debug logs window**, which the platform opens per device
with one JSON message on the same system `command` topic the `ota` command uses:

```json
{"command": "logs", "level": "DEBUG", "minutes": 30}
```

- While the window is open, every line the logger emits at or below `level` is published to
  **`<topic prefix>/debug`**, QoS 0, **never retained**, with the terminal color codes stripped. The
  topic prefix is the one `ciotcfg` writes, so on criotive's mounted listeners the line arrives
  under the device's own cloud id like every other topic it publishes.
- `level` is `ERROR`, `WARN`, `INFO`, `CONFIG` or `DEBUG` (case-insensitive), capped at the level the
  binary was compiled with (`debug_logs_max_level`). `minutes` is capped at **120**. Both default
  (`DEBUG`, `30`) when absent.
- **A window shows what the firmware logs, not every state change.** ESPHome 2026.9.1 logs entity
  state changes (`'Door' >> ON`) at `VERBOSE`, so a `DEBUG` window carries the device's own
  `logger.log` steps, warnings, errors and ESPHome's `DEBUG` messages (Wi-Fi, MQTT, OTA). The state
  changes themselves already reach the broker as entity states. Firmware meant to be debuggable logs
  each automation step with `logger.log`. `VERBOSE` is not the default ceiling: it adds a few lines of
  MQTT bookkeeping per state publish, which the rate limit would then spend.
- **The window always closes on its own**: when `minutes` runs out, on
  `{"command": "logs", "level": "NONE"}` (or `"minutes": 0`), when MQTT drops — a window exists to
  publish, and offline the console falls back to warnings — and at every boot, since nothing about a
  window is persisted. A new `logs` command replaces the open window.
- The serial console, when the device has one, shows the window's lines too; they are not
  rate-limited there.
- The device announces each transition on the same topic — `debug logs on: DEBUG for 30 min`,
  `debug logs off` — so whoever reads the topic can tell an empty window from a device that never got
  the command, and a firmware compiled without logs answers `debug logs unavailable: …`.
- **Rate-limited at the source:** 10 lines per second with a burst of 10. Log lines share ESPHome's
  30-slot outbound MQTT queue (`idf_send_async`) with entity states, and a full queue drops whatever
  arrives next — a puzzle's state included — so a chatty firmware loses log lines rather than
  telemetry. Lines dropped by the limit are counted and reported every 5 seconds as
  `debug logs: N lines dropped, over 10 lines/s`.
- The OTA url stays out of the window: `ota.yaml`'s per-tag levels for `http_request` and
  `http_request.ota` override the global level, which is all a window changes.

### ESPHome's own MQTT log publishing stays off

`criotive_mqtt.yaml` keeps ESPHome's built-in `log_topic` disabled: it streams every line from boot
at the compiled level, which is what the debug logs window exists to avoid.

This is not the same as omitting the key. ESPHome's `mqtt` component (`mqtt/__init__.py`,
`validate_config`) **re-injects** a default `${topic_prefix}/debug` log topic (with `retain: true`)
whenever a `topic_prefix` is set, so merely deleting `log_topic` would leave every device publishing
its logs. Disabling requires the key to be **present but empty** — `log_topic:` with a null value —
which drives the codegen branch `if not log_topic: disable_log_message()`. `esphome config` over
`tests/validate/mqtt_ota.yaml` proves it: the dumped `mqtt:` shows `log_topic: null` and no `/debug`
topic.

**Opting in (per device).** A consumer that wants a device's logs on the broker sets **two** things
in that device's config: its own `mqtt: log_topic:` block (which merges over the module's null) **and**
a non-`NONE` `logger_level`. Both are needed — the global `logger:` level gates which records are ever
produced, so a `log_topic` with `logger_level: NONE` (the default) publishes nothing and the topic
stays silent:

```yaml
substitutions:
  logger_level: INFO   # or DEBUG/VERBOSE/VERY_VERBOSE — REQUIRED, or nothing is published
mqtt:
  log_topic:
    topic: ${device_name}/debug
    qos: 0
    retain: false      # REQUIRED for a log topic — see below
```

`retain` **must be `false`** here. Retain is correct for birth / will / shutdown, where the retained
message is the device's *current* online state a new subscriber should see immediately. A log topic
is a rolling stream: each line overwrites the last, so a retained log topic makes the broker replay
one arbitrary, stale log line to every new subscriber — never what a log consumer wants.
`tests/validate/mqtt_log_optin.yaml` exercises this opt-in path.

### Deep sleep — `deep_sleep.yaml`

For a battery device. Each wake waits up to `deep_sleep_offline_awake_duration` (120s) for the
broker. Once connected it stays up for `deep_sleep_awake_duration` (30s): every entity publishes
its state on connect, and a polling sensor's first update comes within 5s of boot. Then it sleeps
for `deep_sleep_sleep_duration` (5min). With no broker by the end of the wait it sleeps anyway.

It never sleeps while:

- **the running image is still pending verification.** A reset before the SDK confirms an update
  makes the bootloader roll back on wake. The cycle waits for `criotive_mqtt.yaml`'s confirmation,
  or for `ota.yaml`'s 300s watchdog to roll back.
- **an update command has just arrived**, until `script_ota_from_command` hands over to the flash,
  which blocks the loop until the device reboots.
- **Stay Awake is on.** A switch (`stay_awake`) the platform turns on to keep the device reachable,
  for an update or for anything that needs more than one wake. Its state is kept in flash, so it
  survives every sleep; turning it off lets the device sleep at once.

**Send commands during the awake window.** The platform does not retain commands. The device
connects with a persistent session (`clean_session: false`) and subscribes at QoS 1, so a command
sent while it sleeps waits for the next wake only if the broker still holds the session by then —
which depends on the broker's session expiry, not on the SDK. Turn Stay Awake on in the awake window,
then do the rest.

Every wake is a boot: `boots` counts wakes, and the device reconnects to Wi-Fi and the broker each
time. The safe-mode counter does **not** grow across them, although each wake ends long before
`boot_is_good_after`. Deep sleep runs ESPHome's shutdown hooks, and `safe_mode` clears its counter
there before the preferences are written (ESPHome 2026.5.1, `safe_mode.cpp`,
`application.cpp` `run_safe_shutdown_hooks`).

### Updating over the air — the MQTT `ota` command

The platform updates a device by publishing one JSON message on its system `command` topic
(QoS 1); `criotive_mqtt.yaml` subscribes, and `ota.yaml`'s `script_ota_from_command` flashes:

```json
{"command": "ota",
 "url": "https://<platform>/api/ota/<version>/firmware.bin?ticket=<single-use ticket>",
 "md5": "<hex digest of the image>"}
```

- `command`, `url` and `md5` must all be strings, or the message is ignored — other system commands
  share the topic, and a partial `ota` payload is never half-acted on. Any other field (`deviceId`,
  `ticket`, `version`, ...) is tolerated and unused.
- The device fetches `url` **as given, with no HTTP Basic auth**. The ticket travels in the url's
  query string, and the platform answers with a redirect to blob storage: ESP-IDF 5.5.1 re-sends an
  `Authorization` header across that redirect and the storage service rejects any request carrying
  one, so credentials on the request would fail every update.
- **The url never reaches a log.** ESPHome 2026.9.1 prints a failing request's url under the
  `http_request` tag at ERROR and the OTA url under `http_request.ota` at INFO, and the platform
  ingests device logs. `ota.yaml` pins `logger: logs: http_request: NONE` and holds
  `http_request.ota` at `WARN` (or `logger_level`, when that is quieter). A device that raises one of
  these for debugging puts the ticket in its logs. `scripts/check-ota-url-only.sh` keeps both
  properties from regressing.
- Progress and the outcome go to the `ota_status` text sensor: `OTA start`, `OTA progress 42.0%`,
  `OTA end`, or `OTA update error <code>: <reason>`, where `<code>` is ESPHome's own and `<reason>`
  never contains the url — `18: download failed: no connection, HTTP error status or read error`
  covers a refused ticket and a broken link alike; `139: image does not match the md5` a corrupt or
  replaced image.

**`ota_password` — the native ESPHome OTA port.** `esphome run` and the dashboard upload over port
3232. Empty (the default), `ota.yaml` **removes** that platform rather than opening it without a
password: an unprotected port lets anyone on the LAN flash the device, and through the new image
read the `ciotcfg` partition. Set `ota_password` to keep the port for local development; like any
compiled-in secret, every device built from that config shares it.

The legacy download path — the `OTA HTTPS prod` text entity, `perform_ota_update` and the
`ota_http_server` / `ota_http_server_test` substitutions — is retired. The platform never commanded
it; the `ota` command above is the only remote update route.

### OTA rollback watchdog is offline-safe

`ota.yaml` arms a 300s post-boot rollback watchdog from `sdk_boot` — never `esphome: on_boot`, which
a device config can replace (see **The SDK's boot actions run from `sdk_boot:`**) — and
`criotive_mqtt.yaml` cancels it once the broker is reached — so a freshly-flashed image that cannot reach the broker rolls back to the last
known-good build. Audited against the offline-survival invariant: ESP-IDF's
`esp_ota_mark_app_invalid_rollback_and_reboot()` does **not** check the running image's OTA state, so
unguarded it would roll back even a **confirmed** image whenever a rollback target exists — rebooting
a healthy device that merely power-cycled during an outage and can't reach the broker within 300s.
The watchdog is therefore gated on `ESP_OTA_IMG_PENDING_VERIFY` (ESP-IDF's own idiom in
`esp_ota_begin`): only a freshly-flashed, not-yet-verified image can roll back; a confirmed,
long-offline image is never touched. OTA safety is preserved and offline survival is guaranteed.

That gate only holds if **nothing confirms the image before the broker does**. ESPHome's `safe_mode`
auto-confirms the running image on a timer — `esp_ota_mark_app_valid_cancel_rollback()` after
`boot_is_good_after`, whose stock default is `1min` — and on esp-idf (where the board files pin
`esp32: framework: advanced: enable_ota_rollback: true`, defining `USE_OTA_ROLLBACK`, so `esp32/hal.cpp`
guards its own immediate boot-time mark-valid with `#ifndef USE_OTA_ROLLBACK` and defers to safe_mode)
that timer is the only early confirmer. At the stock 1 minute the image would already be
`ESP_OTA_IMG_VALID` four minutes before the 300s watchdog fires, so its `PENDING_VERIFY` gate could
never trigger and a genuinely bad OTA would silently survive. `ota.yaml` therefore sets
`safe_mode: boot_is_good_after: 330s` — past the watchdog — so the **broker**, not a boot timer, owns
validity confirmation for the whole window. The trade-off is twofold. First, on esp-idf a
freshly-flashed image stays subject to bootloader rollback-on-reboot until it either reaches the
broker or survives 330s, slightly longer than ESPHome's default; an image that has already confirmed
(reached the broker once, or lived past 330s) is `ESP_OTA_IMG_VALID` and is never rolled back by this
mechanism. Second — and this affects **every** boot, not just a freshly-flashed one — `safe_mode`
clears its boot-loop counter inside the same `mark_successful()` that confirms the image, so raising
`boot_is_good_after` from ESPHome's stock `1min` to `330s` also delays that counter reset to 330s on
each boot. A device that power-cycles repeatedly within 330s of boot therefore accumulates those boots
toward safe mode even though it is otherwise healthy. The SDK's `num_attempts: 50` (ten times
ESPHome's stock `5`) absorbs this: fifty sub-330s power-cycles in a row would be required before
safe mode triggers, far beyond any normal power event. The `check-rollback-timing.sh` gate fails the
build if `boot_is_good_after` ever drops to or below the watchdog delay, so the confirmation ordering
can never silently regress.

The second early confirmer is an orderly shutdown. Since ESPHome 2026.8.0, `safe_mode`'s
`boot_is_good_on_shutdown` defaults to `true` and confirms the running image on any restart, deep
sleep or factory reset (`safe_mode.cpp`, `on_safe_shutdown`) — so pressing a restart button on an
image that never reached the broker would keep it. `ota.yaml` sets it to `false`, which is why the SDK
requires ESPHome 2026.8.0 or later (`core.yaml` asks for 2026.11.0). `deep_sleep.yaml` already refuses to
sleep while an image is pending verification, so the cycle never rolls back an update on wake.

**A boot loop falls back to the previous image.** Rollback covers an image that never reaches the
broker; it cannot help one that was confirmed and only later dies on every boot. ESPHome's answer,
safe mode, gives this SDK nothing: it sets up only the components ahead of `safe_mode` itself — not
MQTT or `ciotcfg` — and the native OTA port is closed. So after `num_attempts` (50) boots in a row that
each end before `boot_is_good_after`, `ota.yaml`'s `on_safe_mode` boots the other app slot, provided
that image was confirmed once (its OTA state is `ESP_OTA_IMG_VALID`). The device comes back on the
previous version and the platform sees it report that. An empty, pending or rolled-back slot is left
alone, and the device reboots out of safe mode after five minutes as ESPHome would. If both images
loop — a hardware fault rather than a firmware one — the device alternates between them. There is no
"restart into safe mode" control: a safe mode entered on purpose would fall back too.

**System Rollback boots the previous image on demand.** Pressing the `system_rollback` button boots
the image in the other app slot, which then has to reach the broker like any update or the watchdog
returns to the image that was pressed. `system_rollback_target` publishes that image's
`firmware_version` at boot and after every OTA attempt, and is empty when there is nothing to go back
to: the slot was never confirmed, an update overwrote it, or a USB flash left it from an earlier
install. A press with an empty target only publishes `Rollback refused: no previous firmware to go back
to` on `ota_status`; the device does not reboot. The image that installed a USB-flashed device is
offered too, although the bootloader keeps no record of it. Images built before v0.6.3 carry ESPHome's
release (`2026.10.0`) where the version goes, because `ota.yaml` only now stamps `firmware_version`
into the image header (`CONFIG_APP_PROJECT_VER`).

## `${sdk_ref}` — pinning the components with the YAML

ESPHome treats `packages:` and `external_components:` as **independent** git sources: a module
fetched at `@<ref>` does *not* pass that ref to an `external_components:` block inside it. Left
implicit, a module's C++ component would follow the default branch while its YAML is pinned. The SDK
threads the ref through ESPHome's per-file `vars:` — the consumer passes `vars: {sdk_ref: <ref>}`
once and every module writes `ref: ${sdk_ref}`:

```yaml
external_components:
  - source:
      type: git
      url: https://github.com/criotive/esphome-sdk
      ref: ${sdk_ref}
    components: [google_location]
```

Every module's `external_components` names this repository: a ref that exists only here — a release
tag cut here — cannot be resolved from any other.

CI (`scripts/check-sdk-ref.sh`) asserts every validate config's `vars.sdk_ref` equals its package
`ref`, and that no module hard-codes a ref.

## Automations use explicit list syntax

Package merging happens on **raw YAML, before** ESPHome normalizes a single-automation mapping into
a list. So every automation-shaped `on_*` key (`on_boot`, `on_shutdown`, `on_connect`, `on_value`,
…) must use the **sequence** form, or two modules' automations merge as dicts and silently collapse:

```yaml
# CORRECT — stacks into two automations, priorities preserved
esphome:
  on_boot:
    - priority: 600
      then: [...]
```

CI (`scripts/check-automation-syntax.sh`) enforces this across `modules/` and `hardware/`.

### The SDK's boot actions run from `sdk_boot:`, never `esphome: on_boot:`

The list form only protects the modules from **each other**. The device's own config is merged over
them last, and ESPHome's `merge_config` (2026.9.1, `config_helpers.py`) returns the newer value
outright whenever the two sides are not both lists. So a device config that writes its `on_boot` as
a single mapping — the form ESPHome documents for one automation —

```yaml
esphome:
  on_boot:
    priority: -100
    then:
      - light.turn_on: status_light
```

replaces every module's `on_boot` list, with no warning and a build that succeeds. Up to v0.4.0 that
is where `core.yaml` announced `firmware_version` and counted `boots`, and where `ota.yaml` armed the
rollback watchdog: a device with such a block booted without telling the platform which version it
runs, and a fresh OTA image ran without the watchdog.

The modules therefore write their boot actions under **`sdk_boot:`**, the SDK's own component
(`components/sdk_boot`). It takes the same automations as `on_boot` and runs them the same way —
each is ESPHome's `StartupTrigger`, fired from `setup()` at its priority (default `600`) — but the
key is the SDK's alone, so a device's `on_boot` never touches it. A device writes its own boot
actions under `esphome: on_boot:`, in either form, and never under `sdk_boot:`: a mapping there
would replace the SDK's entries exactly as it does under `on_boot`. Each module that uses `sdk_boot` declares its
`external_components` itself, fetched at `${sdk_ref}` like every other component.
`check-automation-syntax.sh` rejects an `on_boot` in `modules/` or `hardware/`, and
`tests/validate/device_on_boot_mapping.yaml` is the config above, validated and compiled by CI.

## Versioning

- Every generated config **pins an exact tag** (`@v0.1.0`), never a branch. A device never changes
  because the SDK moved; upgrading is an explicit platform action, and therefore also a migration
  point.
- **Semantic versioning over the substitution contract.** The SDK's public surface is the set of
  substitutions a config supplies: renaming or removing one — required *or* optional — is a
  breaking change plus a migration of stored configs. Removing an *optional* one is the worse case,
  because the value a stored config sets is not rejected, it is silently ignored and the device
  takes a different default.
- **Pre-1.0 the number answers one question:** *is it safe to re-pin?*

  | bump  | means                                                                   |
  |-------|-------------------------------------------------------------------------|
  | minor | **migration required** — a breaking change to the substitution contract  |
  | patch | **safe to re-pin** — features and fixes                                  |

- The first tag is **`v0.1.0`** — the module boundaries have not survived a real product yet.
- Versions are computed from [Conventional Commit](https://www.conventionalcommits.org/) subjects
  by [release-please](https://github.com/googleapis/release-please), which keeps a release PR open
  carrying the proposed version and the generated `CHANGELOG.md`; merging that PR is what publishes
  a tag. `scripts/check-contract-diff.sh` fails any PR whose substitution-contract change is
  breaking without a commit that declares it breaking, so the computed number cannot disagree with
  what actually changed. See [`AGENTS.md`](AGENTS.md) for the commit convention and release steps.
- **No secrets, ever.** Every credential arrives as a substitution; a value committed to a public
  repo is permanent and cannot be revoked by deletion.

## Repository layout

```
esphome-sdk/
  README.md                     # this file — substitution contract, scope, versioning
  AGENTS.md                     # commit convention, release process, gate index
  modules/                      # shared + optional-hardware modules
  hardware/                     # per-board files: hds_v1_0/1_1/2_0 (framework via ${framework_variant}),
                                #   hds_v1_1's SW1 flag, and each board's slot pin table
  components/                   # ESPHome custom components (C++)
  tests/validate/               # minimal configs exercised by CI (see tests/validate/README.md)
  tests/negative/               # configs that MUST fail (missing required substitutions)
  scripts/                      # CI gate scripts, each with a --self-test
  version.txt                   # current version, maintained by release-please
  CHANGELOG.md                  # generated by release-please
  release-please-config.json    # versioning policy (pre-1.0 bump mapping, changelog sections)
  .github/workflows/            # validate (PR), release-gate (main: compile then release), release (tag)
```

## Continuous integration

Every gate is a script under `scripts/` carrying a `--self-test` that proves its own FAIL paths;
CI runs the self-test before the real check, so a gate that has been defanged fails loudly instead
of passing silently.

- **`validate.yml`** — every pull request. Materializes the PR head SHA into each validate config's
  package `ref` and `vars.sdk_ref`, runs `esphome config` over `tests/validate/` and `esphome
  compile` over the fixtures the change can break, and runs the
  `check-automation-syntax.sh`, `check-button-platform.sh`, `check-sdk-ref.sh`,
  `check-negative.sh`, `check-serial-api-pins.sh`, `check-offline-survival.sh`,
  `check-rollback-timing.sh`, `check-ota-url-only.sh` and `check-contract-diff.sh` gates. This
  validates the *revision under test*, never a published tag.
- **`release-gate.yml`** — every push to `main`. `compile` runs the real `esphome compile` in shards
  of eight, over the fixtures the push can break (`scripts/select-fixtures.sh`) — and over **every**
  fixture on the release PR's merge, which changes `version.txt` (the list is discovered, not
  hardcoded, so a new fixture cannot escape the gate); `negative` runs the executable negative harness; `gates` re-runs every invariant script
  plus the contract gate against the last published tag. `release` (release-please, which maintains
  the release PR and creates the tag) **needs** all three. Merging the release PR is itself a push to `main`, so the commit that gets
  tagged is compiled first — if it does not build, no tag is ever created. This is the gate that can
  still **stop** a bad release, rather than merely report one.
- **`release.yml`** — a published tag, or `workflow_dispatch` with a tag input. Re-verifies a tag
  end-to-end. Belt-and-braces: by the time it runs the tag is already public and permanent, which is
  why the blocking compile lives in `release-gate.yml`.

CI validates against ESPHome **2026.12.1** (pinned in each workflow). This is the version the SDK is
checked and compiled against; it is not a claim about which ESPHome version any build service
installs.

## Modules

Each module group below owns a section here; later work appends to its own group without
restructuring the others.

### Shared modules

- `required.yaml` — everything a device must have: `core`, `ciotcfg`, `wifi`, `criotive_mqtt`, `ota`,
  `improv_serial`, `web_server`, `wifi_ap`, `controls` and `diagnostics`, and a 60 s task watchdog.
  Import it instead of listing them. With `bluetooth_setup: "true"`, `improv_ble` too; otherwise the
  empty `no_bluetooth.yaml` takes its place.
- `core.yaml` — substitution contract, `esphome:`, device identity, firmware_version, boot counter,
  `preferences`, `logger`, `time`/sntp. Mandatory for every device; imports no other module. It
  publishes `firmware_version` and increments `boots` from `sdk_boot` at setup, and MQTT re-sends
  both on every (re)connect, because ESPHome resends each entity's current state when the client
  connects.
- `ciotcfg.yaml` — the `ciotcfg` partition and the component that writes the MQTT identity into the
  client before it connects. Needs `criotive_mqtt.yaml`.
- `wifi.yaml` — `wifi:` with up to three station slots, wifi_info text sensors, wifi signal sensor.
  No provisioning route of its own: with every slot empty, import `improv_serial.yaml` or
  `wifi_ap.yaml`.
- `wifi_ap.yaml` — the setup Wi-Fi (`criotive - <device_name>`) and its captive portal, up after 30 s
  without a network. Opens with the local password, stays locked without one, and keeps every network
  the device knows: the platform's, the typed and the compiled ones. Publishes its name as
  `system_setup_network`; see **Improv**, and **No network replaces another** for the other three entities.
- `web_server.yaml` — the ESPHome dashboard on port 80, always on, at `http://<device ip>/`, with no
  log console. Always behind digest auth, user `admin`: the password comes from the `ciotcfg` record
  (`dashboardPassword`, `dashboardPasswordGeneration`) or from the `dashboard_password` system
  command, and nothing is compiled in. With no password yet it answers a page saying so and never
  the dashboard; 10 wrong passwords within a minute lock it for 60 s. A pushed password is kept in
  NVS and wins over the record only while the record is unchanged. It publishes the generation in
  use, never the password, as `system_dashboard_password_generation` (0 for none). Beside
  `wifi_ap.yaml` the captive portal keeps the access point to itself, and the portal's `/update`
  needs the dashboard password once one is set.
- `criotive_mqtt.yaml` — mqtt client, birth / last-will / shutdown messages, `on_connect`, and the
  system `command` subscription that dispatches the `ota`, `logs`, `dashboard_password`, `wifi_networks`
  and `wifi_switch` commands, ESPHome's discover message (`esphome/discover/<name>`: name, ip, mac) on
  connect, and `google_location`, so every device answers the platform's
  `{"command":"fetch_location"}`: it retains ESPHome's full connection scan and publishes up to ten of
  its access points on `<topic_prefix>/telemetry` as `location_parameters`. `location_system_command_topic` can override the bare command topic for a
  broker without a listener mountpoint. Needs `ota.yaml` and `ciotcfg.yaml`.
- `ota.yaml` — `safe_mode`, the `http_request` OTA platform, the native ESPHome OTA platform only when
  `ota_password` is set, `ota_status`, `script_ota_from_command`, the rollback watchdog, System
  Rollback, and the log levels that keep the OTA url out of the logs. See **Updating over the air**. The rollback watchdog
  armed from `sdk_boot` here is cancelled by `criotive_mqtt.yaml`'s `on_connect` once the broker is
  reached.
- `improv_serial.yaml` — Improv over the serial console; opens the console at `115200` when
  `logger_baud_rate` is `0`. Import after `core.yaml`.
- `improv_ble.yaml` — Improv over Bluetooth, for whoever proves the local password. Loaded by
  `required.yaml` when `bluetooth_setup` is `"true"`; needs `wifi_ap.yaml`. See **Wi-Fi setup over
  Bluetooth**.
- `deep_sleep.yaml` — the deep-sleep cycle and its Stay Awake switch. Needs `criotive_mqtt.yaml` and
  `ota.yaml`. See **Deep sleep**.
- `diagnostics.yaml` — `debug` platform, device info, reset reason. Its `debug` component polls on
  `diagnostics_update_interval` (default `60s`). The interval is neither `0s` nor `never` on purpose:
  ESPHome coerces a 0 ms interval to **1 ms** (a 1 kHz wakeup on every device), while `never` would
  silence any numeric debug sensors — free heap, loop time, cpu frequency — that a **consuming**
  firmware attaches to this same component, since `DebugComponent::update()` is the only place those
  publish. The module's own two text sensors are unaffected either way: they publish from
  `dump_config()` at boot. A device with no debug sensors may set `never`.
- `controls.yaml` — shutdown / restart / safe-mode / factory-reset. Each is a visible
  `ack_button` whose `on_press:` waits 500ms and then presses an `internal: true` action
  platform. The split is what makes a remote press confirmable at all: the action platform
  reboots or wipes the device, and only the `ack_button` in front of it can publish that the
  press landed. The delay lets that publish reach the socket before the action kills the MQTT
  client. Declares `ack_button`'s `external_components` itself, so importing this module is
  enough.
- `location.yaml` — the `ack_button` Location Request, an alternate trigger for Home Assistant
  clients, and its `external_components`. Needs `criotive_mqtt.yaml`, which owns the
  `google_location` sensor the button updates; the platform's `fetch_location` needs no module of
  its own.

### What each module publishes

ESPHome publishes an entity at `<topic_prefix>/<component>/<object_id>/state`. The **object_id is
the entity's `name:` in snake_case**: upper-case letters lowered, spaces turned into `_`, and every
character other than `a-z`, `0-9`, `-` and `_` replaced by `_` (ESPHome 2026.9.1,
`to_snake_case_char` / `to_sanitized_char` in `core/helpers.h`) — `"Chip Temp"` becomes `chip_temp`.
That object_id is the entity's wire name on the criotive platform. A `text_sensor` publishes under
the MQTT component `sensor`, not `text_sensor`. An `internal: true` entity publishes nothing.

| Module | `name:` | ESPHome domain (MQTT component) | object_id |
|---|---|---|---|
| `core.yaml` | Firmware Version | text_sensor (`sensor`) | `firmware_version` |
| `core.yaml` | Boots | sensor | `boots` |
| `wifi.yaml` | WiFi IP Address | text_sensor (`sensor`) | `wifi_ip_address` |
| `wifi.yaml` | WiFi Connected SSID | text_sensor (`sensor`) | `wifi_connected_ssid` |
| `wifi.yaml` | WiFi Connected BSSID | text_sensor (`sensor`) | `wifi_connected_bssid` |
| `wifi.yaml` | WiFi Mac Address | text_sensor (`sensor`) | `wifi_mac_address` |
| `wifi.yaml` | WiFi Signal Sensor | sensor | `wifi_signal_sensor` |
| `wifi_ap.yaml` | System Setup Network | text_sensor (`sensor`) | `system_setup_network` |
| `wifi_ap.yaml` | System WiFi Networks Version | sensor | `system_wifi_networks_version` |
| `wifi_ap.yaml` | System WiFi Switch Result | sensor | `system_wifi_switch_result` |
| `wifi_ap.yaml` | System Bluetooth Setup | sensor | `system_bluetooth_setup` |
| `ota.yaml` | OTA status | text_sensor (`sensor`) | `ota_status` |
| `ota.yaml` | System Rollback | button (`ack_button`) | `system_rollback` |
| `ota.yaml` | System Rollback Target | text_sensor (`sensor`) | `system_rollback_target` |
| `diagnostics.yaml` | Device Info | text_sensor (`sensor`) | `device_info` |
| `diagnostics.yaml` | Reset Reason | text_sensor (`sensor`) | `reset_reason` |
| `controls.yaml` | System Shutdown | button (`ack_button`) | `system_shutdown` |
| `controls.yaml` | System Restart | button (`ack_button`) | `system_restart` |
| `controls.yaml` | System Factory Reset | button (`ack_button`) | `system_factory_reset` |
| `location.yaml` | Location Request | button (`ack_button`) | `location_request` |
| `deep_sleep.yaml` | Stay Awake | switch | `stay_awake` |

`ciotcfg.yaml`, `criotive_mqtt.yaml`, `improv_serial.yaml`, `improv_ble.yaml` and the driver modules
(`ack_button`, `linear_motor`, `medeawiz`, `phone`, `tca8418`) publish no entity of their own.
`criotive_mqtt.yaml`'s `Google location` text sensor is internal; its result arrives as
`location_parameters` on `<topic_prefix>/telemetry`.

A device's own entity whose object_id equals one of these collides with it. Wi-Fi signal and boot
count are already published — a device does not need its own.

### Optional entity modules

Not drivers for hardware, but entity platforms that change how an entity behaves on the wire. Like
the hardware modules they declare only their `external_components` source, pinned to `${sdk_ref}`;
the entities themselves stay in the device's own config.

- **`ack_button.yaml` — a button that acknowledges its press on the state topic.** A stock ESPHome
  button is write-only: `mqtt_button.cpp` sets `SendDiscoveryConfig::state_topic = false` and the
  component never publishes, because Home Assistant models a button as a trigger with no state. The
  criotive platform disagrees — it binds a discovered component to its `state_topic` and confirms a
  command by reading telemetry back from it, so an awaited press on a stock button can only ever
  time out. **Import it when** the platform (or any consumer) needs to know a button press
  landed. Then declare buttons with `platform: ack_button` instead of `platform: template`:

  ```yaml
  button:
    - platform: ack_button
      name: "Abrir Solenoide"
      on_press:
        - then:
            - switch.turn_on: solenoide
  ```

  It is the stock button in every other respect. The schema, entity registration and the
  `button.press:` action all come from `esphome.components.button` unmodified, so every option a
  button accepts — `icon`, `device_class`, `entity_category`, `internal`, `disabled_by_default`,
  `qos`, `retain`, `availability`, `state_topic`, `command_topic` — works here too, and an ESPHome
  release that adds one adds it here on the same day. The only override is the MQTT companion class,
  swapped through the `mqtt_id` the button schema already declares.

  Four behaviours are worth knowing:

  - **Every press acknowledges**, not only one arriving on the command topic. A physical input
    firing `button.press:` and an automation pressing it publish the same `PRESS`, the way a switch
    publishes its state whatever moved it.
  - **The ack is published before the `on_press:` automations run**, because it happens in
    `press_action()` and `Button::press()` calls that first. An automation that blocks — or never
    returns — therefore cannot leave a press unacknowledged. This is ordering, not delivery:
    `publish()` queues the message and the client still has to reach the socket, so an automation
    that reboots or cuts power in the same loop iteration can still cut it off in flight. For those,
    keep the `- delay: 500ms` idiom `controls.yaml` uses in front of every shutdown and restart.
  - **The ack is not retained**, unlike every other MQTT entity's state. A press is an event, and a
    retained `PRESS` would be redelivered to every future subscriber, so each reconnect would read
    as a fresh press. An explicit `retain: true` still wins if a device wants the old behaviour.
  - **A config whose ack lands on its own subscription is rejected**, because MQTT has no no-local
    option: the broker would echo each ack back as a new press and the button would run forever.
    The defaults can never collide, so this only bites a device that overrides the topics — and it
    catches wildcards, not just equal strings, since `command_topic` is a subscription filter and
    `.../+` swallows an ack as surely as `.../state` does. Lambda topics are resolved on device and
    cannot be checked here.

  With no `mqtt:` in the config there is no companion and this is an ordinary button,
  indistinguishable from `platform: template`.

- **`linear_motor.yaml` — a DC linear actuator on an H-bridge, as a `switch`.** Open-loop: ON drives
  out, OFF drives back, each for its own time, then both outputs are driven together and it holds.
  **Import it when** a room moves a drawer, hatch or slot with the H Bridge module.

  ```yaml
  switch:
    - platform: linear_motor
      name: "Motor Linear da gaveta"
      id: motor_linear
      pin_a: ${slot_2_h_bridge_out_1}
      pin_b: ${slot_2_h_bridge_out_2}
      travel_time: 10s      # retract_time overrides it for the return stroke
  ```

  Three behaviours are worth knowing:

  - **Every command drives**, not only a change of state, so a reset can retract an actuator it
    already believes retracted. The repeat publishes nothing, because `Switch::publish_state`
    deduplicates — a re-drive is invisible to the platform.
  - **Reversing cancels the previous stroke's end-of-travel**, which would otherwise brake in the
    middle of the new movement.
  - **`restore_mode` defaults to `ALWAYS_OFF`**, so boot drives to the retracted end. Open-loop that
    is the only way to reach a known position.

  Use `linear_motor.is_moving` to hold a room reset open until the stroke has finished:

  ```yaml
  - wait_until:
      condition:
        not:
          linear_motor.is_moving: motor_linear
      timeout: 15s
  ```

  Not ESPHome's `hbridge` switch, which rests both outputs LOW, no-ops a repeated command and is
  `final`; nor a `time_based` cover, which the criotive platform maps to an opaque Object variable
  instead of a bindable `switch`.

  **The SDK holds itself to this.** `check-button-platform.sh` fails the build if any button in
  `modules/` or `hardware/` is visible to the platform — that is, not `internal: true` — and is not
  an `ack_button`. `controls.yaml` is the shape to copy: a visible `ack_button` in front of an
  `internal: true` action platform. The rule is not a ban on the `button:` key, because
  `platform: shutdown` / `restart` / `factory_reset` genuinely perform the reboot and
  the wipe that `ack_button` cannot; `internal: true` is what makes them invisible to the platform,
  and therefore exempt from having to answer it.

### Serial API — `serial_api.yaml`

- **The device's entities on a UART, no broker in the path.** Anything that opens a serial port can
  list, read and drive every entity the device exposes on MQTT — system controls included — and
  receives every state change as it happens. The protocol, for client developers, is in
  [`docs/serial-api.md`](docs/serial-api.md); enabling it and choosing the pins are in
  [`docs/serial-api-firmware.md`](docs/serial-api-firmware.md). **Import it when** a room is driven over a cable,
  alongside or instead of MQTT. It is opt-in: nothing changes for a device that does not import it.

  **The pins are required, with no default.** `serial_api_tx_pin` and `serial_api_rx_pin` have no
  pair that is free on every room: CAN takes GPIO3 on `hds_v1_1` and SW1 takes GPIO1. The board's
  USB port (`"1"`/`"3"`) belongs to `improv_serial.yaml`, so a device with `modules/required.yaml` uses
  a slot pair; without it, the port also needs SW1 disabled, no CAN and the logger's console off.
  `esphome config` rejects each conflict, in the component itself, so a room importing the module
  by URL is checked too.

  **Release note — no existing config breaks.** `check-contract-diff.sh` reports the two required
  substitutions as breaking, because `modules/` is one namespace; nothing imported the module before
  it existed.

### Optional hardware modules

A device imports one of these **only if it has that hardware** — they are drivers, not business
logic, and are not replaceable by standard switches. Each module declares **only** its own
`external_components` source (pinned to `${sdk_ref}`); it does **not** instantiate the component,
because the instance is inherently device-specific (I2C address, UART bus, which pins, key layout).
A device imports the module to make the driver available and then declares the instance in its own
private config. Each has a validate fixture under `tests/validate/` that instantiates it, so release
CI compiles the C++ at least once per release.

- **`tca8418.yaml` — TCA8418 I2C GPIO expander.** `TCA8418Component` extends
  `gpio_expander::CachedGpioExpander<uint32_t, 32>` and registers `TCA8418GPIOPin` as a real
  `GPIOPin`, adding 18 pins (ROW0–ROW7, COL0–COL9) over I2C that any component can use as a pin
  source — a `binary_sensor`/`switch` on `platform: gpio`, etc. A general capability, unrelated to
  ESPHome's native `matrix_keypad`/`key_collector` (those *scan* a keypad matrix; this *provides*
  pins). **Import it when** a board runs short on native GPIO. The
  component AUTO_LOADs `gpio_expander` and DEPENDS on `i2c`, so the device must also declare an
  `i2c:` bus. Instantiate `tca8418:` with the board's address, then reference a pin as
  `pin: {tca8418: <id>, number: 0-17, mode: {...}}`.
- **`medeawiz.yaml` — MedeaWiz Sprite 4K serial video-player driver.** Controls a Sprite (DV-S4)
  over its TTL serial port with a bespoke single-byte protocol (play file N, seek, volume,
  request position/duration, end-of-file feedback); no ESPHome-native equivalent exists. **Import
  it when** the device drives a MedeaWiz Sprite. DEPENDS on `uart`, so the device must declare a
  `uart:` bus **with a tx pin** (the Sprite receives commands on tx). Instantiate `medeawiz:` on
  that bus and use its actions (`medeawiz.play_file`, `medeawiz.seek`, …) and triggers
  (`on_file`, `on_end_of_file`).
- **`phone.yaml` — matrix-keypad "phone" keypad driver.** Scans a keypad matrix (or individual column
  buttons when no rows are given), debounces presses, tracks on/off-hook from an optional
  `binary_sensor`, and matches typed sequences against configured passwords, firing right/wrong
  triggers. No ESPHome-native component does this. **Import it when** the device drives a keypad
  "phone" device. Instantiate `phone:` with the concrete `rows`/`columns` pins (plain `GPIOPin`s — so
  they may be native GPIO **or** a `tca8418` expander pin), the `keys` layout (length must equal
  rows × columns), and any hook sensor / passwords / automations the device needs.

  **A password may be templatable.** `password:` accepts a lambda as well as a literal, and it is
  resolved on every submission — so `password: !lambda "return id(my_text).state;"` lets an operator
  change the code from a `text:` entity without a reflash, while a literal still compiles to a
  constant. A prop whose codes are configured from the platform wants the lambda form.

  **`phone.submit` / `phone.clear` drive it from outside the matrix.** `enter_keys` and `clear_keys`
  can only name keys on the phone's own matrix, so a prop whose enter button is a separate GPIO — or
  whose reset is driven by an automation — has no key to name. The two actions submit and clear the
  accumulated input directly; `phone.submit` ignores empty input, exactly as the enter key does.

  **`sequence_timeout: 0s` disables the timeout.** The default is `3s`, after which a part-typed
  sequence is validated and cleared on its own. A prop whose enter button drives `phone.submit`
  wants that off, or a player typing a long code slowly has it submitted out from under them
  mid-entry. `0s` means the input stands until it is submitted or cleared explicitly.

  **`max_length` bounds the input.** The default `0` is unlimited, which is fine for a keypad
  whose codes end at an enter key pressed promptly, and wrong for one left in a public room:
  without a cap the accumulated string grows for as long as someone keeps pressing and is
  republished on every press. Set it to the longest password and further keys are ignored
  rather than truncated, so overshooting by one does not turn an already-complete code into a
  failed one.

  **Prefer `on_no_match` to a per-password `on_password_wrong`.** The per-entry trigger fires once
  for **every** entry the input did not match, so with N passwords configured a single wrong code
  fires it N times — right when the passwords are independent locks, wrong when they are
  alternatives (one keypad, one code per colour). The component-level `on_no_match` fires exactly
  once per submission that matched nothing, which is what a single wrong-code effect should hang on.

### Hardware modules

A hardware module owns the platform component (`esp32:`) and the board's own I/O. Board and variant
are **concrete** — never a `${...}` board/variant substitution. The build **framework** is the one
esp32 field that varies per device, so it is the `framework_variant` substitution consumed inside the
board file's own `esp32.framework.type` (default `esp-idf`, declared in `core.yaml`). A device imports
exactly one hardware module. The ESP32-only scope excludes the `mr60bha2dev`, `r`, `esp12` and
`nodemcu32` boards.

| Module | board | variant | framework | board revision |
|---|---|---|---|---|
| `hds_v1_0.yaml` | `pico32` | `esp32` | `${framework_variant}` (default esp-idf) | v1.0 |
| `hds_v1_1.yaml` | `esp32dev` | `esp32` | `${framework_variant}` (default esp-idf) | v1.1 |

- `hds_v1_0.yaml` — CAN termination resistor on GPIO12.
- `hds_v1_1.yaml` — the CAN termination resistor on GPIO12, and the on-board SW1 button on GPIO1
  gated by the compile-time `hds_v1_1_sw1_enabled` flag (default `false`; see "SW1 / GPIO1" below).

**CAN termination — `can_resistor_status`.** `hds_v1_0` and `hds_v1_1` carry the CAN bus
termination resistor and own an optional `can_resistor_status` substitution (default `ALWAYS_ON`)
that sets its restore mode. Only the two endpoint nodes of a CAN segment should terminate; a node
wired mid-bus **must** override `can_resistor_status: ALWAYS_OFF`, or two terminators become three
and the bus is corrupted. The two v1 validate fixtures exercise both values — `hds_v1_0` at the
`ALWAYS_ON` default and `hds_v1_1` overriding to `ALWAYS_OFF`.

**OTA visual feedback / LED ownership.** If a hardware file has indicator LEDs it owns its own OTA
visual feedback and drives those LED ids itself — no module reaches into a hardware id. None of
these boards has indicator LEDs, so none ships OTA LED feedback and `ota.yaml` keeps no reference to
any hardware id.

#### Framework — ESP-IDF only

The SDK builds with **ESP-IDF** and nothing else: `components/sdk_boot`, which `core.yaml` always
loads, refuses a config whose framework is Arduino. Bootloader rollback (`enable_ota_rollback`, the
`#ifdef USE_ESP_IDF` watchdog and broker confirmation), TLS verification of the OTA download
(ESPHome's Arduino HTTP client never verifies) and every fixture assume it. `framework_variant` and
`ota_rollback` remain substitutions so existing configs that reference them keep resolving; their
defaults, `esp-idf` and `true`, are the only supported values.

#### SW1 / GPIO1 — gated by a compile-time flag

The v1.1 board has an on-board push button, **SW1**, on **GPIO1** — which is the ESP32's **U0TXD**
(primary UART TX). Configuring SW1 as a GPIO input takes GPIO1 away from the UART, so **the serial
console goes silent** on that board. Raising `logger_baud_rate` does **not** change that — SW1 owns
GPIO1 for as long as its `binary_sensor` exists, so the baud rate is not the opt-out. Because the
trade-off must be a deliberate choice, SW1 is wired in the board file behind a single flag,
**`hds_v1_1_sw1_enabled`** (default `false`), so the board stays **one YAML file** — the product
requirement is exactly one file per hardware.

The flag works through ESPHome's `!remove`: SW1 is declared with a stable `id: sw1_button`, and a
second `binary_sensor` item carries
`id: !remove '${"sw1_button" if hds_v1_1_sw1_enabled | string | lower in ["false", "0", ""] else false}'`.
The substitution pass expands substitutions inside a `!remove` value and evaluates the expression, so
a falsy flag makes the target resolve to `sw1_button` and SW1 (with its `on_click`) is dropped;
anything else resolves to the string `false`, which matches no id and is a no-op, so SW1 stays.

The comparison is against the **falsy spellings** rather than a truthiness test, because a
consumer's substitutions are frequently strings and a non-empty string is truthy. ESPHome's own
`-s key value` always yields a string, so a truthiness test made the flag impossible to set from the
command line — `-s hds_v1_1_sw1_enabled false` left SW1 enabled with no error. A YAML boolean
`false`, the string `"false"` (any case), `"0"` and `""` all disable SW1 now. It is a flag rather than a commented-out block because the SDK is consumed as a **remote git
package** — a device cannot edit or comment `hds_v1_1.yaml` at all, but it can set a substitution in
its own config.

Pick **one** in the device's own config:

| Goal | `hds_v1_1_sw1_enabled` | `logger_baud_rate` | `controls.yaml` |
|---|---|---|---|
| **criotive device** (`modules/required.yaml`) | `false` (default) | raised to `115200` by `improv_serial.yaml` | included |
| **the button instead of the USB console**, without `ciotcfg` | `true` | `0` (console off) | required |

- In the first row GPIO1 (U0TXD) stays on the USB console, which Wi-Fi setup over the cable needs. A
  short press of the button does nothing; restart and factory reset are on the platform and the
  dashboard.
- In the second row SW1 works and the console is off. `controls.yaml` is required because SW1's
  `on_click` presses `button_restart` on a short click and `button_factory` on longer holds, both owned
  by `controls.yaml` by id.

Both rows are covered by validate fixtures: `hds_v1_1.yaml` and `hds_v1_1_sw1.yaml`.

One footgun to know:

- **A mistyped flag name (or id) is a silent no-op** — the `!remove` matches nothing and SW1 stays
  enabled, with no error. Check the generated config if you expected the console back and it is still
  silent.

It is a **compile-time** choice: switching sides changes which firmware is built, so it needs a
**rebuild**, not live pin multiplexing. Do **not** work around the conflict by relocating SW1 to a
spare pin — a floating input can spuriously fire, and SW1's handlers press restart / factory-reset.
See the "serial console" note under
[Logging](#logging-is-off-in-production-by-default).

#### Slot pin tables — `slot_<n>_<module>_<signal>`

Each board file also carries a static table of **slot pin substitutions**. A board has a set of
numbered module slots; a pluggable module wired into a slot exposes named signals; and each
`slot_<n>_<module>_<signal>` substitution resolves that signal, for that module in that slot, to the
physical GPIO it lands on. Names are `lower_snake_case`. For example, a Double Relay wired into slot 3
uses `${slot_3_double_relay_relay_1}` for relay 1's pin; an Audio module's RX in slot 7 uses
`${slot_7_audio_rx}`. The expander modules' channels are the exception to "physical GPIO":
`slot_<n>_io_expander_keyscan_5x5_io1` … `io10` and `slot_4_io_expander_keyscan_10x8_io1` … `io18`
resolve to the TCA8418 pin each IO terminal is wired to — the module does not wire them in chip
order — so they go in the `number:` of a `tca8418:` pin, never in a native one. Only combinations that physically fit a board are listed, and each board's table
is board-specific — the same module in the same slot resolves to different pins on different boards.

The values are **static data**, transcribed from the board's slot/module definitions and cross-checked
against them; there is no generator, codegen step or regeneration procedure in this repository. Which
slot actually holds which module is the **consumer's** responsibility: the SDK never sees a device's
populated slot map, so it **cannot** validate that `slot_3_double_relay_*` is used on a board whose
slot 3 really holds a Double Relay. A tool that consumes an explicit populated slot map could enforce
that pairing; this SDK does not, so it becomes authoring discipline. `esphome config` still catches a
**mistyped** name (its `${...}` stays a literal
and fails the pin schema), which the `slot_pins_*` validate fixtures exercise — one substitution per
module type per board — but it cannot catch a *wrong-but-valid* slot choice.
