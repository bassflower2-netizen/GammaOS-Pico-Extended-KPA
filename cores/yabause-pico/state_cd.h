/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SATURN_STATE_CD_H
#define SATURN_STATE_CD_H
#include "state_envelope.h"

/* In addition to CS2 v2. This record never contains host pointers. */
int saturn_cd_capture(void **target);
int saturn_cd_check(const uint8_t *data,const struct saturn_state_envelope *env);
void saturn_cd_apply(const uint8_t *data,const struct saturn_state_envelope *env);
#endif
