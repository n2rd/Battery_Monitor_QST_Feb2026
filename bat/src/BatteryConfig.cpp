#include "BatteryConfig.h"
#include "Configuration.h"
#include "FactoryDefaults.h"
#include "UserConfig.h"
#include "NVRAMStorage.h"
#include <Arduino.h>
#include <Adafruit_LittleFS.h>
#include <InternalFileSystem.h>
#include <ArduinoJson.h>
#include <math.h>
#include <string.h>

#if DEBUG > 0
  #include <Adafruit_TinyUSB.h>
#endif

// Anything UserConfig.h leaves out falls through to the factory value.
#ifndef USER_BAT_NAME
  #define USER_BAT_NAME           FACTORY_BAT_NAME
#endif
#ifndef USER_DESCRIPTION
  #define USER_DESCRIPTION        FACTORY_DESCRIPTION
#endif
#ifndef USER_PIN
  #define USER_PIN                FACTORY_PIN
#endif
#ifndef USER_RATED_AH
  #define USER_RATED_AH           FACTORY_RATED_AH
#endif
#ifndef USER_I_QUIT_AMPS
  #define USER_I_QUIT_AMPS        FACTORY_I_QUIT_AMPS
#endif
#ifndef USER_MAX_CURRENT_AMPS
  #define USER_MAX_CURRENT_AMPS   FACTORY_MAX_CURRENT_AMPS
#endif
#ifndef USER_SHUNT_OHMS
  #define USER_SHUNT_OHMS         FACTORY_SHUNT_OHMS
#endif
#ifndef USER_WAKE_SEC
  #define USER_WAKE_SEC           FACTORY_WAKE_SEC
#endif
#ifndef USER_STARTUP_WAKE_SEC
  #define USER_STARTUP_WAKE_SEC   FACTORY_STARTUP_WAKE_SEC
#endif
#ifndef USER_RELAX_WINDOW_SEC
  #define USER_RELAX_WINDOW_SEC   FACTORY_RELAX_WINDOW_SEC
#endif
#ifndef USER_RELAX_SAMPLES
  #define USER_RELAX_SAMPLES      FACTORY_RELAX_SAMPLES
#endif
#ifndef USER_HIGH_VOLTAGE
  #define USER_HIGH_VOLTAGE       FACTORY_HIGH_VOLTAGE
#endif
#ifndef USER_LOW_VOLTAGE
  #define USER_LOW_VOLTAGE        FACTORY_LOW_VOLTAGE
#endif
#ifndef USER_FCC_OVERSHOOT_MAX
  #define USER_FCC_OVERSHOOT_MAX  FACTORY_FCC_OVERSHOOT_MAX
#endif
#ifndef USER_FCC_UNDERSHOOT_MAX
  #define USER_FCC_UNDERSHOOT_MAX FACTORY_FCC_UNDERSHOOT_MAX
#endif
#ifndef USER_LEARN_ON_CHARGE
  #define USER_LEARN_ON_CHARGE    FACTORY_LEARN_ON_CHARGE
#endif
#ifndef USER_OCV_SOC_TABLE
  #define USER_OCV_SOC_TABLE      FACTORY_OCV_SOC_TABLE
#endif

BatteryConfig g_config;

// The compile-time values this gauge last saw, stored next to the active settings.
// A compiled value that differs from this copy was edited by the user since.
static BatteryConfig s_seen;

static const char CONFIG_FILE[]     = "/gauge_config.json";
static const char OLD_CONFIG_FILE[] = "/battery_config.json";  // earlier firmware

// ---- numeric settings, so load, save and compare share one list ----

struct FloatField { const char* key; float BatteryConfig::*member; };
struct IntField   { const char* key; int   BatteryConfig::*member; };

static const FloatField FLOAT_FIELDS[] = {
    {"rated_ah",       &BatteryConfig::rated_ah},
    {"i_quit",         &BatteryConfig::i_quit},
    {"max_amps",       &BatteryConfig::max_current_amps},
    {"shunt_ohms",     &BatteryConfig::shunt_resistance_ohms},
    {"v_high",         &BatteryConfig::high_voltage_threshold},
    {"v_low",          &BatteryConfig::low_voltage_threshold},
    {"fcc_over_max",   &BatteryConfig::fcc_overshoot_max_factor},
    {"fcc_under_max",  &BatteryConfig::fcc_undershoot_max_factor},
};

static const IntField INT_FIELDS[] = {
    {"wake_s",         &BatteryConfig::wake_time},
    {"startup_wake_s", &BatteryConfig::startup_wake_seconds},
    {"relax_window_s", &BatteryConfig::relaxation_window_seconds},
    {"relax_samples",  &BatteryConfig::relaxation_samples},
    {"learn_charge",   &BatteryConfig::learn_on_charge},
};

// ---- compile-time layers ----

static void setTable(BatteryConfig& cfg, const OCV_SOC_Point* table, int n) {
    memset(cfg.ocv_soc_table, 0, sizeof(cfg.ocv_soc_table));
    memcpy(cfg.ocv_soc_table, table, n * sizeof(OCV_SOC_Point));
    cfg.ocv_soc_table_size = n;
}

#define FILL_CONFIG(cfg, LAYER)                                               \
    do {                                                                      \
        static const OCV_SOC_Point table[] = { LAYER##_OCV_SOC_TABLE };       \
        static_assert(sizeof(table) / sizeof(table[0]) <= MAX_OCV_TABLE_SIZE, \
                      #LAYER "_OCV_SOC_TABLE has too many points");           \
        memset(&(cfg), 0, sizeof(cfg));                                       \
        strlcpy((cfg).bat_name, LAYER##_BAT_NAME, sizeof((cfg).bat_name));    \
        strlcpy((cfg).description, LAYER##_DESCRIPTION,                       \
                sizeof((cfg).description));                                   \
        (cfg).pin                       = LAYER##_PIN;                        \
        (cfg).rated_ah                  = LAYER##_RATED_AH;                   \
        (cfg).i_quit                    = LAYER##_I_QUIT_AMPS;                \
        (cfg).max_current_amps          = LAYER##_MAX_CURRENT_AMPS;           \
        (cfg).shunt_resistance_ohms     = LAYER##_SHUNT_OHMS;                 \
        (cfg).wake_time                 = LAYER##_WAKE_SEC;                   \
        (cfg).startup_wake_seconds      = LAYER##_STARTUP_WAKE_SEC;           \
        (cfg).relaxation_window_seconds = LAYER##_RELAX_WINDOW_SEC;           \
        (cfg).relaxation_samples        = LAYER##_RELAX_SAMPLES;              \
        (cfg).high_voltage_threshold    = LAYER##_HIGH_VOLTAGE;               \
        (cfg).low_voltage_threshold     = LAYER##_LOW_VOLTAGE;                \
        (cfg).fcc_overshoot_max_factor  = LAYER##_FCC_OVERSHOOT_MAX;          \
        (cfg).fcc_undershoot_max_factor = LAYER##_FCC_UNDERSHOOT_MAX;         \
        (cfg).learn_on_charge           = LAYER##_LEARN_ON_CHARGE;            \
        setTable(cfg, table, (int)(sizeof(table) / sizeof(table[0])));        \
    } while (0)

static void fillCompiled(BatteryConfig& cfg) { FILL_CONFIG(cfg, USER); }
static void fillFactory(BatteryConfig& cfg)  { FILL_CONFIG(cfg, FACTORY); }

// ---- comparison ----

// Values pass through JSON text, so compare with a small tolerance.
static bool sameFloat(float a, float b) {
    return fabsf(a - b) <= 1e-5f * fmaxf(fabsf(a), fabsf(b));
}

static bool sameTable(const BatteryConfig& a, const BatteryConfig& b) {
    if (a.ocv_soc_table_size != b.ocv_soc_table_size) return false;
    for (int i = 0; i < a.ocv_soc_table_size; i++) {
        if (!sameFloat(a.ocv_soc_table[i].voltage, b.ocv_soc_table[i].voltage) ||
            !sameFloat(a.ocv_soc_table[i].soc,     b.ocv_soc_table[i].soc)) return false;
    }
    return true;
}

// Copy into active every value whose compiled version changed since it was last seen.
static bool applyEditedValues(BatteryConfig& active, const BatteryConfig& compiled,
                              const BatteryConfig& seen) {
    bool changed = false;
    if (strcmp(compiled.bat_name, seen.bat_name) != 0) {
        strlcpy(active.bat_name, compiled.bat_name, sizeof(active.bat_name));
        changed = true;
    }
    if (strcmp(compiled.description, seen.description) != 0) {
        strlcpy(active.description, compiled.description, sizeof(active.description));
        changed = true;
    }
    if (compiled.pin != seen.pin) {
        active.pin = compiled.pin;
        changed = true;
    }
    for (const FloatField& f : FLOAT_FIELDS) {
        if (!sameFloat(compiled.*(f.member), seen.*(f.member))) {
            active.*(f.member) = compiled.*(f.member);
            changed = true;
        }
    }
    for (const IntField& f : INT_FIELDS) {
        if (compiled.*(f.member) != seen.*(f.member)) {
            active.*(f.member) = compiled.*(f.member);
            changed = true;
        }
    }
    if (!sameTable(compiled, seen)) {
        setTable(active, compiled.ocv_soc_table, compiled.ocv_soc_table_size);
        changed = true;
    }
    return changed;
}

// ---- JSON ----

static void toJson(JsonObject obj, const BatteryConfig& cfg) {
    obj["name"] = cfg.bat_name;
    obj["desc"] = cfg.description;
    obj["pin"]  = cfg.pin;
    for (const FloatField& f : FLOAT_FIELDS) obj[f.key] = cfg.*(f.member);
    for (const IntField& f : INT_FIELDS)     obj[f.key] = cfg.*(f.member);
    JsonArray table = obj["ocv"].to<JsonArray>();
    for (int i = 0; i < cfg.ocv_soc_table_size; i++) {
        table.add(cfg.ocv_soc_table[i].voltage);
        table.add(cfg.ocv_soc_table[i].soc);
    }
}

// Missing keys keep the value already in cfg, so new settings can be added later.
static void fromJson(JsonObjectConst obj, BatteryConfig& cfg) {
    if (obj["name"].is<const char*>()) strlcpy(cfg.bat_name, obj["name"], sizeof(cfg.bat_name));
    if (obj["desc"].is<const char*>()) strlcpy(cfg.description, obj["desc"], sizeof(cfg.description));
    if (obj["pin"].is<uint32_t>())     cfg.pin = obj["pin"];
    for (const FloatField& f : FLOAT_FIELDS) {
        if (obj[f.key].is<float>()) cfg.*(f.member) = obj[f.key];
    }
    for (const IntField& f : INT_FIELDS) {
        if (obj[f.key].is<int>()) cfg.*(f.member) = obj[f.key];
    }
    JsonArrayConst table = obj["ocv"];
    int n = (int)table.size() / 2;
    if (n > 0 && n <= MAX_OCV_TABLE_SIZE) {
        OCV_SOC_Point points[MAX_OCV_TABLE_SIZE];
        for (int i = 0; i < n; i++) {
            points[i].voltage = table[2 * i];
            points[i].soc     = table[2 * i + 1];
        }
        setTable(cfg, points, n);
    }
}

static bool readFile(BatteryConfig& active, BatteryConfig& seen) {
    Adafruit_LittleFS_Namespace::File file =
        InternalFS.open(CONFIG_FILE, Adafruit_LittleFS_Namespace::FILE_O_READ);
    if (!file) return false;

    JsonDocument doc;
    DeserializationError error = deserializeJson(doc, file);
    file.close();
    if (error || !doc["active"].is<JsonObject>() || !doc["compiled"].is<JsonObject>()) {
#if DEBUG >= 1
        Serial.printf("Config file unreadable: %s\n", error.c_str());
#endif
        return false;
    }
    fromJson(doc["active"], active);
    fromJson(doc["compiled"], seen);
    return true;
}

// ---- public ----

void configRecalcDerived(BatteryConfig& cfg) {
    if (cfg.relaxation_samples < 1) cfg.relaxation_samples = 1;
    cfg.sleep_duration = (cfg.relaxation_window_seconds / cfg.relaxation_samples) - cfg.wake_time;
    if (cfg.sleep_duration < 1) cfg.sleep_duration = 1;

    float ina_max = 0.16384f / cfg.shunt_resistance_ohms;
    cfg.effective_max_current_amps = (cfg.max_current_amps < ina_max) ? cfg.max_current_amps : ina_max;

    const float EPS = 0.001f;
    cfg.high_threshold_ok =
        configSocFromVoltage(cfg, cfg.high_voltage_threshold) >= OCV_FLAT_SOC_HIGH - EPS;
    cfg.low_threshold_ok =
        configSocFromVoltage(cfg, cfg.low_voltage_threshold) <= OCV_FLAT_SOC_LOW + EPS;
}

float configSocFromVoltage(const BatteryConfig& cfg, float voltage) {
    const OCV_SOC_Point* tbl = cfg.ocv_soc_table;
    int n = cfg.ocv_soc_table_size;

    if (n <= 0) return 0.5f;
    if (voltage >= tbl[0].voltage) return tbl[0].soc;

    for (int i = 0; i < n - 1; i++) {
        if (voltage >= tbl[i + 1].voltage) {
            float span = tbl[i].voltage - tbl[i + 1].voltage;
            if (span <= 0.0f) return tbl[i + 1].soc;
            return tbl[i + 1].soc +
                   (voltage - tbl[i + 1].voltage) / span * (tbl[i].soc - tbl[i + 1].soc);
        }
    }
    return tbl[n - 1].soc;
}

void configBegin() {
    static BatteryConfig compiled;
    fillCompiled(compiled);

    g_config = compiled;
    s_seen   = compiled;
    bool found   = readFile(g_config, s_seen);
    bool changed = found && applyEditedValues(g_config, compiled, s_seen);
    s_seen = compiled;
    configRecalcDerived(g_config);

    if (!found || changed) {
        if (configSave() && InternalFS.exists(OLD_CONFIG_FILE)) InternalFS.remove(OLD_CONFIG_FILE);
    }

#if DEBUG >= 1
    Serial.printf("Config: %s\n", !found ? "none saved, using compiled values"
                                : changed ? "saved settings + edited UserConfig.h values"
                                          : "saved settings");
    if (!g_config.high_threshold_ok || !g_config.low_threshold_ok) {
        Serial.println("WARNING: a voltage threshold is in the flat region; that end is disabled");
    }
#endif
}

bool configSave() {
    JsonDocument doc;
    toJson(doc["active"].to<JsonObject>(), g_config);
    toJson(doc["compiled"].to<JsonObject>(), s_seen);

    String text;
    serializeJson(doc, text);
    bool ok = !doc.overflowed() && text.length() > 0 &&
              flashWriteFile(CONFIG_FILE, (const uint8_t*)text.c_str(), text.length());
#if DEBUG >= 1
    if (!ok) Serial.println("ERROR: could not save config");
#endif
    return ok;
}

void configFactoryReset() {
    fillFactory(g_config);
    fillCompiled(s_seen);   // so UserConfig.h is not reapplied until it is edited
    configRecalcDerived(g_config);
    configSave();
}
