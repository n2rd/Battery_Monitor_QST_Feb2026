#include "BLETerminal.h"
#include <bluefruit.h>
#include <time.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>
#include "BatteryConfig.h"
#include "FactoryDefaults.h"
#include "BatteryState.h"
#include "BatteryMonitor.h"
#include "FCCLearner.h"
#include "NVRAMStorage.h"

extern BatteryMonitor batteryMonitor;
extern BatteryState   batteryState;
extern FCCLearner     fccLearner;
extern NVRAMStorage   nvramStorage;
extern uint32_t       rtcEpoch;
extern uint32_t       rtcEpochMillis;
extern uint32_t currentUnixTime();
extern void applyBleName();

BLEUart bleuart;

static bool     s_authed       = false;
static uint32_t s_last_input_ms = 0;
// An idle client loses its login and is then disconnected, so the gauge can sleep.
static const uint32_t IDLE_TIMEOUT_MS = 10UL * 60UL * 1000UL;

#define LINE_BUF_SIZE 256
static char    s_line[LINE_BUF_SIZE];
static uint8_t s_line_len = 0;

enum ConfirmAction {
    CONFIRM_NONE,
    CONFIRM_SHUNT,
    CONFIRM_PIN,
    CONFIRM_FACTORY_RESET,
    CONFIRM_HIST_RESET,
    CONFIRM_NAME,
    CONFIRM_AH
};
static ConfirmAction s_confirm         = CONFIRM_NONE;
static float         s_confirm_shunt   = 0.0f;
static uint32_t      s_confirm_pin_val = 0;
static char          s_confirm_name[16] = "";
static float         s_confirm_ah      = 0.0f;

static void sendChunked(const char* data, size_t len) {
    for (size_t i = 0; i < len; i += 20) {
        size_t chunk = (len - i > 20) ? 20 : (len - i);
        bleuart.write((const uint8_t*)(data + i), chunk);
        delay(1);
    }
}

static void term_println(const char* s) {
    char buf[260];
    snprintf(buf, sizeof(buf), "%s\r\n", s);
    sendChunked(buf, strlen(buf));
}

static void term_printf(const char* fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    sendChunked(buf, strlen(buf));
}

// ---- command handlers ----

static void cmd_help() {
    term_println("st: status");
    term_println("cfg: set config");
    term_println("cfg help: show keys");
    term_println("hist: history");
    term_println("rx: relax status");
    term_println("reset: reset data");
    term_println("time: set/read RTC");
    term_println("auth <pin>: unlock");
    term_println("lock: lock session");
    term_println("help: this msg");
}

static void cmd_cfg_help() {
    term_println("Config keys:");
    term_println("name: battery name");
    term_println("desc: description");
    term_println("ah: capacity Ah");
    term_println("iqamp: quit A");
    term_println("maxamp: max A");
    term_println("shuntohm: shunt R");
    term_println("wakesec: wake s");
    term_println("startupwakesec: s");
    term_println("rwinsec: relax s");
    term_println("rsamp: relax samp");
    term_println("vhi: high V");
    term_println("vlo: low V");
    term_println("pin: auth pin");
}

static void cmd_status() {
    const char* status_str = "Resting";
    if      (batteryState.status == BATTERY_STATUS_CHARGING)    status_str = "Charging";
    else if (batteryState.status == BATTERY_STATUS_DISCHARGING) status_str = "Discharging";
    term_printf("Status: %s\r\n", status_str);

    batteryMonitor.refresh();   // V, I and T are live; SOC and status update once per cycle
    term_printf("V=%.2fV I=%.4fA\r\n", batteryMonitor.getVoltage(), batteryMonitor.getCurrent());
    term_printf("Shunt=%.4fmV\r\n", batteryMonitor.getShuntMilliVolts());
    term_printf("SOC=%.0f%% Ah=%.1f %s\r\n", batteryState.soc * 100.0f,
                batteryState.mAh_available / 1000.0f,
                batteryState.state_known ? "KNOWN" : "EST");
    term_printf("Used=%.2f Ah\r\n", batteryState.totalUsed() / 1000.0f);

    time_t t_val = (time_t)currentUnixTime();
    struct tm* tm_p = gmtime(&t_val);
    if (tm_p) {
        term_printf("T=%.1fC %02d:%02d\r\n", batteryMonitor.getTemperature(), tm_p->tm_hour, tm_p->tm_min);
    } else {
        term_printf("T=%.1fC\r\n", batteryMonitor.getTemperature());
    }

    if (fccLearner.hasMeasurement()) {
        term_printf("SOH=%.0f%% FCC=%.2f Ah\r\n", fccLearner.soh() * 100.0f, fccLearner.baseFCC() / 1000.0f);
    } else {
        term_printf("SOH=not yet measured, rated %.1f Ah\r\n", g_config.rated_ah);
    }
    if (batteryState.fcc_expansion > 0.0f) {
        term_printf("Provisional +%.2f Ah\r\n", batteryState.fcc_expansion / 1000.0f);
    }
}

static void cmd_rx() {
    int count = batteryState.relaxed_period_count;
    int total = g_config.relaxation_samples;
    int win   = g_config.relaxation_window_seconds;
    if (batteryState.isRelaxed()) {
        term_printf("Relax: RELAXED (%d/%d samples)\r\n", count, total);
    } else {
        int elapsed = (total > 0) ? (int)((float)count * win / total) : 0;
        term_printf("Relax: %d/%ds  %d/%d samples\r\n", elapsed, win, count, total);
    }
}

static void format_time(char* buf, size_t size, uint32_t epoch) {
    time_t ts = (time_t)epoch;
    struct tm* tm_p = epoch > 0 ? gmtime(&ts) : nullptr;
    if (tm_p) {
        snprintf(buf, size, "%04d-%02d-%02d %02d:%02d", tm_p->tm_year + 1900, tm_p->tm_mon + 1,
                 tm_p->tm_mday, tm_p->tm_hour, tm_p->tm_min);
    } else {
        snprintf(buf, size, "--");
    }
}

static void cmd_hist() {
    char tbuf[32];

    int n = fccLearner.fcc_count;
    term_printf("FCC measurements: %d\r\n", n);
    for (int i = 0; i < n; i++) {
        int idx = (fccLearner.fcc_estimate_index - 1 - i + FCC_HISTORY_SIZE) % FCC_HISTORY_SIZE;
        float fcc = fccLearner.fcc_estimates[idx];
        format_time(tbuf, sizeof(tbuf), fccLearner.fcc_times[idx]);
        term_printf("%d: %.2f Ah SOH %.0f%% %s\r\n", i + 1, fcc / 1000.0f,
                    fcc / (g_config.rated_ah * 10.0f), tbuf);
    }

    n = batteryState.ocv_history_count;
    term_printf("SOC corrections: %d\r\n", n);
    for (int i = 0; i < n; i++) {
        int idx = (batteryState.ocv_history_head - i + OCV_HISTORY_SIZE) % OCV_HISTORY_SIZE;
        const OCVUpdateEvent& e = batteryState.ocv_history[idx];
        format_time(tbuf, sizeof(tbuf), e.timestamp);
        term_printf("%d: V=%.2fV SOC %.0f%%->%.0f%% [%s] %s\r\n",
                    i + 1, e.voltage, e.soc_before * 100.0f, e.soc_after * 100.0f,
                    e.is_high_end ? "hi" : "lo", tbuf);
    }
}

static void print_cfg_key(const char* key) {
    if      (strcmp(key, "name")     == 0) term_printf("name: %s\r\n", g_config.bat_name);
    else if (strcmp(key, "desc")     == 0) term_printf("description: %s\r\n", g_config.description);
    else if (strcmp(key, "ah")       == 0) term_printf("rated capacity: %.1f Ah\r\n", g_config.rated_ah);
    else if (strcmp(key, "iqamp")    == 0) term_printf("quit current: %.3f A\r\n", g_config.i_quit);
    else if (strcmp(key, "maxamp")   == 0) term_printf("max current: %.1f A\r\n", g_config.max_current_amps);
    else if (strcmp(key, "shuntohm") == 0) term_printf("shunt resistance: %.7f Ohm\r\n", g_config.shunt_resistance_ohms);
    else if (strcmp(key, "wakesec")  == 0) term_printf("wake time: %d s\r\n", g_config.wake_time);
    else if (strcmp(key, "startupwakesec") == 0) term_printf("startup wake time: %d s\r\n", g_config.startup_wake_seconds);
    else if (strcmp(key, "rwinsec")  == 0) term_printf("relaxation window: %d s\r\n", g_config.relaxation_window_seconds);
    else if (strcmp(key, "rsamp")    == 0) term_printf("relaxation samples: %d\r\n", g_config.relaxation_samples);
    else if (strcmp(key, "vhi")      == 0) term_printf("high voltage: %.2f V\r\n", g_config.high_voltage_threshold);
    else if (strcmp(key, "vlo")      == 0) term_printf("low voltage: %.2f V\r\n", g_config.low_voltage_threshold);
    else if (strcmp(key, "pin")      == 0) {
        if (g_config.pin == 1234) term_println("pin: [default - change recommended]");
        else                      term_println("pin: [set]");
    }
    else term_printf("Unknown key: %s\r\n", key);
}

static void cmd_cfg_all() {
    term_printf("name     : %s\r\n",        g_config.bat_name);
    term_printf("desc     : %s\r\n",        g_config.description);
    term_printf("ah       : %.1f Ah\r\n",   g_config.rated_ah);
    term_printf("iqamp    : %.3f A\r\n",    g_config.i_quit);
    term_printf("maxamp   : %.1f A\r\n",    g_config.max_current_amps);
    term_printf("shuntohm : %.7f Ohm\r\n",  g_config.shunt_resistance_ohms);
    term_printf("wakesec  : %d s\r\n",      g_config.wake_time);
    term_printf("startupwakesec : %d s\r\n", g_config.startup_wake_seconds);
    term_printf("rwinsec  : %d s\r\n",      g_config.relaxation_window_seconds);
    term_printf("rsamp    : %d\r\n",        g_config.relaxation_samples);
    term_printf("vhi      : %.2f V\r\n",    g_config.high_voltage_threshold);
    term_printf("vlo      : %.2f V\r\n",    g_config.low_voltage_threshold);
    if (g_config.pin == 1234) term_println("pin      : [default - change recommended]");
    else                      term_println("pin      : [set]");
}

static bool check_range_f(float val, float mn, float mx, const char* key) {
    if (val >= mn && val <= mx) return true;
    term_printf("Out of range (%.4g - %.4g): %s\r\n", mn, mx, key);
    return false;
}

static void cmd_cfg_set(const char* key, const char* valstr) {
    if (!s_authed) {
        term_println("Locked. Authenticate first: auth <pin>");
        return;
    }

    if (strcmp(key, "name") == 0) {
        size_t len = strlen(valstr);
        if (len < 1 || len > 15) { term_println("name: 1-15 characters required"); return; }
        strlcpy(s_confirm_name, valstr, sizeof(s_confirm_name));
        s_confirm = CONFIRM_NAME;
        //term_println("WARNING: name change clears FCC history and battery state.");
        term_printf("New name: %s\r\n", s_confirm_name);
        term_printf("Confirm? Type: ok\r\n", s_confirm_name);
        return;
    }
    if (strcmp(key, "desc") == 0) {
        if (strlen(valstr) > 180) { term_println("desc: max 180 characters"); return; }
        strlcpy(g_config.description, valstr, sizeof(g_config.description));
        configSave();
        term_printf("description: %s  Saved.\r\n", g_config.description);
        return;
    }
    if (strcmp(key, "pin") == 0) {
        uint32_t newpin = (uint32_t)strtoul(valstr, nullptr, 10);
        if (newpin < 1000 || newpin > 999999) { term_println("pin: 4-6 digits required"); return; }
        s_confirm         = CONFIRM_PIN;
        s_confirm_pin_val = newpin;
        term_printf("New PIN: %lu - confirm? Type: ok\r\n", (unsigned long)newpin);
        return;
    }
    if (strcmp(key, "shuntohm") == 0) {
        float val = (float)atof(valstr);
        if (!check_range_f(val, 0.0001f, 0.1f, "shuntohm")) return;
        s_confirm       = CONFIRM_SHUNT;
        s_confirm_shunt = val;
        term_println("WARNING: shunt change clears FCC history and battery state.");
        term_printf("New value: %.7f Ohm - confirm? Type: ok\r\n", val);
        return;
    }
    if (strcmp(key, "ah") == 0) {
        float val = (float)atof(valstr);
        if (!check_range_f(val, 1.0f, 9999.0f, "ah")) return;
        s_confirm_ah = val;
        s_confirm    = CONFIRM_AH;
        term_println("WARNING: capacity change clears FCC history and battery state.");
        term_printf("New value: %.1f Ah - confirm? Type: ok\r\n", val);
        return;
    }

    float val = (float)atof(valstr);
    if (strcmp(key, "iqamp") == 0) {
        if (!check_range_f(val, 0.001f, 10.0f, "iqamp")) return;
        float old = g_config.i_quit; g_config.i_quit = val;
        configSave();
        term_printf("quit current: %.3f -> %.3f A  Saved.\r\n", old, val);
    } else if (strcmp(key, "maxamp") == 0) {
        if (!check_range_f(val, 0.1f, 500.0f, "maxamp")) return;
        float old = g_config.max_current_amps; g_config.max_current_amps = val;
        configRecalcDerived(g_config);
        configSave();
        batteryMonitor.applyCalibration();
        batteryMonitor.save(nvramStorage, currentUnixTime());
        term_printf("max current: %.1f -> %.1f A  Saved.\r\n", old, val);
    } else if (strcmp(key, "wakesec") == 0) {
        int ival = (int)val;
        if (ival < 1 || ival > 3600) { term_println("Out of range (1-3600): wakesec"); return; }
        int old = g_config.wake_time; g_config.wake_time = ival;
        configRecalcDerived(g_config);
        configSave();
        term_printf("wake time: %d -> %d s  Saved.\r\n", old, ival);
    } else if (strcmp(key, "startupwakesec") == 0) {
        int ival = (int)val;
        if (ival < 1 || ival > 3600) { term_println("Out of range (1-3600): startupwakesec"); return; }
        int old = g_config.startup_wake_seconds; g_config.startup_wake_seconds = ival;
        configSave();
        term_printf("startup wake time: %d -> %d s  Saved.\r\n", old, ival);
    } else if (strcmp(key, "rwinsec") == 0) {
        int ival = (int)val;
        if (ival < 60 || ival > 86400) { term_println("Out of range (60-86400): rwinsec"); return; }
        int old = g_config.relaxation_window_seconds; g_config.relaxation_window_seconds = ival;
        configRecalcDerived(g_config);
        configSave();
        term_printf("relaxation window: %d -> %d s  Saved.\r\n", old, ival);
    } else if (strcmp(key, "rsamp") == 0) {
        int ival = (int)val;
        if (ival < 2 || ival > 3600) { term_println("Out of range (2-3600): rsamp"); return; }
        int old = g_config.relaxation_samples; g_config.relaxation_samples = ival;
        configRecalcDerived(g_config);
        configSave();
        term_printf("relaxation samples: %d -> %d  Saved.\r\n", old, ival);
    } else if (strcmp(key, "vhi") == 0) {
        if (!check_range_f(val, 10.0f, 20.0f, "vhi")) return;
        if (configSocFromVoltage(g_config, val) < OCV_FLAT_SOC_HIGH) {
            term_println("vhi: must be at 80% SOC or above on the voltage table");
            return;
        }
        float old = g_config.high_voltage_threshold; g_config.high_voltage_threshold = val;
        configRecalcDerived(g_config);
        configSave();
        term_printf("high voltage: %.2f -> %.2f V  Saved.\r\n", old, val);
    } else if (strcmp(key, "vlo") == 0) {
        if (!check_range_f(val, 8.0f, 18.0f, "vlo")) return;
        if (configSocFromVoltage(g_config, val) > OCV_FLAT_SOC_LOW) {
            term_println("vlo: must be at 20% SOC or below on the voltage table");
            return;
        }
        float old = g_config.low_voltage_threshold; g_config.low_voltage_threshold = val;
        configRecalcDerived(g_config);
        configSave();
        term_printf("low voltage: %.2f -> %.2f V  Saved.\r\n", old, val);
    } else {
        term_printf("Unknown key: %s\r\n", key);
    }
}

static void cmd_auth(const char* pinstr) {
    uint32_t entered = (uint32_t)strtoul(pinstr, nullptr, 10);
    if (entered == g_config.pin) {
        s_authed       = true;
        term_println("OK. Session active (10 min idle timeout).");
    } else {
        term_println("Wrong PIN.");
    }
}

static void cmd_lock() {
    s_authed  = false;
    s_confirm = CONFIRM_NONE;
    term_println("Session locked.");
}

static void handle_confirm(const char* raw) {
    char buf[16];
    strlcpy(buf, raw, sizeof(buf));
    for (int i = 0; buf[i]; i++) buf[i] = (char)tolower((unsigned char)buf[i]);
    // trim trailing whitespace
    int l = (int)strlen(buf);
    while (l > 0 && (buf[l-1] == ' ' || buf[l-1] == '\t')) buf[--l] = 0;

    ConfirmAction action = s_confirm;
    s_confirm = CONFIRM_NONE;

    if (strcmp(buf, "ok") != 0) {
        term_println("Cancelled.");
        return;
    }

    if (action == CONFIRM_SHUNT) {
        float old = g_config.shunt_resistance_ohms;
        g_config.shunt_resistance_ohms = s_confirm_shunt;
        configRecalcDerived(g_config);
        configSave();
        batteryMonitor.resetHistory();
        batteryMonitor.save(nvramStorage, currentUnixTime());
        term_printf("shunt resistance: %.7f -> %.7f Ohm  Saved. History and state reset.\r\n", old, s_confirm_shunt);
    } else if (action == CONFIRM_PIN) {
        g_config.pin = s_confirm_pin_val;
        configSave();
        s_authed = false;
        term_println("PIN updated. Session locked.");
    } else if (action == CONFIRM_FACTORY_RESET) {
        configFactoryReset();
        batteryMonitor.resetHistory();
        batteryMonitor.save(nvramStorage, currentUnixTime());
        s_authed = false;
        term_println("Factory reset complete. Session locked.");
        applyBleName();
    } else if (action == CONFIRM_HIST_RESET) {
        batteryMonitor.resetHistory();
        batteryMonitor.save(nvramStorage, currentUnixTime());
        term_println("History and state reset complete. SOC re-estimated from OCV.");
    } else if (action == CONFIRM_NAME) {
        strlcpy(g_config.bat_name, s_confirm_name, sizeof(g_config.bat_name));
        configSave();
        //batteryMonitor.resetHistory();
        //batteryMonitor.save(nvramStorage, currentUnixTime());
        //term_printf("name: %s  Saved. History and state reset.\r\n", g_config.bat_name);
        term_printf("name: %s  Saved.\r\n", g_config.bat_name);

        applyBleName();
    } else if (action == CONFIRM_AH) {
        float old = g_config.rated_ah;
        g_config.rated_ah = s_confirm_ah;
        configRecalcDerived(g_config);
        configSave();
        batteryMonitor.resetHistory();
        batteryMonitor.save(nvramStorage, currentUnixTime());
        term_printf("rated capacity: %.1f -> %.1f Ah  Saved. History and state reset.\r\n", old, s_confirm_ah);
    }
}

static void cmd_reset(const char* sub) {
    if (!s_authed) { term_println("Locked. Authenticate first: auth <pin>"); return; }

    if (strcmp(sub, "factory") == 0) {
        s_confirm = CONFIRM_FACTORY_RESET;
        term_println("WARNING: Factory reset clears FCC history, state and all settings.");
        term_printf("Shunt becomes %.7f Ohm and PIN %d.\r\n", FACTORY_SHUNT_OHMS, FACTORY_PIN);
        term_println("Confirm? Type: ok");
    } else if (strcmp(sub, "hist") == 0) {
        s_confirm = CONFIRM_HIST_RESET;
        term_println("WARNING: History reset clears FCC history and battery state.");
        term_println("SOC will be re-estimated from OCV. Confirm? Type: ok");
    } else if (strcmp(sub, "state") == 0) {
        batteryMonitor.resetState();
        batteryMonitor.save(nvramStorage, currentUnixTime());
        term_println("State reset. SOC estimated from voltage until the battery rests at either end.");
    } else {
        term_println("Usage: reset factory | reset hist | reset state");
    }
}

static void cmd_time(const char* date, const char* timestr) {
    if (date[0] == 0) {
        uint32_t epoch = currentUnixTime();
        time_t t_val = (time_t)epoch;
        struct tm* tm_p = gmtime(&t_val);
        if (tm_p) {
            term_printf("Time: %04d-%02d-%02d %02d:%02d:%02d UTC\r\n",
                        tm_p->tm_year+1900, tm_p->tm_mon+1, tm_p->tm_mday,
                        tm_p->tm_hour, tm_p->tm_min, tm_p->tm_sec);
        } else {
            term_printf("Time: epoch=%lu\r\n", (unsigned long)epoch);
        }
        return;
    }

    if (!s_authed) { term_println("Locked. Authenticate first: auth <pin>"); return; }

    size_t dlen = strlen(date);
    size_t tlen = strlen(timestr);
    if (dlen != 8 || (tlen != 4 && tlen != 6)) {
        term_println("Usage: time yyyymmdd hhmmss  (seconds optional, default 00)");
        return;
    }

    char tmp[5];
    memcpy(tmp, date,   4); tmp[4] = 0; int year = atoi(tmp);
    memcpy(tmp, date+4, 2); tmp[2] = 0; int mon  = atoi(tmp);
    memcpy(tmp, date+6, 2); tmp[2] = 0; int day  = atoi(tmp);
    memcpy(tmp, timestr,   2); tmp[2] = 0; int hour = atoi(tmp);
    memcpy(tmp, timestr+2, 2); tmp[2] = 0; int min  = atoi(tmp);
    int sec = 0;
    if (tlen == 6) { memcpy(tmp, timestr+4, 2); tmp[2] = 0; sec = atoi(tmp); }

    if (year < 2020 || year > 2099 || mon < 1 || mon > 12 || day < 1 || day > 31 ||
        hour > 23 || min > 59 || sec > 59) {
        term_println("Invalid date/time values.");
        return;
    }

    struct tm tm_info = {};
    tm_info.tm_year  = year - 1900;
    tm_info.tm_mon   = mon - 1;
    tm_info.tm_mday  = day;
    tm_info.tm_hour  = hour;
    tm_info.tm_min   = min;
    tm_info.tm_sec   = sec;
    tm_info.tm_isdst = -1;
    time_t epoch_t = mktime(&tm_info);
    if (epoch_t == (time_t)-1) { term_println("Failed to convert date/time."); return; }

    rtcEpoch       = (uint32_t)epoch_t;
    rtcEpochMillis = millis();
    batteryMonitor.save(nvramStorage, rtcEpoch);
    term_printf("Time set: %04d-%02d-%02d %02d:%02d:%02d UTC\r\n", year, mon, day, hour, min, sec);
}

static char* trim_ws(char* s) {
    while (*s == ' ' || *s == '\t') s++;
    char* end = s + strlen(s);
    while (end > s && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' || end[-1] == '\n')) *--end = 0;
    return s;
}

static void processLine(char* raw) {
    char* line = trim_ws(raw);
    if (strlen(line) == 0) return;

    s_last_input_ms = millis();

    if (s_confirm != CONFIRM_NONE) {
        handle_confirm(line);
        return;
    }

    char verb[32]  = "";
    char arg1[64]  = "";
    char arg2[200] = "";

    char* sp1 = strchr(line, ' ');
    if (sp1) {
        size_t vlen = (size_t)(sp1 - line);
        if (vlen >= sizeof(verb)) vlen = sizeof(verb) - 1;
        memcpy(verb, line, vlen);
        verb[vlen] = 0;
        char* rest = trim_ws(sp1 + 1);
        char* sp2  = strchr(rest, ' ');
        if (sp2) {
            size_t a1len = (size_t)(sp2 - rest);
            if (a1len >= sizeof(arg1)) a1len = sizeof(arg1) - 1;
            memcpy(arg1, rest, a1len);
            arg1[a1len] = 0;
            strlcpy(arg2, trim_ws(sp2 + 1), sizeof(arg2));
        } else {
            strlcpy(arg1, rest, sizeof(arg1));
        }
    } else {
        strlcpy(verb, line, sizeof(verb));
    }

    for (int i = 0; verb[i]; i++) verb[i] = (char)tolower((unsigned char)verb[i]);

    if      (strcmp(verb, "help")  == 0) cmd_help();
    else if (strcmp(verb, "st")    == 0) cmd_status();
    else if (strcmp(verb, "rx")    == 0) cmd_rx();
    else if (strcmp(verb, "hist")  == 0) cmd_hist();
    else if (strcmp(verb, "lock")  == 0) cmd_lock();
    else if (strcmp(verb, "reset") == 0) {
        if (arg1[0] == 0) term_println("Usage: reset factory | reset hist | reset state");
        else              cmd_reset(arg1);
    }
    else if (strcmp(verb, "time")  == 0) cmd_time(arg1, arg2);
    else if (strcmp(verb, "auth")  == 0) {
        if (arg1[0] == 0) term_println("Usage: auth <pin>");
        else              cmd_auth(arg1);
    }
    else if (strcmp(verb, "cfg") == 0) {
        if      (arg1[0] == 0) cmd_cfg_all();
        else if (strcmp(arg1, "help") == 0) cmd_cfg_help();
        else if (arg2[0] == 0) print_cfg_key(arg1);
        else                   cmd_cfg_set(arg1, arg2);
    }
    else term_printf("Unknown command: %s  (type help)\r\n", verb);
}

void BLETerminal::begin() {
    bleuart.begin();
}

void BLETerminal::poll() {
    static bool was_connected = false;

    if (!Bluefruit.connected()) {
        was_connected = false;
        s_authed   = false;
        s_confirm  = CONFIRM_NONE;
        s_line_len = 0;
        return;
    }
    if (!was_connected) {
        was_connected   = true;
        s_last_input_ms = millis();
    }

    if (millis() - s_last_input_ms > IDLE_TIMEOUT_MS) {
        s_last_input_ms = millis();     // do not repeat while the link closes
        s_authed  = false;
        s_confirm = CONFIRM_NONE;
        term_println("\r\nIdle too long, disconnecting.");
        delay(100);
        Bluefruit.disconnect(Bluefruit.connHandle());
        return;
    }

    while (bleuart.available()) {
        char c = (char)bleuart.read();

        if (c == '\r' || c == '\n') {
            if (s_line_len == 0) continue;
            sendChunked("\r\n", 2);
            s_line[s_line_len] = 0;
            processLine(s_line);
            s_line_len = 0;
        } else if (c == 0x08 || c == 0x7F) {
            if (s_line_len > 0) {
                s_line_len--;
                sendChunked("\b \b", 3);
            }
        } else if (s_line_len < LINE_BUF_SIZE - 1) {
            s_line[s_line_len++] = c;
            sendChunked(&c, 1);
        }
    }
}
