#pragma once

#include <Arduino.h>

// Запись о последнем статусе: переживает перезагрузку и потерю питания.
struct StoredStatus {
    bool alarmActive;           // была ли активна авария
    uint32_t statusSinceEpoch;  // epoch-секунды момента смены статуса; 0 = неизвестен
    uint32_t durationSec;       // снимок счётчика на момент записи
};

#ifdef STATE_STORE_ENABLED

namespace StateStore {
    void init(uint32_t seedEpoch);
    bool isAvailable();
    bool hasRecord();
    StoredStatus record();

    // Статус изменился — запись будет обновлена на ближайшем loop().
    void markDirty();

    // Вызывается из loop(): сохраняет, если есть изменения и прошёл интервал,
    // либо если валидной записи ещё нет (первый запуск после прошивки).
    void update(uint32_t now, bool alarmActive, uint32_t statusSinceEpoch, uint64_t durationMs);

    // Принудительная запись: первый запуск после прошивки и тестовый хук.
    void flush(uint32_t now, bool alarmActive, uint32_t statusSinceEpoch, uint64_t durationMs);

    // Стереть записи (тестовый хук).
    void erase();
}

#else

namespace StateStore {
    inline void init(uint32_t) {}
    inline bool isAvailable() { return false; }
    inline bool hasRecord() { return false; }
    inline StoredStatus record() { return StoredStatus(); }
    inline void markDirty() {}
    inline void update(uint32_t, bool, uint32_t, uint64_t) {}
    inline void flush(uint32_t, bool, uint32_t, uint64_t) {}
    inline void erase() {}
}

#endif
