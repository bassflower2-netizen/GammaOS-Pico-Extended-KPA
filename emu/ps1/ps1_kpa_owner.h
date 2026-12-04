/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PICO_PS1_KPA_OWNER_H
#define PICO_PS1_KPA_OWNER_H
#include "ps1_session.h"
/* Call only on the emulator worker after boot reserved the shared high arena.
 * All session calls stay on that worker. The common lease excludes every core,
 * including Neo Geo, until ps1_session_end succeeds. */
int ps1_kpa_begin(const struct ps1_session_request *);
#endif
