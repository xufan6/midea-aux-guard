"""LAN-only Midea AC guard, with optional standalone S3 provisioning services."""

from pathlib import Path

import esphome.codegen as cg
from esphome.components import esp32, sensor, socket
import esphome.config_validation as cv
import esphome.final_validate as fv
from esphome.const import CONF_ID, ENTITY_CATEGORY_DIAGNOSTIC, STATE_CLASS_MEASUREMENT
from esphome.core import CORE

DEPENDENCIES = ["esp32"]
AUTO_LOAD = ["sensor"]
guard_ns = cg.esphome_ns.namespace("midea_aux_guard")
Guard = guard_ns.class_("Guard", cg.PollingComponent)

CONF_STANDALONE = "standalone"
CONF_ONLINE = "online"
CONF_CONFIRMED = "confirmed_shutoffs"

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(Guard),
        cv.Optional(CONF_STANDALONE, default=False): cv.boolean,
        cv.Optional(CONF_ONLINE): sensor.sensor_schema(
            accuracy_decimals=0, entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_CONFIRMED): sensor.sensor_schema(
            accuracy_decimals=0, entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
    }
).extend(cv.polling_component_schema("5s"))


def validate(config):
    if not CORE.using_toolchain_esp_idf:
        raise cv.Invalid("Use the native esp-idf toolchain.")
    full = fv.full_config.get()
    if config[CONF_STANDALONE]:
        if esp32.get_esp32_variant() != esp32.VARIANT_ESP32S3 or full["esp32"]["flash_size"] != "4MB":
            raise cv.Invalid("Standalone mode requires an ESP32-S3 with 4 MB flash.")
        layout = full["esp32"].get("partitions")
        reference = Path(__file__).resolve().parents[2] / "partitions.csv"
        if not layout or not reference.is_file() or Path(layout).read_text() != reference.read_text():
            raise cv.Invalid("Use the Aux Guard partitions.csv to preserve settings and OTA slots.")
        if "project" not in full["esphome"]:
            raise cv.Invalid("Specify the firmware version under esphome.project.")
        if CORE.name != "midea_aux_guard":
            raise cv.Invalid("Standalone OTA requires the midea_aux_guard application name.")
        for key in ("wifi", "ethernet", "web_server", "ota", "logger", "safe_mode"):
            if key in full:
                raise cv.Invalid(f"Standalone Aux Guard owns the {key} service.")
    elif "wifi" not in full:
        raise cv.Invalid("Provide ESPHome Wi-Fi or select standalone mode.")
    # Eight V3 connections and one UDP discovery socket. Account for other
    # ESPHome components in shared mode instead of forcing a global limit.
    socket.consume_sockets(8, "midea_aux_guard")(config)
    socket.consume_sockets(1, "midea_aux_guard", socket.SocketType.UDP)(config)
    if config[CONF_STANDALONE]:
        # Two HTTP servers, their control sockets and OTA discovery.
        socket.consume_sockets(6, "guard_services")(config)
        socket.consume_sockets(2, "guard_services", socket.SocketType.TCP_LISTEN)(config)
        socket.consume_sockets(3, "guard_services", socket.SocketType.UDP)(config)
    return config


FINAL_VALIDATE_SCHEMA = validate


def add_standalone():
    # Only the full application needs the setup UI, USB and update servers.
    esp32.request_wifi(ap=True)
    esp32.request_tls()
    esp32.require_mbedtls_tls_server()
    esp32.require_full_certificate_bundle()
    esp32.require_mbedtls_sha512()
    esp32.require_vfs_termios()
    root = Path(__file__).resolve().parents[2] / "main"
    pages = ("join.html", "enroll.html", "status.html")
    for name in (*pages, "main.cpp", "portal.inc", "update.inc", "cloud_client.h",
                 "ota_identity.h", "portal_helpers.h", "reset_button.h"):
        if not (root / name).is_file():
            raise cv.Invalid("Run python tools/prepare_web.py in the Aux Guard repository first.")
        esp32.add_extra_build_file(f"guard/{name}", root / name)
    esp32.add_src_cmake(
        'set(GUARD_DIR "${PROJECT_DIR}/guard")\n'
        'target_sources(${COMPONENT_LIB} PRIVATE "${GUARD_DIR}/main.cpp")\n'
        'target_include_directories(${COMPONENT_LIB} PRIVATE '
        '"${CMAKE_CURRENT_SOURCE_DIR}/esphome/components/midea_aux_guard")\n'
        'target_compile_definitions(${COMPONENT_LIB} PRIVATE AUX_GUARD_ESPHOME)\n'
        + "\n".join(
            f'target_add_binary_data(${{COMPONENT_LIB}} "${{GUARD_DIR}}/{page}" TEXT)'
            for page in pages
        )
    )
    for component in ("app_update", "esp_driver_gpio", "esp_driver_tsens",
                      "esp_driver_usb_serial_jtag", "esp_https_server", "esp_http_client",
                      "esp_http_server", "esp_pm", "esp_wifi"):
        esp32.include_builtin_idf_component(component)
    for option in ("LWIP_DHCPS", "ESP_HTTPS_SERVER_ENABLE", "MBEDTLS_X509_CREATE_C",
                   "MBEDTLS_X509_CRT_WRITE_C", "MBEDTLS_CERTIFICATE_BUNDLE",
                   "MBEDTLS_SSL_PROTO_TLS1_2", "MBEDTLS_HAVE_TIME_DATE",
                   "APP_PROJECT_VER_FROM_CONFIG", "BOOTLOADER_APP_ROLLBACK_ENABLE"):
        esp32.add_idf_sdkconfig_option(f"CONFIG_{option}", True)
    esp32.add_idf_sdkconfig_option("CONFIG_APP_PROJECT_VER", CORE.config["esphome"]["project"]["version"])
    # Let the application verify its saved configuration and workers before accepting an OTA.
    cg.add_define("USE_OTA_ROLLBACK")
    cg.add_define("USE_AUX_GUARD_STANDALONE")


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    esp32.require_vfs_select()
    esp32.add_idf_sdkconfig_option("CONFIG_MBEDTLS_MD5_C", True)
    if config[CONF_STANDALONE]:
        add_standalone()
    if CONF_ONLINE in config:
        cg.add(var.set_online(await sensor.new_sensor(config[CONF_ONLINE])))
    if CONF_CONFIRMED in config:
        cg.add(var.set_confirmed_shutoffs(await sensor.new_sensor(config[CONF_CONFIRMED])))
