#ifndef BLE_TERMINAL_H
#define BLE_TERMINAL_H

#include <bluefruit.h>

extern BLEUart bleuart;

class BLETerminal {
public:
    static void begin();
    static void poll();
};

#endif // BLE_TERMINAL_H
