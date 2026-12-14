import esphome.codegen as cg
from esphome.components import binary_sensor
import esphome.config_validation as cv
from esphome.const import DEVICE_CLASS_HEAT

from . import CONF_ROTH_RS_ID, RothRS

CONF_ZONE = "zone"
CONF_HEATING = "heating"

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_ROTH_RS_ID): cv.use_id(RothRS),
        cv.Required(CONF_ZONE): cv.int_range(min=1, max=65535),
        cv.Optional(CONF_HEATING): binary_sensor.binary_sensor_schema(
            device_class=DEVICE_CLASS_HEAT,
        ),
    }
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_ROTH_RS_ID])
    if conf := config.get(CONF_HEATING):
        sens = await binary_sensor.new_binary_sensor(conf)
        # Field 3 of a type-101 object: 1 while the zone is calling for heat.
        cg.add(hub.add_zone_binary_sensor(config[CONF_ZONE], 3, sens))
