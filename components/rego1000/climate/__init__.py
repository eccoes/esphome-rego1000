import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import climate
from esphome.components.sensor import Sensor
from esphome.components.canbus import CONF_CANBUS_ID, CanbusComponent
from esphome.const import CONF_ID, CONF_SENSOR_ID

DEPENDENCIES = ["canbus"]
AUTO_LOAD = ["rego1000", "climate"]

rego_ns = cg.esphome_ns.namespace("rego")
RegoClimate = rego_ns.class_("RegoClimate", climate.Climate, cg.Component)
RegoRoomAck = rego_ns.class_("RegoRoomAck", cg.Component)

ROOM = "redundant_room_sensor"

ROOM_SCHEMA = cv.Schema({
    cv.GenerateID(): cv.declare_id(RegoRoomAck),
    cv.Required("backup_sensor_id"): cv.use_id(Sensor),
    cv.Required("ack_variable"): cv.hex_int,
    cv.Optional("enable_writes", default=False): cv.boolean,
    cv.Optional("mode", default="average"): cv.one_of("average", "primary", lower=True),
    cv.Optional("timeout", default="180s"): cv.positive_time_period_milliseconds,
    cv.Optional("recovery_time", default="120s"): cv.positive_time_period_milliseconds,
    cv.Optional("recovery_samples", default=5): cv.int_range(min=2, max=100),
    cv.Optional("min_temperature", default=5): cv.float_,
    cv.Optional("max_temperature", default=35): cv.float_,
    cv.Optional("max_rate_per_min", default=2): cv.float_range(min=0, max=20),
}).extend(cv.COMPONENT_SCHEMA)

def validate_room(config):
    if ROOM in config:
        room = config[ROOM]
        if CONF_SENSOR_ID not in config:
            raise cv.Invalid("redundant_room_sensor requires sensor_id")
        if str(config[CONF_SENSOR_ID]) == str(room["backup_sensor_id"]):
            raise cv.Invalid("Primary and backup must be different sensor IDs")
        if room["min_temperature"] >= room["max_temperature"]:
            raise cv.Invalid("min_temperature must be below max_temperature")
        if room["timeout"].total_milliseconds < 10000:
            raise cv.Invalid("room sensor timeout must be at least 10s")
    return config

CONFIG_SCHEMA = cv.All(
    climate.climate_schema(RegoClimate)
    .extend(
        {
            cv.GenerateID(CONF_CANBUS_ID): cv.use_id(CanbusComponent),
            cv.Required("rego_setpoint_variable"): cv.hex_int,
            cv.Optional(CONF_SENSOR_ID): cv.use_id(Sensor),
            cv.Optional(ROOM): ROOM_SCHEMA,
            cv.Optional("poll_interval", default="10s"): cv.update_interval,
        }
    )
    .extend(cv.COMPONENT_SCHEMA),
    validate_room,
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await climate.register_climate(var, config)

    canbus_component = await cg.get_variable(config[CONF_CANBUS_ID])
    cg.add(var.set_canbus(canbus_component))
    cg.add(var.set_rego_variable(config["rego_setpoint_variable"]))
    cg.add(var.set_poll_interval(config["poll_interval"]))

    if CONF_SENSOR_ID in config:
        indoor_sensor = await cg.get_variable(config[CONF_SENSOR_ID])
        cg.add(var.set_indoor_sensor(indoor_sensor))

    if ROOM in config:
        room = config[ROOM]
        ack = cg.new_Pvariable(room[CONF_ID])
        await cg.register_component(ack, room)
        cg.add(ack.set_canbus(canbus_component))
        cg.add(ack.set_rego_variable(room["ack_variable"]))
        cg.add(ack.set_poll_interval(10000))
        backup = await cg.get_variable(room["backup_sensor_id"])
        cg.add(var.set_redundant_room(
            backup, ack, room["enable_writes"], room["mode"] == "average",
            room["timeout"], room["recovery_time"], room["recovery_samples"],
            room["min_temperature"], room["max_temperature"], room["max_rate_per_min"],
        ))
