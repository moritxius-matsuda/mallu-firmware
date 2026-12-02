/* Menu with the apps: SMS, Settings, Internet */
#ifndef LAUNCHER_H
#define LAUNCHER_H

#include "driver/keyboard.h"

enum { APP_NONE = -1, APP_SMS = 0, APP_SETTINGS, APP_NET, APP_BACK };

int  LAUNCHER_Key(KEY_Code_t key);   // APP_NONE = stay, APP_BACK = main screen
void LAUNCHER_Draw(int unread);

#endif
