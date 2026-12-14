// ui.h — the control box screens. Verdict first: the owner sees what is
// wrong and what will happen, before any number.
#pragma once
#include <Arduino.h>

enum Screen : uint8_t { SCR_VERDICT = 0, SCR_LAYERS = 1, SCR_ROBOT = 2, SCR_SETUP = 3, SCR_COUNT = 4 };

void uiBegin(bool forceTouchCal);
void uiTick();               // redraw when needed (and read touch, if built with TOUCH_CS)
void uiNextScreen();
void uiCleanButton();        // physical "Clean now": opens the confirm, or confirms
void uiModeButton();         // physical "Screen": next screen, or cancel the confirm
