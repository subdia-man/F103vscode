#include "LcdKeyController.hpp"

void LcdKeyController::Step() {
    Button button = _buttonControl->Filter();
    if (button == Button::NoOne) {
        return;
    }

    LcdOutState state = _lcdOutStateMachine->GetState();
    if (state == LcdOutState::Deinitted) {
        _lcdOutStateMachine->SetState(LcdOutState::SystemLoad);
        return;
    }

    // Передаём нажатую кнопку в LcdExplorer (обработается в задаче UI)
    _lcdExplorer->EnqueueKeyEvent(button);
}