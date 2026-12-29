#include "NVRAMStorage.h"
#include "BatteryConfig.h"
#include "Configuration.h"
#include "StateLog.h"
#include <Arduino.h>
#include <Adafruit_LittleFS.h>
#include <InternalFileSystem.h>
#include <math.h>
#include <string.h>

#if DEBUG > 0
  #include <Adafruit_TinyUSB.h>
#endif

// Named in full because SdFat, pulled in by a dependency, also has a File.
typedef Adafruit_LittleFS_Namespace::File FlashFile;
using Adafruit_LittleFS_Namespace::FILE_O_READ;
using Adafruit_LittleFS_Namespace::FILE_O_WRITE;

bool flashWriteFile(const char* path, const uint8_t* data, size_t len) {
    static const char TMP_FILE[] = "/write.tmp";

    // FILE_O_WRITE appends, so a leftover temporary file has to go first.
    if (InternalFS.exists(TMP_FILE)) InternalFS.remove(TMP_FILE);

    FlashFile file(InternalFS);
    if (!file.open(TMP_FILE, FILE_O_WRITE)) return false;
    size_t written = file.write(data, len);
    file.close();

    if (written != len) {
        InternalFS.remove(TMP_FILE);
        return false;
    }
    return InternalFS.rename(TMP_FILE, path);
}

// Where earlier firmware saved, and where we still do if the flash chip fails.
static const char     NVRAM_FILENAME[] = "/battery_data.dat";
static const uint32_t SAVE_INTERVAL_MS = 60UL * 60UL * 1000UL;
static const float    SAVE_SOC_STEP    = 0.01f;

// Change the magic number whenever the layout changes, except for fields added at the end.
static const uint32_t NVRAM_MAGIC = 0xFCBA1250;

struct NVRAMData {
    uint32_t magic;

    // Which battery this belongs to
    char     bat_name[16];
    float    rated_ah;
    float    shunt_ohms;

    float    fcc_estimates[FCC_HISTORY_SIZE];
    uint32_t fcc_times[FCC_HISTORY_SIZE];
    int32_t  fcc_count;
    int32_t  fcc_estimate_index;

    float    fcc_expansion;
    float    mAh_used;
    float    mAh_used_at_reset;
    float    anchor_soc;
    float    anchor_raw;
    float    cal_max_amps;
    uint8_t  state_known;
    uint8_t  anchor_valid;
    uint8_t  anchor_is_high;

    uint32_t rtc_epoch;

    float    mAh_past_empty;   // added later: missing from older files, then read as 0
};
static const size_t NVRAM_MIN_SIZE = offsetof(NVRAMData, mAh_past_empty);
static_assert(sizeof(NVRAMData) <= StateLog::MAX_DATA, "NVRAMData is too big for StateLog");

// Layout written by earlier firmware, read once to carry over what it learned.
static const uint32_t NVRAM_MAGIC_V1 = 0xFCBA1240;

struct NVRAMDataV1 {
    uint32_t magic;
    float    rated_ah;
    float    fcc_estimates[FCC_HISTORY_SIZE];
    int      fcc_estimate_index;
    float    fcc, mAh_available, mAh_used_at_reset, mAh_used, soc, soh;
    bool     state_known;
    float    known_high_soc, known_low_soc, mAh_at_known_high, mAh_at_known_low;
    float    mAh_used_previous;
    int      relaxed_period_count;
    uint32_t rtc_epoch;
    uint32_t rtc_epoch_millis;
};

template <typename T>
static bool readStruct(T& data, uint32_t magic, size_t min_size = sizeof(T)) {
    memset(&data, 0, sizeof(T));
    FlashFile file(InternalFS);
    if (!file.open(NVRAM_FILENAME, FILE_O_READ)) return false;
    int n = file.read(&data, sizeof(T));
    file.close();
    return n >= (int)min_size && data.magic == magic;
}

static bool readLog(NVRAMData& data) {
    memset(&data, 0, sizeof(data));
    return StateLog::load(&data, sizeof(data)) >= NVRAM_MIN_SIZE && data.magic == NVRAM_MAGIC;
}

static void restoreSoc(BatteryState& state, float fcc, float mAh_used, float at_reset) {
    state.fcc               = fcc;
    state.mAh_used          = constrain(mAh_used, 0.0f, fcc);
    state.mAh_used_at_reset = at_reset;
    state.mAh_available     = fcc - state.mAh_used;
    state.soc               = state.mAh_available / fcc;
}

static bool loadV1(FCCLearner& learner, BatteryState& state, uint32_t& rtcEpoch) {
    NVRAMDataV1 d;
    if (!readStruct(d, NVRAM_MAGIC_V1)) return false;
    if (fabsf(d.rated_ah - g_config.rated_ah) > 0.1f) return false;

    // Slots still holding the rated capacity were only placeholders. Oldest first.
    learner.reset();
    float rated = d.rated_ah * 1000.0f;
    for (int i = 0; i < FCC_HISTORY_SIZE; i++) {
        float e = d.fcc_estimates[(d.fcc_estimate_index + i) % FCC_HISTORY_SIZE];
        if (e > 0.0f && fabsf(e - rated) > 0.5f) learner.addMeasurement(e, 0);
    }

    // The old "known" flag was not always earned, so SOC restarts as an estimate.
    // Old offsets were relative to the old FCC; keep the SOC and re-base it.
    float fcc = learner.baseFCC();
    float raw = d.mAh_used - d.mAh_used_at_reset;
    state = BatteryState();
    restoreSoc(state, fcc, (1.0f - d.soc) * fcc, (1.0f - d.soc) * fcc - raw);
    rtcEpoch = d.rtc_epoch;
#if DEBUG >= 1
    Serial.printf("NVRAM: converted old data, %d FCC measurement(s)\n", learner.fcc_count);
#endif
    return true;
}

bool NVRAMStorage::loadAll(FCCLearner& learner, BatteryState& state, uint32_t& rtcEpoch) {
    NVRAMData d;
    // Each save to the flash chip deletes the file, so if there is one it is newer.
    if (!readStruct(d, NVRAM_MAGIC, NVRAM_MIN_SIZE) && !readLog(d)) {
        return loadV1(learner, state, rtcEpoch);
    }

    // The name may change freely, but these two change what the saved numbers mean.
    if (fabsf(d.rated_ah - g_config.rated_ah) > 0.001f * g_config.rated_ah ||
        fabsf(d.shunt_ohms - g_config.shunt_resistance_ohms) > 0.0001f * g_config.shunt_resistance_ohms) {
#if DEBUG >= 1
        Serial.println("NVRAM: saved for a different capacity or shunt - ignoring");
#endif
        return false;
    }

    memcpy(learner.fcc_estimates, d.fcc_estimates, sizeof(learner.fcc_estimates));
    memcpy(learner.fcc_times, d.fcc_times, sizeof(learner.fcc_times));
    learner.fcc_count          = constrain((int)d.fcc_count, 0, FCC_HISTORY_SIZE);
    learner.fcc_estimate_index = constrain((int)d.fcc_estimate_index, 0, FCC_HISTORY_SIZE - 1);

    state = BatteryState();
    state.fcc_expansion  = d.fcc_expansion;
    state.state_known    = d.state_known;
    state.anchor_valid   = d.anchor_valid;
    state.anchor_is_high = d.anchor_is_high;
    state.anchor_soc     = d.anchor_soc;
    state.anchor_raw     = d.anchor_raw;
    state.cal_max_amps   = d.cal_max_amps;
    state.mAh_past_empty = d.mAh_past_empty;
    restoreSoc(state, learner.baseFCC() + d.fcc_expansion, d.mAh_used, d.mAh_used_at_reset);
    rtcEpoch = d.rtc_epoch;

#if DEBUG >= 1
    Serial.printf("NVRAM: loaded SOC=%.1f%% (%s), FCC=%.1f mAh, %d measurement(s)\n",
                  state.soc * 100.0f, state.state_known ? "known" : "estimate",
                  state.fcc, learner.fcc_count);
#endif
    return true;
}

void NVRAMStorage::saveAll(const FCCLearner& learner, const BatteryState& state, uint32_t rtcEpoch) {
    NVRAMData d;
    memset(&d, 0, sizeof(d));
    d.magic      = NVRAM_MAGIC;
    strlcpy(d.bat_name, g_config.bat_name, sizeof(d.bat_name));
    d.rated_ah   = g_config.rated_ah;
    d.shunt_ohms = g_config.shunt_resistance_ohms;

    memcpy(d.fcc_estimates, learner.fcc_estimates, sizeof(d.fcc_estimates));
    memcpy(d.fcc_times, learner.fcc_times, sizeof(d.fcc_times));
    d.fcc_count          = learner.fcc_count;
    d.fcc_estimate_index = learner.fcc_estimate_index;

    d.fcc_expansion     = state.fcc_expansion;
    d.mAh_used          = state.mAh_used;
    d.mAh_used_at_reset = state.mAh_used_at_reset;
    d.anchor_soc        = state.anchor_soc;
    d.anchor_raw        = state.anchor_raw;
    d.cal_max_amps      = state.cal_max_amps;
    d.state_known       = state.state_known;
    d.anchor_valid      = state.anchor_valid;
    d.anchor_is_high    = state.anchor_is_high;
    d.rtc_epoch         = rtcEpoch;
    d.mAh_past_empty    = state.mAh_past_empty;

    bool on_chip = StateLog::save(&d, sizeof(d));
    bool ok      = on_chip || flashWriteFile(NVRAM_FILENAME, (const uint8_t*)&d, sizeof(d));
    if (on_chip && InternalFS.exists(NVRAM_FILENAME)) InternalFS.remove(NVRAM_FILENAME);

    // Count a failed write as done too, so a full or failing flash is not hammered.
    saved_           = true;
    saved_ms_        = millis();
    saved_fcc_index_ = learner.fcc_estimate_index;
    saved_state_     = state;
#if DEBUG >= 1
    Serial.printf("NVRAM: %s (SOC=%.1f%%)\n", on_chip ? "saved to flash chip" : ok ? "FLASH CHIP FAILED, saved internally" : "SAVE FAILED", state.soc * 100.0f);
#endif
    (void)ok;
}

void NVRAMStorage::saveIfNeeded(const FCCLearner& learner, const BatteryState& state, uint32_t rtcEpoch) {
    const BatteryState& old = saved_state_;
    float step = SAVE_SOC_STEP * state.fcc;
    bool needed = !saved_
        || millis() - saved_ms_ >= SAVE_INTERVAL_MS
        || learner.fcc_estimate_index != saved_fcc_index_
        || state.state_known    != old.state_known
        || state.anchor_valid   != old.anchor_valid
        || state.anchor_is_high != old.anchor_is_high
        || state.cal_max_amps   != old.cal_max_amps
        || fabsf(state.soc - old.soc) >= SAVE_SOC_STEP
        || fabsf(state.mAh_used_at_reset - old.mAh_used_at_reset) >= step
        || fabsf(state.fcc - old.fcc) >= step;
    if (needed) saveAll(learner, state, rtcEpoch);
}

void NVRAMStorage::clear() {
    StateLog::clear();
    if (InternalFS.exists(NVRAM_FILENAME)) InternalFS.remove(NVRAM_FILENAME);
    saved_ = false;
}
