/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SATURN_STATE_FILE_H
#define SATURN_STATE_FILE_H
#include "../../cores/yabause-pico/lk_api.h"
#define SATURN_SLOT_MANUAL_COUNT 10u
#define SATURN_SLOT_SUSPEND 10u
#define SATURN_SLOT_HEADER 320u
#define SATURN_SLOT_SCRATCH (1024u*1024u)
#define SATURN_SLOT_BUFFER_MIN (SATURN_SLOT_HEADER+SATURN_LK_CAPTURE_MAX+SATURN_SLOT_SCRATCH)
#define SATURN_SLOT_DIR "/states/saturn"
/* The owner supplies a disjoint reserved work span. Payload starts at +320,
 * the final 1 MiB is verification scratch, never part of a persisted file.
 * Exactly two banks per logical slot, selected by verified generation.
 * Each bank binds the exact module image CRC, slot, game path key, and
 * SATCAP04 build/architecture/CRC. This is integrity, not authentication.
 * Do not pass read bytes to a core until its independent live preflight.
 * Returns 0, -1 arguments, -3 format/mismatched identity, -5 I/O/missing.
 * Successful read sets *bytes to raw payload length. Failure sets it to 0.
 * A failed write never overwrites the newest fully verified bank. */
/* The suspend record also contains the already-validated launch selection.
 * Reading this metadata never loads any guest bytes. Its CRC is not trust:
 * the normal owner/module/BIOS and complete state checks still run on load. */
struct saturn_slot_profile {char bios[256];uint32_t pal,cart_ram_mib,backup;};
int saturn_slot_resume_peek(fat_vol *,uint64_t,unsigned candidate,struct saturn_slot_profile *);
uint64_t saturn_slot_game_key(const char *media_path);
/* One directory scan, no payload I/O. Bit n means a file exists for
 * manual slot n, not that it can be restored. Negative means unknown. */
int saturn_slot_inventory(fat_vol *,uint64_t);
int saturn_slot_file_write(fat_vol *,uint64_t,uint32_t,unsigned,void *,size_t,size_t,const struct saturn_slot_profile *);
int saturn_slot_file_read(fat_vol *,uint64_t,uint32_t,unsigned,void *,size_t,size_t *,const struct saturn_slot_profile *);
#endif
