#ifndef BUTTON_H
#define BUTTON_H

#include "Board.h"

#define DEBOUNCE_INTERVAL    50
#if defined(BOARD_V3S)
// Two gestures: a click (any release before the hold) and a hold; the longer hold sleeps
#define LONG_PRESS_INTERVAL      800
#define SHORT_PRESS_INTERVAL     LONG_PRESS_INTERVAL
#define VERY_LONG_PRESS_INTERVAL 3000
#else
#define SHORT_PRESS_INTERVAL 500
#define LONG_PRESS_INTERVAL  2000
#endif

class ButtonTracker {
  public:
    struct State {
      bool isPressed;       // Current pressed state (after debounce)
      bool wasClicked;      // Released after <0.5s press
      bool wasShortPressed; // Released after >0.5s press
      bool isLongPressed;   // Still pressed after LONG_PRESS_INTERVAL
#if defined(BOARD_V3S)
      bool isVeryLongPressed; // Still pressed after VERY_LONG_PRESS_INTERVAL
#endif
    };

  ButtonTracker();
  void reset();
  State update(bool currentState, unsigned int debounceInterval = DEBOUNCE_INTERVAL);

  private:
    bool lastState; // Last raw input state
    bool lastStableState; // Last debounced state
    unsigned long lastDebounceTime;
    unsigned long pressStartTime;
};

#endif
