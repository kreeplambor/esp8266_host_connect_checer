#include "config.h"
#include "state_store.h"

#ifdef STATE_STORE_ENABLED

#include <EEPROM.h>

namespace {

constexpr uint32_t RECORD_MAGIC = 0x48435354UL;  // "HCST"
constexpr uint16_t RECORD_VERSION = 2;
constexpr uint16_t SLOT_SIZE = 32;
constexpr uint16_t SLOT_COUNT = 2;
constexpr uint16_t EEPROM_SIZE = SLOT_SIZE * SLOT_COUNT;

// Внимание: размер структуры жёстко фиксирован (32 байта), иначе слоты
// разъедутся по смещениям. Поля-резервы нужны для выравнивания.
struct Record {
    uint32_t magic;
    uint16_t version;
    uint8_t alarmActive;
    uint8_t reserved;
    uint32_t statusSinceEpoch;
    uint32_t durationSec;
    uint32_t seq;
    uint32_t seedEpoch;  // дата из config.h, с которой засеяна запись
    uint32_t reserved3;
    uint32_t crc;
};

static_assert(sizeof(Record) == SLOT_SIZE, "Record must be exactly SLOT_SIZE bytes");

bool available = false;
bool haveRecord = false;
bool dirty = false;
bool everWritten = false;
StoredStatus current = {};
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
        // В слотах может лежать запись другого поколения (другая дата в
        // config.h). Стираем её, чтобы она не «всплыла» при возврате старой
        // даты, и засеваем хранилище заново.
        if ((slotA.magic == RECORD_MAGIC && slotA.version == RECORD_VERSION)
            || (slotB.magic == RECORD_MAGIC && slotB.version == RECORD_VERSION)) {
            erase();
        }
        return;
    }

    current.alarmActive = chosen->alarmActive != 0;
    current.statusSinceEpoch = chosen->statusSinceEpoch;
    current.durationSec = chosen->durationSec;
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
    nextSeq = 1;
    nextSlot = 0;
    lastWriteMs = 0;
}

}  // namespace StateStore

#endif  // STATE_STORE_ENABLED
