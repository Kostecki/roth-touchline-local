import esphome.codegen as cg
from esphome.components import sensor
import esphome.config_validation as cv
from esphome.const import (
    CONF_BATTERY_LEVEL,
    CONF_HUMIDITY,
    CONF_TEMPERATURE,
    DEVICE_CLASS_BATTERY,
    DEVICE_CLASS_HUMIDITY,
    DEVICE_CLASS_TEMPERATURE,
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_MEASUREMENT,
    UNIT_CELSIUS,
    UNIT_PERCENT,
)

from . import CONF_ROTH_RS_ID, RothRS

CONF_ZONE = "zone"
CONF_SETPOINT = "setpoint"
CONF_SIGNAL = "signal"

# Field positions in a type-101 object, counted after "id,parent,101,".
FIELDS = {
    CONF_TEMPERATURE: (1, 0.1),
    CONF_SETPOINT: (2, 0.1),
    CONF_SIGNAL: (5, 1.0),  # probably RF signal %, not confirmed
    CONF_BATTERY_LEVEL: (6, 1.0),
    CONF_HUMIDITY: (9, 1.0),
}

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_ROTH_RS_ID): cv.use_id(RothRS),
        cv.Required(CONF_ZONE): cv.int_range(min=1, max=65535),
        cv.Optional(CONF_TEMPERATURE): sensor.sensor_schema(
            unit_of_measurement=UNIT_CELSIUS,
            accuracy_decimals=1,
            device_class=DEVICE_CLASS_TEMPERATURE,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_SETPOINT): sensor.sensor_schema(
            unit_of_measurement=UNIT_CELSIUS,
            accuracy_decimals=1,
            device_class=DEVICE_CLASS_TEMPERATURE,
            icon="mdi:thermostat",
        ),
        cv.Optional(CONF_HUMIDITY): sensor.sensor_schema(
            unit_of_measurement=UNIT_PERCENT,
            accuracy_decimals=0,
            device_class=DEVICE_CLASS_HUMIDITY,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_BATTERY_LEVEL): sensor.sensor_schema(
            unit_of_measurement=UNIT_PERCENT,
            accuracy_decimals=0,
            device_class=DEVICE_CLASS_BATTERY,
            state_class=STATE_CLASS_MEASUREMENT,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
        cv.Optional(CONF_SIGNAL): sensor.sensor_schema(
            unit_of_measurement=UNIT_PERCENT,
            accuracy_decimals=0,
            icon="mdi:signal",
            state_class=STATE_CLASS_MEASUREMENT,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_ROTH_RS_ID])
    for key, (field, scale) in FIELDS.items():
        if conf := config.get(key):
            sens = await sensor.new_sensor(conf)
            cg.add(hub.add_zone_sensor(config[CONF_ZONE], field, scale, sens))
