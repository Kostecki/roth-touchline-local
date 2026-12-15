"""Roth Touchline SL / TECH RS bus decoder, with optional internet-module emulation.

Reads the controller -> module line (RJ12 pin 3), checks each frame's CRC,
reassembles the controller's ASCII messages and hands zone state (LISTWY
type-101 objects) to the sensor and binary_sensor platforms.

With `tx_pin` it answers the controller as the internet module, in place of the
Roth WiFi module, through an open-collector stage on RJ12 pin 1 (GPIO high pulls
the line low). The pin is held low (line released) except while a frame goes out.
It does so from boot, unless `emulate_module` adds a switch for it (off at boot):
only for testing next to a Roth WiFi module on the same bus.
Protocol notes: planning/roth-project-notes.md (private) and tools/rs_decode.py.
"""

from esphome import pins
import esphome.codegen as cg
from esphome.components import switch, uart
import esphome.components.sensor as esp_sensor  # not `sensor`: our own sensor.py would shadow it
import esphome.config_validation as cv
from esphome.const import (
    CONF_ID,
    ENTITY_CATEGORY_CONFIG,
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_TOTAL_INCREASING,
)

DEPENDENCIES = ["uart"]
AUTO_LOAD = ["sensor", "binary_sensor", "switch", "climate"]

CONF_ROTH_RS_ID = "roth_rs_id"
CONF_FRAMES = "frames"
CONF_CRC_ERRORS = "crc_errors"
CONF_TX_PIN = "tx_pin"
CONF_EMULATE_MODULE = "emulate_module"

roth_rs_ns = cg.esphome_ns.namespace("roth_rs")
RothRS = roth_rs_ns.class_("RothRS", cg.PollingComponent, uart.UARTDevice)
EmulateSwitch = roth_rs_ns.class_("EmulateSwitch", switch.Switch, cg.Parented.template(RothRS))

_COUNTER_SCHEMA = esp_sensor.sensor_schema(
    accuracy_decimals=0,
    state_class=STATE_CLASS_TOTAL_INCREASING,
    entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
)

CONFIG_SCHEMA = (
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(RothRS),
            cv.Optional(CONF_FRAMES): _COUNTER_SCHEMA.extend(
                {cv.Optional("icon", default="mdi:counter"): cv.icon}
            ),
            cv.Optional(CONF_CRC_ERRORS): _COUNTER_SCHEMA.extend(
                {cv.Optional("icon", default="mdi:alert-circle-outline"): cv.icon}
            ),
            # Not in the uart's own config: a UART TX pin idles high, which would switch the
            # transistor on and hold the bus low. The component attaches it only per frame.
            cv.Optional(CONF_TX_PIN): pins.internal_gpio_output_pin_number,
            cv.Optional(CONF_EMULATE_MODULE): switch.switch_schema(
                EmulateSwitch,
                icon="mdi:swap-horizontal",
                entity_category=ENTITY_CATEGORY_CONFIG,
                default_restore_mode="ALWAYS_OFF",
            ),
        }
    )
    .extend(cv.polling_component_schema("60s"))
    .extend(uart.UART_DEVICE_SCHEMA)
)

FINAL_VALIDATE_SCHEMA = uart.final_validate_device_schema(
    "roth_rs", baud_rate=9600, require_rx=True
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await uart.register_uart_device(var, config)
    if conf := config.get(CONF_FRAMES):
        cg.add(var.set_frames_sensor(await esp_sensor.new_sensor(conf)))
    if conf := config.get(CONF_CRC_ERRORS):
        cg.add(var.set_crc_errors_sensor(await esp_sensor.new_sensor(conf)))
    if CONF_TX_PIN in config:
        cg.add(var.set_tx_pin(config[CONF_TX_PIN]))
    if conf := config.get(CONF_EMULATE_MODULE):
        sw = await switch.new_switch(conf)
        await cg.register_parented(sw, var)
    elif CONF_TX_PIN in config:
        cg.add(var.set_emulate_at_boot(True))
