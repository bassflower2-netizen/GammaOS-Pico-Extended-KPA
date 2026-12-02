#ifndef LK_GEO_SESSION_H
#define LK_GEO_SESSION_H
#include "geo_core_loader.h"
#include "geo_video.h"
/* Caller owns the shared overlay and all three disjoint buffers exclusively
 * until end() returns. All calls and synchronous callbacks on one thread.
 * No allocation or automatic selection of physical addresses here. */
#define GEO_SESSION_HEAP_MIN (64u*1024u*1024u)
#define GEO_SESSION_SCRATCH_MIN (4u*1024u*1024u)
struct geo_session_memory {
    void *heap; uint32_t heap_size;
    void *scratch; uint32_t scratch_size;
    uint16_t *video; uint32_t video_pixels;
};
/* Partition an already reserved, exclusively owned arena. No reservation
 * or ownership transfer is performed. On failure output is unchanged. */
int geo_session_partition(void *arena,uint32_t bytes,struct geo_session_memory *result);
/* Additional preflight for the launcher: all still-live ranges must be
 * supplied by the caller. Does not acquire ownership or park workers.
 * On failure result is unchanged. */
struct geo_session_range { uintptr_t base; uint32_t bytes; };
int geo_session_partition_checked(void *arena,uint32_t bytes,
                                  const struct geo_session_range *live,uint32_t count,
                                  struct geo_session_memory *result);
struct geo_session_output {
    void (*present)(const uint16_t *,uint32_t,uint32_t);
    void (*audio)(const int16_t *,uint32_t,uint32_t);
    void (*log)(const char *);
};
int geo_session_begin(fat_vol *,const char *,uint32_t,
                      const struct geo_session_memory *,
                      const struct geo_blob_host *,
                      const struct geo_session_output *);
/* Start using a platform-reserved exclusive arena. Caller retains ownership
 * until end returns; no fallback to unreserved physical memory. */
int geo_session_begin_arena(fat_vol *v,const char *path,uint32_t mode,
                            void *arena,uint32_t bytes,
                            const struct geo_blob_host *host,
                            const struct geo_session_output *o);
/* Resolve the scanner's exact FAT identity before touching the overlay.
 * -6 means the selection could not be resolved; other errors are as above.
 * No truncated display name or automatic physical allocation is used. */
int geo_session_begin_selected(fat_vol *v,const char *dir,
                               uint32_t first_clus,uint32_t size,uint8_t ex_nofat,
                               uint32_t mode,void *arena,uint32_t bytes,
                               const struct geo_blob_host *host,
                               const struct geo_session_output *o);
/* Checked launcher entry: reject live-range overlap before any SD access. */
int geo_session_begin_selected_checked(fat_vol *v,const char *dir,
                               uint32_t first_clus,uint32_t size,uint8_t ex_nofat,
                               uint32_t mode,void *arena,uint32_t bytes,
                               const struct geo_session_range *live,uint32_t count,
                               const struct geo_blob_host *host,
                               const struct geo_session_output *o);
/* Present the cached frame while the in-game menu pauses emulation. */
int geo_session_present(void);
int geo_session_frame(uint16_t,uint16_t);
int geo_session_reset(void);
int geo_session_save(int32_t);
int geo_session_load(int32_t);
/* Automatic state uses its own native .SUS file, separate from manual 0..9. */
int geo_session_suspend(void);
int geo_session_resume(void);
int geo_session_timing(uint32_t *,uint32_t *);
void geo_session_end(void);
#endif
