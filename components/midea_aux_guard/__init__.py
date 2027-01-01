"""ESPHome LAN controller for Midea V3 ACs."""

from pathlib import Path
import re

import esphome.codegen as cg
from esphome.components import binary_sensor, esp32, sensor, socket, text_sensor
import esphome.config_validation as cv
from esphome.const import CONF_ID, ENTITY_CATEGORY_DIAGNOSTIC, STATE_CLASS_MEASUREMENT
from esphome.core import CORE
from esphome.components.http_request.update import HttpRequestUpdate

DEPENDENCIES = ["esp32", "wifi"]
guard_ns = cg.esphome_ns.namespace("midea_aux_guard")
Guard = guard_ns.class_("Guard", cg.PollingComponent)


def AUTO_LOAD(config):
    components = ["sensor", "binary_sensor", "text_sensor"]
    if config.get("dashboard"):
        components.append("web_server_base")
    return components


def hex_credential(size):
    def validate(value):
        if not isinstance(value, str) or not re.fullmatch(rf"[0-9a-fA-F]{{{size}}}", value):
            raise cv.Invalid(f"Expected {size} hexadecimal characters in a quoted string.")
        return value

    return cv.sensitive(validate)


def device_id(value):
    value = str(value)
    if not re.fullmatch(r"[0-9]{1,15}", value) or not 0 < int(value) < 2**48:
        raise cv.Invalid("Expected a positive decimal 48-bit AC ID.")
    return value


PAIR = cv.Schema({
    cv.Required("token"): hex_credential(128),
    cv.Required("key"): hex_credential(64),
})
TEMP = sensor.sensor_schema(unit_of_measurement="°C", accuracy_decimals=1,
                            device_class="temperature", state_class=STATE_CLASS_MEASUREMENT)
ENTITIES = {
    cv.Required("device_id"): cv.sensitive(device_id),
    cv.Optional("power"): binary_sensor.binary_sensor_schema(),
    cv.Optional("aux_heating"): binary_sensor.binary_sensor_schema(),
    cv.Optional("room_temperature"): TEMP,
    cv.Optional("target_temperature"): TEMP,
    cv.Optional("last_aux_off"): text_sensor.text_sensor_schema(),
}
DEVICE = PAIR.extend({
    **ENTITIES,
    cv.Optional("additional_credentials", default=[]): cv.All(cv.ensure_list(PAIR), cv.Length(max=3)),
})
COUNT = sensor.sensor_schema(accuracy_decimals=0, entity_category=ENTITY_CATEGORY_DIAGNOSTIC)


def validate(config):
    if config["dashboard"] != ("firmware_update" in config):
        raise cv.Invalid("The dashboard requires its own HTTP firmware update entity.")
    entries = config["monitors"] if config["dashboard"] else config["devices"]
    if config["dashboard"] and config["devices"]:
        raise cv.Invalid("Dashboard mode uses board profiles. Use monitors for entities.")
    if not config["dashboard"] and (not entries or config["monitors"]):
        raise cv.Invalid("Provide devices with credentials, or enable the dashboard.")
    if len({int(d["device_id"]) for d in entries}) != len(entries):
        raise cv.Invalid("Each AC ID may appear only once.")
    socket.consume_sockets(8 if config["dashboard"] else len(entries), "midea_aux_guard")(config)
    socket.consume_sockets(1, "midea_aux_guard", socket.SocketType.UDP)(config)
    if config["dashboard"]:
        from esphome.components import web_server_base
        web_server_base.consume_captive_dns_sockets(config, "guard_setup")
        socket.consume_sockets(1, "guard_cloud")(config)
    return config


CONFIG_SCHEMA = cv.All(
    cv.Schema({
        cv.GenerateID(): cv.declare_id(Guard),
        cv.Optional("dashboard", default=False): cv.boolean,
        cv.Optional("firmware_update"): cv.use_id(HttpRequestUpdate),
        cv.Optional("devices", default=[]): cv.All(cv.ensure_list(DEVICE), cv.Length(max=8)),
        cv.Optional("monitors", default=[]): cv.All(cv.ensure_list(cv.Schema(ENTITIES)), cv.Length(max=8)),
        cv.Optional("online"): COUNT,
        cv.Optional("confirmed_shutoffs"): COUNT,
    }).extend(cv.polling_component_schema("5s")),
    validate,
)


def add_dashboard():
    if not CORE.using_toolchain_esp_idf:
        raise cv.Invalid("The dashboard requires the native ESP-IDF toolchain.")
    from esphome.components import wifi
    wifi.request_wifi_scan_results()
    wifi.request_wifi_scan_results_lock()
    esp32.request_tls()
    esp32.require_full_certificate_bundle()
    esp32.require_mbedtls_sha512()
    esp32.include_builtin_idf_component("esp_http_client")
    esp32.include_builtin_idf_component("esp_driver_tsens")
    # Compile the runtime provider without encrypting ESPHome's default NVS.
    esp32.include_builtin_idf_component("nvs_sec_provider")
    esp32.add_idf_sdkconfig_option("CONFIG_MBEDTLS_CIPHER_MODE_XTS", True)
    esp32.add_idf_sdkconfig_option("CONFIG_NVS_FLASH_VERIFY_ERASE", True)
    esp32.add_idf_sdkconfig_option("CONFIG_ESP_WIFI_NVS_ENABLED", False)
    esp32.add_idf_sdkconfig_option("CONFIG_MBEDTLS_HAVE_TIME_DATE", True)
    cg.add_define("USE_AUX_GUARD_DASHBOARD")
    root = Path(__file__).resolve().parents[2] / "main"
    for page in ("join.html.gz", "enroll.html.gz", "status.html.gz"):
        if not (root / page).is_file():
            raise cv.Invalid("Run python tools/prepare_web.py before compiling the dashboard.")
        esp32.add_extra_build_file(page, root / page)
        esp32.add_src_cmake(f'target_add_binary_data(${{COMPONENT_LIB}} "${{PROJECT_DIR}}/{page}" BINARY)')


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    esp32.require_vfs_select()
    esp32.include_builtin_idf_component("esp_pm")
    esp32.add_idf_sdkconfig_option("CONFIG_MBEDTLS_MD5_C", True)
    if config["dashboard"]:
        add_dashboard()
        updater = await cg.get_variable(config["firmware_update"])
        cg.add(var.set_firmware_update(updater))
    if "online" in config:
        cg.add(var.set_online(await sensor.new_sensor(config["online"])))
    if "confirmed_shutoffs" in config:
        cg.add(var.set_confirmed_shutoffs(await sensor.new_sensor(config["confirmed_shutoffs"])))
    for item in config["devices"] + config["monitors"]:
        ac_id = int(item["device_id"])
        if "token" in item:
            pairs = [item, *item["additional_credentials"]]
            raw = b"".join(bytes.fromhex(p["token"] + p["key"]) for p in pairs)
            data = cg.shared_progmem_array("guard_credentials", cg.uint8, list(raw))
            cg.add(var.add_device(ac_id, data, len(pairs)))
        for key, make in (
            ("power", binary_sensor.new_binary_sensor),
            ("aux_heating", binary_sensor.new_binary_sensor),
            ("room_temperature", sensor.new_sensor),
            ("target_temperature", sensor.new_sensor),
            ("last_aux_off", text_sensor.new_text_sensor),
        ):
            if key in item:
                cg.add(getattr(var, f"set_{key}")(ac_id, await make(item[key])))
