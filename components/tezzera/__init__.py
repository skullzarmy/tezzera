import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import button, smart_display, switch
from esphome.const import CONF_ID

DEPENDENCIES = ["smart_display"]

CONF_PAUSE_SWITCH = "pause_switch"
CONF_NEXT_BUTTON = "next_button"

tezzera_ns = cg.esphome_ns.namespace("tezzera")
TezzeraPlugin = tezzera_ns.class_("TezzeraPlugin", cg.Component)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(TezzeraPlugin),
        cv.Optional(CONF_PAUSE_SWITCH): cv.use_id(switch.Switch),
        cv.Optional(CONF_NEXT_BUTTON): cv.use_id(button.Button),
    }
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    if CONF_PAUSE_SWITCH in config:
        sw = await cg.get_variable(config[CONF_PAUSE_SWITCH])
        cg.add(var.set_pause_switch(sw))
    if CONF_NEXT_BUTTON in config:
        btn = await cg.get_variable(config[CONF_NEXT_BUTTON])
        cg.add(var.set_next_button(btn))
    await smart_display.register_plugin(var, __file__)
