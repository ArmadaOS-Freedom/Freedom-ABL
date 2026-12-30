// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "menu_control.h"
void menu_usb_open(void);
RemoteKey menu_usb_poll(const char *status,BOOLEAN main_menu);
BOOLEAN menu_usb_close(void);
