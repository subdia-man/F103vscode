#ifndef _LCD_KEY_CONTROLLER_H
#define _LCD_KEY_CONTROLLER_H

#include "ButtonControl.hpp"
#include "ButtonDrawerAnimator.hpp"
#include "LcdExplorer.hpp"

class LcdKeyController {
    LcdOutStateMachine* _lcdOutStateMachine;
    ButtonControl* _buttonControl;
    LcdExplorer* _lcdExplorer;

public:
    LcdKeyController(LcdOutStateMachine& lcdOutStateMachine, ButtonControl& buttonControl, LcdExplorer& lcdExplorer)
        : _lcdOutStateMachine(&lcdOutStateMachine), _buttonControl(&buttonControl), _lcdExplorer(&lcdExplorer) {}
    ~LcdKeyController() {}

    void Step();
};

#endif //_LCD_KEY_CONTROLLER_H