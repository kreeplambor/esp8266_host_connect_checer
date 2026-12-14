#include "config.h"
#include "state_store.h"

#ifdef STATE_STORE_ENABLED

#include <EEPROM.h>

namespace {

constexpr uint32_t RECORD_MAGIC = 0x48435354UL;  // "HCST"
constexpr uint16_t RECORD_VERSION = 3;
constexpr uint16_t RECORD_VERSION_LEGACY = 2;  // без настроек меню, читается для миграции
constexpr uint16_t SLOT_SIZE = 32;
constexpr uint16_t SLOT_COUNT = 2;
constexpr uint16_t EEPROM_SIZE = SLOT_SIZE * SLOT_COUNT;

// Внимание: размер структуры жёстко фиксирован (32 байта), иначе слоты
// разъедутся по смещениям. Поля-резервы нужны для выравнивания.
// v3 = v2 + настройки меню кнопки FLASH (animationMode/ledEnabled/
// brightnessPercent заняли бывшие резервные поля).
struct Record {
    uint32_t magic;
    uint16_t version;
    uint8_t alarmActive;
    uint8_t animationMode;
    uint32_t statusSinceEpoch;
    uint32_t durationSec;
    uint32_t seq;
    uint32_t seedEpoch;  // дата из config.h, с которой засеяна запись
    uint8_t ledEnabled;
    uint8_t brightnessPercent;
    uint16_t reserved;
    uint32_t crc;
};

// Раскладка v2 — только для миграции: валидная v2-запись при старте
// превращается в v3 с фабричными настройками, статус/счётчик не теряются.
struct RecordV2 {
    uint32_t magic;
    uint16_t version;
    uint8_t alarmActive;
    uint8_t reserved;
    uint32_t statusSinceEpoch;
    uint32_t durationSec;
    uint32_t seq;
    uint32_t seedEpoch;
    uint32_t reserved3;
    uint32_t crc;
};

static_assert(sizeof(Record) == SLOT_SIZE, "Record must be exactly SLOT_SIZE bytes");
static_assert(sizeof(RecordV2) == SLOT_SIZE, "RecordV2 must be exactly SLOT_SIZE bytes");

bool available = false;
bool haveRecord = false;
bool dirty = false;
bool everWritten = false;
StoredStatus current = {};
StoredSettings currentSettings = {};
uint32_t nextSeq = 1;
uint16_t nextSlot = 0;
uint32_t lastWriteMs = 0;
uint32_t configuredSeedEpoch = 0;

uint32_t crc32(const uint8_t* data, size_t length) {
    uint32_t crc = 0xFFFFFFFFUL;
    for (size_t i = 0; i < length; ++i) {
        crc ^= data[i];
        for (uint8_t bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1) ^ (0xEDB88320UL & (0UL - (crc & 1UL)));
        }
    }
    return ~crc;
}

uint32_t recordCrc(const Record& rec) {
    return crc32(reinterpret_cast<const uint8_t*>(&rec), offsetof(Record, crc));
}

uint32_t recordCrcLegacy(const RecordV2& rec) {
    return crc32(reinterpret_cast<const uint8_t*>(&rec), offsetof(RecordV2, crc));
}

StoredSettings makeDefaultSettings() {
    StoredSettings settings = {};
    settings.animationMode = ANIMATION_ON
        ? (ANIMATION_TYPE == 0 ? ANIM_MODE_SNOW : ANIM_MODE_GLITCH)
        : ANIM_MODE_OFF;
    settings.ledEnabled = STATUS_LED_ENABLED != 0;
    // Процент яркости из фабричного контраста, округлённый до шага меню
    // (127 -> 50%). Дальше яркостью владеет только сохранённое значение.
    uint16_t percent = (static_cast<uint16_t>(OLED_CONTRAST_VALUE) * 100 + 127) / 255;
    percent = (percent + BRIGHTNESS_STEP_PERCENT / 2) / BRIGHTNESS_STEP_PERCENT
              * BRIGHTNESS_STEP_PERCENT;
    if (percent < BRIGHTNESS_MIN_PERCENT) percent = BRIGHTNESS_MIN_PERCENT;
    if (percent > BRIGHTNESS_MAX_PERCENT) percent = BRIGHTNESS_MAX_PERCENT;
    settings.brightnessPercent = static_cast<uint8_t>(percent);
    return settings;
}

StoredSettings sanitizeSettings(const StoredSettings& settings) {
    StoredSettings clean = settings;
    const StoredSettings defaults = makeDefaultSettings();
    if (clean.animationMode > ANIM_MODE_GLITCH) {
        clean.animationMode = defaults.animationMode;
    }
    if (clean.brightnessPercent < BRIGHTNESS_MIN_PERCENT
        || clean.brightnessPercent > BRIGHTNESS_MAX_PERCENT
        || clean.brightnessPercent % BRIGHTNESS_STEP_PERCENT != 0) {
        clean.brightnessPercent = defaults.brightnessPercent;
    }
    return clean;
}

bool readSlot(uint16_t slot, Record& out) {
    EEPROM.get(static_cast<int>(slot * SLOT_SIZE), out);
    if (out.magic != RECORD_MAGIC || out.version != RECORD_VERSION) {
        return false;
    }
    // Запись с другой датой из config.h устарела: игнорируем её, чтобы
    // старый слот с большим seq не перекрывал новую точку отсчёта.
    if (out.seedEpoch != configuredSeedEpoch) {
        return false;
    }
    return out.crc == recordCrc(out);
}

bool readSlotLegacy(uint16_t slot, RecordV2& out) {
    EEPROM.get(static_cast<int>(slot * SLOT_SIZE), out);
    if (out.magic != RECORD_MAGIC || out.version != RECORD_VERSION_LEGACY) {
        return false;
    }
    if (out.seedEpoch != configuredSeedEpoch) {
        return false;
    }
    return out.crc == recordCrcLegacy(out);
}

StoredStatus buildStatus(bool alarmActive, uint32_t statusSinceEpoch, uint64_t durationMs) {
    StoredStatus status = {};
    status.alarmActive = alarmActive;
    status.statusSinceEpoch = statusSinceEpoch;
    const uint64_t seconds = durationMs / 1000ULL;
    status.durationSec = seconds > 0xFFFFFFFFULL
                             ? 0xFFFFFFFFUL
                             : static_cast<uint32_t>(seconds);
    return status;
}

bool writeStatus(const StoredStatus& status, uint32_t now) {
    if (!available) {
        return false;
    }

    Record rec = {};
    rec.magic = RECORD_MAGIC;
    rec.version = RECORD_VERSION;
    rec.alarmActive = status.alarmActive ? 1 : 0;
    rec.animationMode = currentSettings.animationMode;
    rec.ledEnabled = currentSettings.ledEnabled ? 1 : 0;
    rec.brightnessPercent = currentSettings.brightnessPercent;
    rec.statusSinceEpoch = status.statusSinceEpoch;
    rec.durationSec = status.durationSec;
    rec.seq = nextSeq;
    rec.seedEpoch = configuredSeedEpoch;
    rec.crc = recordCrc(rec);

    EEPROM.put(static_cast<int>(nextSlot * SLOT_SIZE), rec);
    if (!EEPROM.commit()) {
        return false;
    }

    ++nextSeq;
    nextSlot = static_cast<uint16_t>((nextSlot + 1) % SLOT_COUNT);
    lastWriteMs = now;
    everWritten = true;
    dirty = false;
    current = status;
    haveRecord = true;
    return true;
}

}  // namespace

namespace StateStore {

void init(uint32_t seedEpoch) {
    EEPROM.begin(EEPROM_SIZE);
    available = EEPROM.getDataPtr() != nullptr;
    configuredSeedEpoch = seedEpoch;
    haveRecord = false;
    dirty = false;
    everWritten = false;
    current = {};
    currentSettings = makeDefaultSettings();
    nextSeq = 1;
    nextSlot = 0;
    lastWriteMs = 0;

    if (!available) {
        return;
    }

    Record slotA = {};
    Record slotB = {};
    const bool validA = readSlot(0, slotA);
    const bool validB = readSlot(1, slotB);

    const Record* chosen = nullptr;
    uint16_t chosenSlot = 0;
    if (validA && validB) {
        if (static_cast<int32_t>(slotA.seq - slotB.seq) >= 0) {
            chosen = &slotA;
            chosenSlot = 0;
        } else {
            chosen = &slotB;
            chosenSlot = 1;
        }
    } else if (validA) {
        chosen = &slotA;
        chosenSlot = 0;
    } else if (validB) {
        chosen = &slotB;
        chosenSlot = 1;
    }

    if (chosen == nullptr) {
        // Миграция v2 -> v3: статус и счётчик переносим как есть, настройки
        // берём фабричные; dirty=true заставит update() переписать запись
        // уже в формате v3 на первой итерации цикла.
        RecordV2 legacyA = {};
        RecordV2 legacyB = {};
        const bool legacyValidA = readSlotLegacy(0, legacyA);
        const bool legacyValidB = readSlotLegacy(1, legacyB);
        const RecordV2* legacyChosen = nullptr;
        uint16_t legacySlot = 0;
        if (legacyValidA && legacyValidB) {
            if (static_cast<int32_t>(legacyA.seq - legacyB.seq) >= 0) {
                legacyChosen = &legacyA;
                legacySlot = 0;
            } else {
                legacyChosen = &legacyB;
                legacySlot = 1;
            }
        } else if (legacyValidA) {
            legacyChosen = &legacyA;
            legacySlot = 0;
        } else if (legacyValidB) {
            legacyChosen = &legacyB;
            legacySlot = 1;
        }
        if (legacyChosen != nullptr) {
            current.alarmActive = legacyChosen->alarmActive != 0;
            current.statusSinceEpoch = legacyChosen->statusSinceEpoch;
            current.durationSec = legacyChosen->durationSec;
            haveRecord = true;
            nextSeq = legacyChosen->seq + 1;
            nextSlot = static_cast<uint16_t>((legacySlot + 1) % SLOT_COUNT);
            dirty = true;
            return;
        }
        // В слотах может лежать запись другого поколения (другая дата в
        // config.h). Стираем её, чтобы она не «всплыла» при возврате старой
        // даты, и засеваем хранилище заново.
        if ((slotA.magic == RECORD_MAGIC
                && (slotA.version == RECORD_VERSION || slotA.version == RECORD_VERSION_LEGACY))
            || (slotB.magic == RECORD_MAGIC
                && (slotB.version == RECORD_VERSION || slotB.version == RECORD_VERSION_LEGACY))) {
            erase();
        }
        return;
    }

    current.alarmActive = chosen->alarmActive != 0;
    current.statusSinceEpoch = chosen->statusSinceEpoch;
    current.durationSec = chosen->durationSec;
    currentSettings = sanitizeSettings(StoredSettings{
        chosen->animationMode, chosen->ledEnabled != 0, chosen->brightnessPercent});
    haveRecord = true;
    nextSeq = chosen->seq + 1;
    nextSlot = static_cast<uint16_t>((chosenSlot + 1) % SLOT_COUNT);
}

bool isAvailable() {
    return available;
}

bool hasRecord() {
    return haveRecord;
}

StoredStatus record() {
    return current;
}

StoredSettings defaultSettings() {
    return makeDefaultSettings();
}

StoredSettings settings() {
    return currentSettings;
}

void saveSettings(const StoredSettings& settings, uint32_t now,
                  bool alarmActive, uint32_t statusSinceEpoch, uint64_t durationMs) {
    // writeStatus() кладёт в запись текущие настройки — сначала заменяем их,
    // потом пишем снимок статуса с новыми значениями.
    currentSettings = sanitizeSettings(settings);
    writeStatus(buildStatus(alarmActive, statusSinceEpoch, durationMs), now);
}

void markDirty() {
    dirty = true;
}

void update(uint32_t now, bool alarmActive, uint32_t statusSinceEpoch, uint64_t durationMs) {
    if (!available) {
        return;
    }
    if (!haveRecord) {
        // Первый запуск после прошивки: сразу фиксируем стартовое состояние.
        writeStatus(buildStatus(alarmActive, statusSinceEpoch, durationMs), now);
        return;
    }
    // Смена статуса или появление epoch-якоря: пишем сразу, чтобы при потере
    // питания не потерять новую точку отсчёта.
    if (dirty) {
        writeStatus(buildStatus(alarmActive, statusSinceEpoch, durationMs), now);
        return;
    }
    // С epoch-якорем снимок длительности не нужен: после перезагрузки
    // счётчик пересчитывается от сохранённого момента смены статуса.
    if (statusSinceEpoch != 0) {
        return;
    }
    // NTP ещё не было: обновляем снимок не чаще STATE_STORE_COMMIT_INTERVAL_MS.
    if (everWritten
        && static_cast<uint32_t>(now - lastWriteMs) < STATE_STORE_COMMIT_INTERVAL_MS) {
        return;
    }
    writeStatus(buildStatus(alarmActive, statusSinceEpoch, durationMs), now);
}

void flush(uint32_t now, bool alarmActive, uint32_t statusSinceEpoch, uint64_t durationMs) {
    writeStatus(buildStatus(alarmActive, statusSinceEpoch, durationMs), now);
}

void erase() {
    if (!available) {
        return;
    }
    for (uint16_t i = 0; i < EEPROM_SIZE; ++i) {
        EEPROM.write(i, 0);
    }
    EEPROM.commit();
    haveRecord = false;
    dirty = false;
    everWritten = false;
    current = {};
    currentSettings = makeDefaultSettings();
    nextSeq = 1;
    nextSlot = 0;
    lastWriteMs = 0;
}

}  // namespace StateStore

#endif  // STATE_STORE_ENABLED
