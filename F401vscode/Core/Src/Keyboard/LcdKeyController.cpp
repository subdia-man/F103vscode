#include "LcdKeyController.hpp"
#include "LcdExplorer.hpp"

void LcdKeyController::Step() {
    Button button = _buttonControl->Filter();
    if (button == Button::NoOne) {
        return;
    }

    if (_lcdOutStateMachine->GetState() != LcdOutState::Deinitted) {
        _lcdExplorer->EnqueueKeyEvent(button);
    }
}