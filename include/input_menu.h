#pragma once

#include <Arduino.h>

#include "state_store.h"

// Кнопка FLASH (GPIO0), меню настроек и eco-режим из пяти кликов.
// Модуль только распознаёт жесты и ведёт пункты меню; применение и
// сохранение настроек — решение main.cpp (события ниже).
namespace InputMenu {

struct Events {
    bool settingsChanged = false;     // значение пункта изменено (уже в settings)
    bool displayOffToggled = false;   // eco вкл/выкл переключился
    bool ecoClockRequested = false;   // нажатие в eco: показать часы на окно
    bool menuOpened = false;
    bool menuClosed = false;          // выход или таймаут бездействия
};

void init();

// Вызывать один раз за итерацию loop() до остальных обработчиков.
// settings — текущие настройки; при смене значения модуль меняет их здесь
// и ставит settingsChanged, main.cpp после этого сохраняет и применяет.
Events update(uint32_t nowMs, StoredSettings& settings);

bool menuOpen();
bool displayOff();

}  // namespace InputMenu
