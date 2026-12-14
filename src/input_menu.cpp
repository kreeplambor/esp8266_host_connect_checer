#include "input_menu.h"

#include <EncButton.h>

#include "config.h"
#include "display_manager.h"

namespace {

Button button;

bool menuOpenState = false;
bool displayOffState = false;
uint8_t selectedIndex = 0;  // 0 Анимация, 1 Светодиод, 2 Яркость, 3 Выход
uint32_t lastActivityMs = 0;

constexpr uint8_t kItemExit = 3;
constexpr uint8_t kItemCount = 4;

// EncButton hasClicks(n) требует ровно n кликов: серия из 6 быстрых
// нажатий вместо 5 его не триггерит. Для eco допускаем 5 и больше.
bool hasAtLeastClicks(uint8_t num) {
    return button.hasClicks() && button.getClicks() >= num;
}

void drawMenu(const StoredSettings& settings) {
    DisplayManager::showMenu(selectedIndex, settings.animationMode,
                             settings.ledEnabled, settings.brightnessPercent);
}

void closeMenu(InputMenu::Events& events) {
    if (!menuOpenState) {
        return;
    }
    menuOpenState = false;
    events.menuClosed = true;
    // Дисплейный слой тоже должен выйти из режима Menu: иначе его
    // showStatus/showChecking продолжат подавлять отрисовку и экран
    // останется на кадре меню при закрытом меню.
    DisplayManager::exitMenu();
    Serial.println(F("[MENU] closed"));
}

void cycleValue(StoredSettings& settings, uint8_t index) {
    switch (index) {
        case 0:
            settings.animationMode = static_cast<uint8_t>(
                (settings.animationMode + 1) % (ANIM_MODE_GLITCH + 1));
            break;
        case 1:
            settings.ledEnabled = !settings.ledEnabled;
            break;
        case 2: {
            uint16_t percent = static_cast<uint16_t>(settings.brightnessPercent)
                               + BRIGHTNESS_STEP_PERCENT;
            if (percent > BRIGHTNESS_MAX_PERCENT) {
                percent = BRIGHTNESS_MIN_PERCENT;
            }
            settings.brightnessPercent = static_cast<uint8_t>(percent);
            break;
        }
        default:
            break;
    }
}

}  // namespace

namespace InputMenu {

void init() {
    button.init(PIN_FLASH_BUTTON, INPUT_PULLUP);
    button.setBtnLevel(LOW);
    button.setDebTimeout(BUTTON_DEBOUNCE_MS);
    button.setClickTimeout(BUTTON_CLICK_TIMEOUT_MS);
    button.setHoldTimeout(BUTTON_HOLD_TIMEOUT_MS);
}

Events update(uint32_t nowMs, StoredSettings& settings) {
    Events events;
    button.tick();

    if (displayOffState) {
        // Eco: пять (или больше) кликов — выход в обычный режим; любое
        // другое нажатие просто показывает часы ещё на окно (main).
        if (hasAtLeastClicks(5)) {
            displayOffState = false;
            events.displayOffToggled = true;
            Serial.println(F("[BTN] 5 clicks: display on"));
            return events;
        }
        if (button.press()) {
            events.ecoClockRequested = true;
            Serial.println(F("[BTN] press in eco: clock window"));
        }
        return events;
    }

    if (menuOpenState) {
        if (button.pressing()) {
            lastActivityMs = nowMs;
        }
        if (static_cast<uint32_t>(nowMs - lastActivityMs) >= MENU_TIMEOUT_MS) {
            closeMenu(events);
            return events;
        }
        if (button.hold()) {
            lastActivityMs = nowMs;
            if (selectedIndex == kItemExit) {
                closeMenu(events);
            } else {
                cycleValue(settings, selectedIndex);
                events.settingsChanged = true;
                drawMenu(settings);
                Serial.printf("[MENU] item=%u hold: anim=%u led=%d bright=%u%%\n",
                              static_cast<unsigned>(selectedIndex),
                              static_cast<unsigned>(settings.animationMode),
                              settings.ledEnabled ? 1 : 0,
                              static_cast<unsigned>(settings.brightnessPercent));
            }
            return events;
        }
        if (button.click()) {
            // Короткий клик циклически проходит все пункты, включая «Выход»;
            // выход из меню — только длинное нажатие на пункте «Выход».
            lastActivityMs = nowMs;
            selectedIndex = static_cast<uint8_t>((selectedIndex + 1) % kItemCount);
            drawMenu(settings);
            Serial.printf("[MENU] next item=%u\n",
                          static_cast<unsigned>(selectedIndex));
            return events;
        }
        return events;
    }

    if (hasAtLeastClicks(5)) {
        displayOffState = true;
        events.displayOffToggled = true;
        Serial.println(F("[BTN] 5 clicks: display off (eco)"));
        return events;
    }
    if (button.hasClicks(3)) {
        menuOpenState = true;
        selectedIndex = 0;
        lastActivityMs = nowMs;
        events.menuOpened = true;
        drawMenu(settings);
        Serial.println(F("[BTN] 3 clicks: menu opened"));
        return events;
    }
    return events;
}

bool menuOpen() {
    return menuOpenState;
}

bool displayOff() {
    return displayOffState;
}

}  // namespace InputMenu
