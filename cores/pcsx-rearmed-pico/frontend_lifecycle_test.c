/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Actual frontend with deterministic buttons and a failing worker boundary. */
#include "../../emu/ps1/ps1_sd_run.c"
#include <assert.h>
static unsigned buttons[256],used,cursor,raw,frames,presents,closes,starts,pauses,unpauses;
static int live_input,live_overlay,leased,dirty_cards,close_error,save_error,begin_error,frame_error;
static int existing_cards,retained_failure,powered,errors,rich,rich_frames,pending_writer;
static uint32_t expected_cd=1;
volatile int g_genesis_aspect,g_genesis_filter,g_dbg_igm_toggle,g_dbg_force_close;
int gba_punch_ready;
static fat_vol card={.mounted=1};
static gba_rom_entry game={.name="Selected",.type=GBA_CONSOLE_PS1,.first_clus=2,.size=4096};
static void key(unsigned k) { assert(used+2<256);buttons[used++]=k;buttons[used++]=0; }
static void down(unsigned n) { while(n--) key(1u<<PB_DOWN); }
static void cold_start(void) { buttons[used++]=0;down(4);key(1u<<PB_A); }
static void reset_test(void)
{
    memset(buttons,0,sizeof buttons);used=cursor=raw=frames=presents=closes=starts=pauses=unpauses=0;
    live_input=live_overlay=leased=dirty_cards=close_error=save_error=begin_error=frame_error=0;
    existing_cards=retained_failure=powered=errors=rich=rich_frames=pending_writer=0;
    vol=&card;rom=&game;memset(&launch,0,sizeof launch);launch.volume=&card;launch.cd=expected_cd;
    menu=rich_menu=selection=exit_game=fault=poweroff=dirty=0;status[0]=0;g_dbg_force_close=0;
    setup_menu();
}
void enter_critical_section(void) {}
void exit_critical_section(void) {}
const char *gba_sd_rom_dir(const gba_rom_entry *r) { assert(r==&game);return "/roms/ps1"; }
int ps1_cart_path(fat_vol *v,const char *dir,uint32_t cl,uint32_t sz,uint8_t ex,char *out,uint32_t cap,uint32_t *cd)
{ assert(v==&card&&!strcmp(dir,"/roms/ps1")&&cl==2&&sz==4096&&!ex&&cap==256);strcpy(out,"/roms/ps1/Selected.cue");*cd=expected_cd;return 0; }
int fat_open(fat_vol *v,const char *name,fat_file *f)
{ assert(v==&card && strstr(name,"/saves/ps1/CARD"));memset(f,0,sizeof *f);return existing_cards?0:-1; }
int ps1_worker_begin(const struct ps1_launch *q)
{ assert(q->volume==&card&&q->cd==expected_cd&&!q->region&&!q->fractional&&!q->card_enabled&&!q->card_create);++starts;leased=!begin_error||retained_failure;return begin_error; }
int ps1_worker_retained(void) { return leased; }
int ps1_worker_frame(uint16_t a,uint16_t b) { assert(leased&&!menu&&!a&&!b);++frames;return frame_error; }
int ps1_worker_present(void) { assert(leased&&menu);++presents;return fault?-3:0; }
int ps1_worker_pause(uint32_t p) { assert(leased);if(p)++pauses;else ++unpauses;return 0; }
int ps1_worker_reset(void) { assert(leased);return dirty_cards?-4:0; }
int ps1_worker_card_dirty(void) { assert(leased);return dirty_cards; }
int ps1_worker_card_save(uint32_t k) { assert(leased&&k<2);if(!save_error)dirty_cards&=~(1u<<k);return save_error; }
int ps1_worker_snapshot_drop(void) { assert(leased);return 0; }
int ps1_worker_snapshot_capture(void) { assert(leased);return 0; }
int ps1_worker_snapshot_restore(void) { assert(leased);dirty_cards=3;return 0; }
int ps1_worker_end(uint32_t discard)
{
    assert(leased&&!live_input&&!live_overlay);++closes;
    if(close_error) return close_error;
    if(dirty_cards&&!discard) return -4;
    leased=0;return 0;
}
int gba_launch_state(char *e) { memcpy(e,"sus",4);return 1; }
void gba_rom_set_error(int e) { assert(e==RA_ERR_START);++errors; }
void ayaneo_joypad_poll(void) { assert(cursor<used);raw=buttons[cursor++]; }
unsigned pico_input_raw(void) { return raw; }
unsigned pico_input_pad(void) { return 0; }
void pico_input_frame(int paused) { assert(live_input);assert(paused==menu); }
void pico_input_game(fat_vol *v,int s,const char *name,const struct igm_core *c,int sp)
{ assert(v==&card&&s==GBA_CONSOLE_PS1&&!strcmp(name,"Selected")&&c==&igm&&sp==-1);live_input=1; }
void pico_input_game_end(void) { live_input=0; }
void pico_input_hold_back(void) {}
int pico_igm_on(void) { return rich; }
void pico_igm_open(const struct igm_core *c) { assert(c==&igm); }
void pico_igm_dismiss(void) {}
int pico_igm_frame(unsigned keys)
{ ++rich_frames;if(keys&IGM_K_A)return change(LM_EXIT,0,1)?0:-1;return -1; }
void pico_igm_overlay(int on) { live_overlay=on; }
void ayaneo_menu_overlay(void (*p)(unsigned *,unsigned,unsigned,unsigned),int on)
{ (void)p;live_overlay=on; }
void ayaneo_menu_overlay_mark_dirty(void) {}
void ayaneo_menu_audio_silence(void) {}
unsigned ayaneo_joypad_dpad(void) { return 0; }
unsigned *ayaneo_canvas_back(unsigned *p,unsigned *w,unsigned *h)
{ static unsigned b;*p=*w=960;*h=640;return &b; }
void ayaneo_canvas_present(void) {}
void ayaneo_fill(unsigned *b,unsigned p,int x,int y,int w,int h,unsigned c)
{ (void)b;(void)p;(void)x;(void)y;(void)w;(void)h;(void)c; }
int ayaneo_text(unsigned *b,unsigned p,int x,int y,int scale,unsigned c,const char *s)
{ (void)b;(void)p;(void)x;(void)y;(void)scale;(void)c;(void)s;return 0; }
int ayaneo_brightness_pct(void) { return 50; }
int ayaneo_brightness_step(int n) { return n; }
int ayaneo_gbc_audio_get_volume(void) { return 50; }
void ayaneo_gbc_audio_set_volume(int n) { (void)n; }
void ayaneo_gbc_osd_show(int n,int v) { (void)n;(void)v; }
void ayaneo_menu_settings_persist(void) {}
void ayaneo_settings_persist_flush(void) {}
void ayaneo_resume_clear(void) { assert(leased); }
int ayaneo_volume_dir(void) { return 0; }
int ayaneo_power_hold(int m,int a) { assert(a&&m==menu);return 0; }
void ayaneo_power_off_now(void) { assert(!leased&&!live_input&&!live_overlay);++powered; }
void card_writer_flush(void) {}
int card_writer_pending(void) { return pending_writer; }
int priamry_display_wait_for_vsync(void) { return 0; }
void ayaneo_fps_tick(void) {}
void mtk_wdt_restart(void) {}
int main(void)
{
    reset_test();buttons[used++]=0;key(1u<<PB_B);
    session_body();assert(!starts&&!leased&&!live_input); /* cancel before admission */
    reset_test();existing_cards=1;buttons[used++]=0;
    key(1u<<PB_A);down(1);key(1u<<PB_A);down(1);key(1u<<PB_A);
    down(1);key(1u<<PB_A);down(1);key(1u<<PB_A);
    assert(cold_options() && launch.region==1 && launch.fractional==1 &&
           launch.card_enabled==3 && launch.card_create==3); /* only explicit New */
    reset_test();cold_start();key(1u<<PB_MENU);down(8);key(1u<<PB_A);
    session_body();assert(starts==1&&frames>0&&presents>2&&pauses==1&&closes==1&&!leased&&!live_input);
    reset_test();rich=1;cold_start();key(1u<<PB_MENU);key(1u<<PB_A);
    session_body();assert(rich_frames&&closes==1&&!leased);
    reset_test();begin_error=-3;cold_start();
    session_body();assert(errors==1&&starts==1&&!leased&&!closes);
    reset_test();begin_error=-3;retained_failure=1;cold_start();down(8);key(1u<<PB_A);
    session_body();assert(!errors&&!frames&&closes==1&&!leased); /* must not return with retained launch */
    reset_test();frame_error=-3;cold_start();down(8);key(1u<<PB_A);
    session_body();assert(frames==1&&closes==1&&!leased); /* no more guest frames after failure */
    reset_test();leased=1;dirty_cards=3;launch.card_enabled=3;bind_input();live_overlay=1;
    assert(!finish(0)&&leased&&live_input&&menu&&!exit_game&&dirty_cards==3);
    save_error=-5;change(LM_CARDS,0,1);assert(dirty_cards==3&&strstr(status,"failed"));
    save_error=0;change(LM_CARDS,0,1);assert(!dirty_cards);assert(finish(0)&&!leased&&!live_input);
    reset_test();leased=1;dirty_cards=3;launch.card_enabled=3;pending_writer=1;bind_input();
    change(LM_CARDS,0,1);assert(dirty_cards==3&&strstr(status,"busy"));
    assert(!finish(1)&&leased&&!closes&&live_input); /* never release while writer remains active */
    pending_writer=0;assert(finish(1)&&!leased&&closes==1);
    reset_test();leased=1;close_error=-5;bind_input();assert(!finish(1)&&leased&&live_input&&!exit_game);
    close_error=0;assert(finish(1)&&!leased);
    reset_test();leased=1;dirty_cards=3;poweroff=1;bind_input();assert(!finish(0)&&!powered&&leased);
    assert(finish(1)&&powered==1&&!leased); /* power off only after successful explicit close */
    reset_test();expected_cd=0;launch.cd=0;setup_menu();
    assert(n_simple==8&&igm.save_item==-1&&igm.load_item==-1);
    for(int i=0;i<igm.nrows;i++) assert(rows[i].item!=LM_CAPTURE&&rows[i].item!=LM_RESTORE);
    expected_cd=1;reset_test();launch.card_enabled=3;leased=1;change(LM_RESTORE,0,1);assert(dirty_cards==3);
    puts("PS1 actual frontend cancellation, both menus, paused present, faults, dirty/save/discard/power retention passed");return 0;
}
