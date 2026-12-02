/* Run the production worker body with deterministic hardware/service doubles. */
#include "../../emu/neo/geo_sd_run.c"
#include <assert.h>

static char trace[128];
static unsigned used,raw;
static int pending,power_request,save_error,launches,manual_calls;
static int loaded_slot;
static unsigned pictures;
static const char *request_extension="sus";
static void record(char c) { assert(used+1<sizeof trace);trace[used++]=c;trace[used]=0; }
volatile int g_genesis_aspect,g_genesis_filter,g_dbg_igm_toggle,g_dbg_force_close;
volatile unsigned g_genesis_aspect_x1000;
int gba_punch_ready;
static fat_vol card={.mounted=1};
static gba_rom_entry game={.name="Test",.type=GBA_CONSOLE_NEO,.first_clus=2,.size=4096};
const char *gba_sd_rom_dir(const gba_rom_entry *entry) { assert(entry==&game);return "/roms/neo"; }
int geo_kpa_begin_selected(fat_vol *v,const char *dir,uint32_t cl,uint32_t size,uint8_t ex,uint32_t mode)
{ assert(v==&card&&!strcmp(dir,"/roms/neo")&&cl==2&&size==4096&&!ex&&mode==1);record('B');return 0; }
void geo_lk_end(void) { record('E'); }
int geo_state_menu_shot(fat_vol *v,const gba_rom_entry *r,unsigned aes,const char *ext)
{ assert(v==&card&&r==&game&&aes==1&&!strcmp(ext,"sus"));++pictures;return 0; }
int geo_session_resume(void) { record('R');return -3; } /* missing: freshly opened game */
int geo_session_suspend(void) { record('S');return save_error; }
int geo_session_save(int32_t n) { (void)n;++manual_calls;return 0; }
int geo_session_load(int32_t n) { loaded_slot=n;++manual_calls;record('L');return 0; }
int geo_session_reset(void) { return 0; }
int geo_session_frame(uint16_t a,uint16_t b) { assert(!a&&!b);record('V');return 0; }
int geo_session_present(void) { return 0; }
int gba_launch_state(char *ext) { ++launches;memcpy(ext,request_extension,4);return pending; }
void gba_rom_set_error(int error) { (void)error;assert(0); }
unsigned pico_input_raw(void) { return raw; }
unsigned pico_input_pad(void) { return 0; }
void pico_input_frame(int paused) { assert(!paused);if(!power_request)g_dbg_force_close=1; }
void pico_input_game(fat_vol *v,int system,const char *name,const struct igm_core *c,int item)
{ assert(v==&card&&system==GBA_CONSOLE_NEO&&name&&c&&item==-1); }
void pico_input_game_end(void) {}
void pico_input_hold_back(void) {}
int pico_igm_on(void) { return 0; }
void pico_igm_open(const struct igm_core *c) { (void)c; }
void pico_igm_dismiss(void) {}
int pico_igm_frame(unsigned keys) { (void)keys;return 0; }
void pico_igm_overlay(int on) { (void)on; }
void ayaneo_menu_audio_silence(void) {}
void ayaneo_joypad_poll(void) {}
unsigned ayaneo_joypad_dpad(void) { return 0; }
void mtk_wdt_restart(void) {}
void ayaneo_menu_overlay(void (*paint)(unsigned *,unsigned,unsigned,unsigned),int on) { (void)paint;(void)on; }
void ayaneo_menu_overlay_mark_dirty(void) {}
void ayaneo_fill(unsigned *b,unsigned p,int x,int y,int w,int h,unsigned c)
{ (void)b;(void)p;(void)x;(void)y;(void)w;(void)h;(void)c; }
int ayaneo_text(unsigned *b,unsigned p,int x,int y,int scale,unsigned c,const char *s)
{ (void)b;(void)p;(void)x;(void)y;(void)scale;(void)c;(void)s;return 0; }
int ayaneo_brightness_pct(void) { return 50; }
int ayaneo_brightness_step(int n) { return n; }
int ayaneo_gbc_audio_get_volume(void) { return 50; }
void ayaneo_gbc_audio_set_volume(int n) { (void)n; }
void ayaneo_gbc_osd_show(int n,int v) { (void)n;(void)v; }
void ayaneo_menu_settings_persist(void) { record('T'); }
void ayaneo_settings_persist_flush(void) { record('F'); }
void ayaneo_resume_mark(const char *name) { assert(!strcmp(name,"Test"));record('M'); }
void ayaneo_resume_clear(void) { record('C'); }
int ayaneo_volume_dir(void) { return 0; }
int ayaneo_power_hold(int menu_open,int allow) { assert(!menu_open&&allow);return power_request; }
void ayaneo_power_off_now(void) { record('P'); }
void card_writer_flush(void) {}
int priamry_display_wait_for_vsync(void) { return 0; }
void ayaneo_fps_tick(void) {}

static void run_request(int resume,unsigned buttons,int power,int fail,
                        const char *extension,int expected_load,const char *expected)
{
    used=0;trace[0]=0;launches=manual_calls=0;pictures=0;
    request_extension=extension;loaded_slot=-1;
    pending=resume;raw=buttons;power_request=power;save_error=fail;
    vol=&card;rom=&game;launch_mode=1;
    session_body();
    assert(launches==1&&manual_calls==(expected_load>=0));
    assert(loaded_slot==expected_load);
    assert(pictures==(unsigned)(power&&!fail));
    if(expected_load>=0) assert(slot==expected_load);
    if(strcmp(trace,expected))fprintf(stderr,"got %s expected %s\n",trace,expected);
    assert(!strcmp(trace,expected));
}
static void run_case(int resume,unsigned buttons,int power,int fail,const char *expected)
{ run_request(resume,buttons,power,fail,"sus",-1,expected); }
int main(void)
{
    run_case(1,0,0,0,"BRSE");
    run_case(1,1u<<PB_B,0,0,"BSE"); /* consume request even on B-fresh */
    run_case(0,0,0,0,"BSE");
    run_case(1,0,1,0,"BRVSEMTFP");
    run_case(1,0,1,-1,"BRVSECTFP"); /* no boot resume mark after failed save */
    run_request(1,0,0,0,"st0",0,"BLSE");
    run_request(1,0,0,0,"st7",7,"BLSE");
    run_request(1,0,0,0,"st9",9,"BLSE");
    run_request(1,1u<<PB_B,0,0,"st7",-1,"BSE");
    run_request(0,0,0,0,"st7",-1,"BSE");
    run_request(1,0,0,0,"stx",-1,"BSE");
    puts("Neo Geo worker suspend/resume ordering and manual-slot isolation passed");
    return 0;
}
