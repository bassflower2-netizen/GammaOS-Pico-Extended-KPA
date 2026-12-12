/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SATURN_CART_PATH_H
#define SATURN_CART_PATH_H
#include "../gba/fat_ro.h"
int saturn_cart_path(fat_vol *,const char *,uint32_t,uint32_t,uint8_t,char *,uint32_t);
#endif
