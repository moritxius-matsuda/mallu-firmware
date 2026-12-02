/* Settings screen: three columns  Groups | Setting | Config */
#ifndef MENU_H
#define MENU_H

#include "driver/keyboard.h"

typedef enum {
    MENU_STAY,      // still in the menu
    MENU_RETUNE,    // still in the menu, a radio setting changed
    MENU_CLOSED     // menu left
} MenuResult_t;

void         MENU_Open(void);
MenuResult_t MENU_Key(KEY_Code_t key, uint32_t now);
void         MENU_Draw(uint32_t now);

#endif
