import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import fan, number, select, sensor, uart
from esphome.const import (
    CONF_ID,
    DEVICE_CLASS_DURATION,
    DEVICE_CLASS_HUMIDITY,
    DEVICE_CLASS_TEMPERATURE,
    DEVICE_CLASS_VOLUME_FLOW_RATE,
    STATE_CLASS_MEASUREMENT,
    UNIT_CELSIUS,
    UNIT_PERCENT,
)

DEPENDENCIES = ["uart"]
AUTO_LOAD = ["sensor", "select", "number", "fan"]

UNIT_CUBIC_FEET_PER_MINUTE = "ft³/min"

CONF_UART_ERV = "uart_erv"
CONF_UART_WALL = "uart_wall"

CONF_WALL_TEMPERATURE = "wall_temperature"
CONF_WALL_HUMIDITY = "wall_humidity"
CONF_ERV_TEMPERATURE = "erv_temperature"
CONF_SUPPLY_CFM = "supply_cfm"
CONF_EXHAUST_CFM = "exhaust_cfm"
CONF_FILTER_REMAINING_DAYS = "filter_remaining_days"
CONF_FILTER_LIFE = "filter_life"

CONF_MODE_SELECT = "mode_select"
CONF_HUMIDITY_CONTROL = "humidity_control"
CONF_FAN_SPEED = "fan_speed"
CONF_INTERMITTENT_MINUTES = "intermittent_minutes"
CONF_HUMIDITY_SETPOINT = "humidity_setpoint"
CONF_TURBO_HOURS = "turbo_hours"
CONF_FAN = "fan"

# Same order and names as the select options the ERV's modes map to (see MODE_OPTIONS in the C++).
MODE_OPTIONS = [
    "Standby (OFF)",
    "Intermittent (Timer)",
    "Continuous (LOW)",
    "Continuous (MED)",
    "Continuous (HIGH)",
    "Turbo / Override",
    "SMART / Auto",
    "Away",
]
HUMIDITY_OPTIONS = ["Off", "Dehumidify", "Humidistat"]
# Must match FAN_PRESETS in the C++. "auto" is what Matter bridges map to the Auto fan mode.
FAN_PRESETS = ["auto", "intermittent", "away", "turbo"]

broan_proxy_ns = cg.esphome_ns.namespace("broan_erv_proxy")
BroanErvProxy = broan_proxy_ns.class_("BroanErvProxy", cg.Component)
ErvSelect = broan_proxy_ns.class_("ErvSelect", select.Select)
ErvNumber = broan_proxy_ns.class_("ErvNumber", number.Number)
ErvFan = broan_proxy_ns.class_("ErvFan", fan.Fan)
ErvControl = broan_proxy_ns.enum("ErvControl", is_class=True)

# config key -> (ErvControl value, min, max, step) for the numbers
NUMBERS = {
    CONF_FAN_SPEED: ("FAN_SPEED", 1, 3, 1),
    CONF_INTERMITTENT_MINUTES: ("INTERMITTENT_MINUTES", 10, 55, 1),
    CONF_HUMIDITY_SETPOINT: ("HUMIDITY_SETPOINT", 20, 60, 1),
    CONF_TURBO_HOURS: ("TURBO_HOURS", 1, 4, 1),
}
NUMBER_SETTERS = {
    CONF_FAN_SPEED: "set_fan_speed_number",
    CONF_INTERMITTENT_MINUTES: "set_intermittent_minutes_number",
    CONF_HUMIDITY_SETPOINT: "set_humidity_setpoint_number",
    CONF_TURBO_HOURS: "set_turbo_hours_number",
}

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(BroanErvProxy),
        cv.Required(CONF_UART_ERV): cv.use_id(uart.UARTComponent),
        cv.Required(CONF_UART_WALL): cv.use_id(uart.UARTComponent),
        cv.Optional(CONF_WALL_TEMPERATURE): sensor.sensor_schema(
            unit_of_measurement=UNIT_CELSIUS,
            accuracy_decimals=1,
            device_class=DEVICE_CLASS_TEMPERATURE,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_WALL_HUMIDITY): sensor.sensor_schema(
            unit_of_measurement=UNIT_PERCENT,
            accuracy_decimals=1,
            device_class=DEVICE_CLASS_HUMIDITY,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_ERV_TEMPERATURE): sensor.sensor_schema(
            unit_of_measurement=UNIT_CELSIUS,
            accuracy_decimals=1,
            device_class=DEVICE_CLASS_TEMPERATURE,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_SUPPLY_CFM): sensor.sensor_schema(
            unit_of_measurement=UNIT_CUBIC_FEET_PER_MINUTE,
            accuracy_decimals=1,
            device_class=DEVICE_CLASS_VOLUME_FLOW_RATE,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_EXHAUST_CFM): sensor.sensor_schema(
            unit_of_measurement=UNIT_CUBIC_FEET_PER_MINUTE,
            accuracy_decimals=1,
            device_class=DEVICE_CLASS_VOLUME_FLOW_RATE,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_FILTER_REMAINING_DAYS): sensor.sensor_schema(
            unit_of_measurement="d",
            accuracy_decimals=1,
            device_class=DEVICE_CLASS_DURATION,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_FILTER_LIFE): sensor.sensor_schema(
            unit_of_measurement=UNIT_PERCENT,
            accuracy_decimals=0,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_FAN): fan.fan_schema(ErvFan, icon="mdi:hvac", default_restore_mode="NO_RESTORE"),
        cv.Optional(CONF_MODE_SELECT): select.select_schema(ErvSelect, icon="mdi:hvac"),
        cv.Optional(CONF_HUMIDITY_CONTROL): select.select_schema(ErvSelect, icon="mdi:water-percent-alert"),
        cv.Optional(CONF_FAN_SPEED): number.number_schema(ErvNumber, icon="mdi:fan"),
        cv.Optional(CONF_INTERMITTENT_MINUTES): number.number_schema(ErvNumber, unit_of_measurement="min/hr"),
        cv.Optional(CONF_HUMIDITY_SETPOINT): number.number_schema(ErvNumber, unit_of_measurement=UNIT_PERCENT),
        cv.Optional(CONF_TURBO_HOURS): number.number_schema(
            ErvNumber, icon="mdi:timer-outline", unit_of_measurement="h"
        ),
    }
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)

    uart_erv = await cg.get_variable(config[CONF_UART_ERV])
    uart_wall = await cg.get_variable(config[CONF_UART_WALL])
    cg.add(var.set_uart_erv(uart_erv))
    cg.add(var.set_uart_wall(uart_wall))

    if CONF_WALL_TEMPERATURE in config:
        sens = await sensor.new_sensor(config[CONF_WALL_TEMPERATURE])
        cg.add(var.set_wall_temp_sensor(sens))

    if CONF_WALL_HUMIDITY in config:
        sens = await sensor.new_sensor(config[CONF_WALL_HUMIDITY])
        cg.add(var.set_wall_humidity_sensor(sens))

    if CONF_ERV_TEMPERATURE in config:
        sens = await sensor.new_sensor(config[CONF_ERV_TEMPERATURE])
        cg.add(var.set_erv_temp_sensor(sens))

    if CONF_SUPPLY_CFM in config:
        sens = await sensor.new_sensor(config[CONF_SUPPLY_CFM])
        cg.add(var.set_supply_cfm_sensor(sens))

    if CONF_EXHAUST_CFM in config:
        sens = await sensor.new_sensor(config[CONF_EXHAUST_CFM])
        cg.add(var.set_exhaust_cfm_sensor(sens))

    if CONF_FILTER_REMAINING_DAYS in config:
        sens = await sensor.new_sensor(config[CONF_FILTER_REMAINING_DAYS])
        cg.add(var.set_filter_days_sensor(sens))

    if CONF_FILTER_LIFE in config:
        sens = await sensor.new_sensor(config[CONF_FILTER_LIFE])
        cg.add(var.set_filter_life_sensor(sens))

    if CONF_FAN in config:
        erv_fan = await fan.new_fan(config[CONF_FAN])
        fan.set_preset_modes(erv_fan, FAN_PRESETS)
        cg.add(erv_fan.set_parent(var))
        cg.add(var.set_fan(erv_fan))

    if CONF_MODE_SELECT in config:
        sel = await select.new_select(config[CONF_MODE_SELECT], options=MODE_OPTIONS)
        cg.add(sel.set_parent(var, ErvControl.MODE))
        cg.add(var.set_mode_select(sel))

    if CONF_HUMIDITY_CONTROL in config:
        sel = await select.new_select(config[CONF_HUMIDITY_CONTROL], options=HUMIDITY_OPTIONS)
        cg.add(sel.set_parent(var, ErvControl.HUMIDITY_CONTROL))
        cg.add(var.set_humidity_control_select(sel))

    for key, (what, lo, hi, step) in NUMBERS.items():
        if key in config:
            num = await number.new_number(config[key], min_value=lo, max_value=hi, step=step)
            cg.add(num.set_parent(var, getattr(ErvControl, what)))
            cg.add(getattr(var, NUMBER_SETTERS[key])(num))
