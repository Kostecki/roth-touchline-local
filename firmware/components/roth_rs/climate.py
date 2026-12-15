"""Thermostat entity for one Roth zone, read from and written to the bus."""

import esphome.codegen as cg
from esphome.components import climate
import esphome.config_validation as cv

from . import CONF_ROTH_RS_ID, RothRS, roth_rs_ns

DEPENDENCIES = ["roth_rs"]

CONF_ZONE = "zone"

RothClimate = roth_rs_ns.class_("RothClimate", climate.Climate, cg.Parented.template(RothRS))

CONFIG_SCHEMA = climate.climate_schema(RothClimate).extend(
    {
        cv.GenerateID(CONF_ROTH_RS_ID): cv.use_id(RothRS),
        cv.Required(CONF_ZONE): cv.uint16_t,
    }
)


async def to_code(config):
    var = await climate.new_climate(config)
    await cg.register_parented(var, config[CONF_ROTH_RS_ID])
    cg.add(var.set_zone(config[CONF_ZONE]))
    parent = await cg.get_variable(config[CONF_ROTH_RS_ID])
    cg.add(parent.add_climate(var))
