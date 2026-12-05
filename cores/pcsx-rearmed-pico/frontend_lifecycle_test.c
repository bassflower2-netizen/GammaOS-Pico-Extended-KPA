/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Actual frontend with deterministic buttons and a failing worker boundary. */
#include "../../emu/ps1/ps1_sd_run.c"
#include <assert.h>
static unsigned buttons[256],used,cursor,raw,frames,presents,closes,starts,pauses,unpauses;
static int live_input,live_overlay,leased,dirty_cards,close_error,save_error,begin_error,frame_error;
static int existing_cards,retained_failure,powered,errors,rich,rich_frames,pending_writer;
static uint32_t expected_cd=1;
static unsigned captured,state_commands,state_saves,state_loads,state_drops,last_state_slot,paint_rows,worker_queries;
static int state_write_error,state_read_error,rich_actions[16],rich_used,rich_cursor,paint_probe;
static int auto_write_error,profile_write_error,profile_clear_error,profile_read_error,auto_read_error;
static unsigned auto_writes,auto_reads,profile_writes,profile_clears,resume_marks,power_request,launch_requests;
static unsigned expected_region,expected_fractional,expected_cards,profile_available;
static int resume_requested=1;
static const char *request_extension="sus";
static struct ps1_resume_profile saved_profile;
static char trace[256];static unsigned trace_used;
static void record(char c) {assert(trace_used+1<sizeof trace);trace[trace_used++]=c;trace[trace_used]=0;}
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
    captured=state_commands=state_saves=state_loads=state_drops=paint_rows=worker_queries=0;
    last_state_slot=UINT32_MAX;state_write_error=state_read_error=rich_used=rich_cursor=paint_probe=0;state_slot=0;
    auto_stopping=auto_stage=auto_writes=auto_reads=profile_writes=profile_clears=resume_marks=power_request=launch_requests=0;
    auto_write_error=profile_write_error=profile_clear_error=profile_read_error=auto_read_error=0;
    expected_region=expected_fractional=expected_cards=profile_available=0;resume_requested=1;request_extension="sus";
    memset(&saved_profile,0,sizeof saved_profile);trace_used=0;trace[0]=0;
    vol=&card;rom=&game;memset(&launch,0,sizeof launch);launch.volume=&card;launch.cd=expected_cd;launch.path="/roms/ps1/Selected.cue";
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
{ assert(q->volume==&card&&q->cd==expected_cd&&q->region==expected_region&&q->fractional==expected_fractional&&q->card_enabled==expected_cards&&!q->card_create);++starts;record('B');leased=!begin_error||retained_failure;return begin_error; }
int ps1_worker_retained(void) { return leased; }
int ps1_worker_frame(uint16_t a,uint16_t b) { assert(leased&&!menu&&!a&&!b);++frames;return frame_error; }
int ps1_worker_present(void) { assert(leased&&menu);++presents;return fault?-3:0; }
int ps1_worker_pause(uint32_t p) { assert(leased);if(p)++pauses;else ++unpauses;return 0; }
int ps1_worker_reset(void) { assert(leased);if(dirty_cards)return PS1_BLOB_DIRTY;captured=0;return 0; }
int ps1_worker_card_dirty(void) { assert(leased);++worker_queries;return dirty_cards; }
int ps1_worker_card_save(uint32_t k) { assert(leased&&k<2);record((char)('1'+k));if(!save_error)dirty_cards&=~(1u<<k);return save_error; }
int ps1_worker_snapshot_drop(void) { assert(leased);record('D');++state_commands;++state_drops;captured=0;return 0; }
int ps1_worker_snapshot_capture(void)
{ assert(leased);record('C');++state_commands;if(captured)return PS1_BLOB_BUSY;captured=1;return 0; }
int ps1_worker_snapshot_restore(void)
{ assert(leased);++state_commands;if(!captured)return PS1_BLOB_ARGUMENT;dirty_cards=(int)launch.card_enabled;return 0; }
int ps1_worker_snapshot_save(uint32_t slot)
{
    assert(leased&&slot<PS1_SESSION_MANUAL_SLOTS);++state_commands;++state_saves;last_state_slot=slot;
    return !captured?PS1_BLOB_ARGUMENT:state_write_error;
}
int ps1_worker_snapshot_load(uint32_t slot)
{
    assert(leased&&slot<PS1_SESSION_MANUAL_SLOTS);++state_commands;++state_loads;last_state_slot=slot;
    if(captured)return PS1_BLOB_BUSY;
    if(dirty_cards)return PS1_BLOB_DIRTY;
    if(state_read_error)return state_read_error;
    captured=1;dirty_cards=(int)launch.card_enabled;return 0;
}
int ps1_worker_snapshot_suspend(void)
{assert(leased&&menu&&captured&&!dirty_cards);record('S');++auto_writes;return auto_write_error;}
int ps1_worker_snapshot_resume(void)
{
    assert(leased&&!frames&&!launch.card_create);record('R');++auto_reads;
    if(auto_read_error)return auto_read_error;
    captured=1;dirty_cards=(int)launch.card_enabled;return 0;
}
int ps1_resume_profile_read(fat_vol *v,const char *path,struct ps1_resume_profile *out)
{
    assert(v==&card&&!strcmp(path,"/roms/ps1/Selected.cue")&&!leased);
    if(profile_read_error)return profile_read_error;
    if(!profile_available)return PS1_BLOB_IO;
    *out=saved_profile;return 0;
}
int ps1_resume_profile_write(fat_vol *v,const char *path,const struct ps1_resume_profile *p)
{
    assert(v==&card&&!strcmp(path,"/roms/ps1/Selected.cue")&&leased&&menu&&captured&&!dirty_cards&&auto_writes);
    record('I');++profile_writes;if(profile_write_error)return profile_write_error;
    saved_profile=*p;profile_available=1;return 0;
}
int ps1_resume_profile_clear(fat_vol *v,const char *path)
{
    assert(v==&card&&!strcmp(path,"/roms/ps1/Selected.cue")&&leased);record('X');++profile_clears;
    if(profile_clear_error)return profile_clear_error;
    profile_available=0;return 0;
}
int ps1_worker_end(uint32_t discard)
{
    assert(leased&&!live_input&&!live_overlay);record('E');++closes;
    if(close_error) return close_error;
    if(dirty_cards&&!discard) return -4;
    leased=0;captured=0;return 0;
}
int gba_launch_state(char *e) {++launch_requests;memcpy(e,request_extension,4);return resume_requested;}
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
{
    ++rich_frames;
    if(keys&IGM_K_A) {
        int item=rich_used?(assert(rich_cursor<rich_used),rich_actions[rich_cursor++]):LM_EXIT;
        return igm.change(item,0,1)?0:-1;
    }
    return -1;
}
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
{
    (void)b;(void)p;(void)c;
    if(paint_probe&&x==196&&scale==2&&y>=142) {assert(y<=412);++paint_rows;assert(s&&*s);}
    return 0;
}
int ayaneo_brightness_pct(void) { return 50; }
int ayaneo_brightness_step(int n) { return n; }
int ayaneo_gbc_audio_get_volume(void) { return 50; }
void ayaneo_gbc_audio_set_volume(int n) { (void)n; }
void ayaneo_gbc_osd_show(int n,int v) { (void)n;(void)v; }
void ayaneo_menu_settings_persist(void) {}
void ayaneo_settings_persist_flush(void) {record('F');}
void ayaneo_resume_clear(void) {}
void ayaneo_resume_mark(const char *name)
{assert(!leased&&profile_available&&!strcmp(name,"Selected"));record('M');++resume_marks;}
int ayaneo_volume_dir(void) { return 0; }
int ayaneo_power_hold(int m,int a) { assert(a&&m==menu);int r=power_request;power_request=0;return r; }
void ayaneo_power_off_now(void) { assert(!leased&&!live_input&&!live_overlay);record('P');++powered; }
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
    session_body();assert(starts==1&&frames>0&&presents>2&&pauses==2&&closes==1&&!leased&&!live_input);
    reset_test();rich=1;cold_start();key(1u<<PB_MENU);key(1u<<PB_A);
    session_body();assert(rich_frames&&closes==1&&!leased);
    reset_test();begin_error=-3;cold_start();
    session_body();assert(errors==1&&starts==1&&!leased&&!closes);
    reset_test();begin_error=-3;retained_failure=1;cold_start();down(8);key(1u<<PB_A);
    session_body();assert(!errors&&!frames&&closes==1&&!leased); /* must not return with retained launch */
    reset_test();frame_error=-3;cold_start();down(8);key(1u<<PB_A);
    session_body();assert(frames==1&&closes==1&&!leased); /* no more guest frames after failure */
    reset_test();leased=1;dirty_cards=3;launch.card_enabled=3;save_error=PS1_BLOB_IO;bind_input();live_overlay=1;
    assert(!finish(0)&&leased&&live_input&&menu&&!exit_game&&dirty_cards==3);
    save_error=-5;change(LM_CARDS,0,1);assert(dirty_cards==3&&strstr(status,"failed"));
    save_error=0;change(LM_CARDS,0,1);assert(!dirty_cards);assert(finish(0)&&!leased&&!live_input);
    reset_test();leased=1;dirty_cards=3;launch.card_enabled=3;pending_writer=1;bind_input();
    change(LM_CARDS,0,1);assert(dirty_cards==3&&strstr(status,"busy"));
    assert(!finish(1)&&leased&&!closes&&live_input); /* never release while writer remains active */
    pending_writer=0;assert(finish(1)&&!leased&&closes==1);
    reset_test();leased=1;close_error=-5;bind_input();assert(!finish(1)&&leased&&live_input&&!exit_game);
    close_error=0;assert(finish(1)&&!leased);
    reset_test();leased=1;dirty_cards=3;launch.card_enabled=3;auto_write_error=PS1_BLOB_IO;poweroff=1;bind_input();assert(!finish(0)&&!powered&&leased);
    assert(finish(1)&&powered==1&&!leased); /* power off only after successful explicit close */
    reset_test();expected_cd=0;launch.cd=0;setup_menu();
    assert(n_simple==8&&igm.save_item==-1&&igm.load_item==-1);
    for(int i=0;i<igm.nrows;i++) assert(!state_item(rows[i].item));
    for(int i=0;i<n_simple;i++) assert(!state_item(simple[i]));
    expected_cd=1;reset_test();launch.card_enabled=3;leased=1;captured=1;change(LM_RESTORE,0,1);assert(dirty_cards==3);
    reset_test();leased=1;menu=1;bind_input();
    assert(n_simple==14&&igm.nrows==16);
    change(LM_SLOT,-1,0);assert(state_slot==9);change(LM_SLOT,1,0);assert(state_slot==0);
    char text[96];assert(!strcmp(value(LM_SLOT,text),"1 / 10"));
    change(LM_STATE_SAVE,0,1);assert(strstr(status,"Capture")&&!captured&&!fault);
    change(LM_CAPTURE,0,1);change(LM_CAPTURE,0,1);assert(captured&&!state_drops&&strstr(status,"retained"));
    state_write_error=PS1_BLOB_IO;change(LM_STATE_SAVE,0,1);assert(captured&&strstr(status,"retry")&&!fault);
    state_write_error=0;change(LM_STATE_SAVE,0,1);assert(captured&&last_state_slot==0&&strstr(status,"slot 1"));
    change(LM_STATE_LOAD,0,1);assert(captured&&!state_drops&&strstr(status,"Release"));
    change(LM_DROP,0,1);assert(!captured&&state_drops==1&&strstr(status,"saved slots kept"));
    unsigned commands=state_commands;pending_writer=1;
    change(LM_STATE_SAVE,0,1);change(LM_STATE_LOAD,0,1);assert(state_commands==commands&&strstr(status,"busy"));
    pending_writer=0;dirty_cards=3;change(LM_STATE_LOAD,0,1);assert(dirty_cards==3&&!fault&&strstr(status,"Save cards"));
    dirty_cards=0;state_read_error=PS1_BLOB_IO;change(LM_STATE_LOAD,0,1);assert(!captured&&!fault&&strstr(status,"retained"));
    state_read_error=PS1_BLOB_CHANGED;change(LM_STATE_LOAD,0,1);assert(!captured&&!fault&&strstr(status,"does not match"));
    state_read_error=0;launch.card_enabled=3;change(LM_STATE_LOAD,0,1);assert(captured&&dirty_cards==3&&!fault);
    selection=13;commands=state_commands;unsigned queries=worker_queries;
    paint_probe=1;paint(NULL,960,960,640);paint_probe=0;
    assert(paint_rows==10&&commands==state_commands&&queries==worker_queries);
    poweroff=1;change(LM_STATE_LOAD,0,1);assert(commands==state_commands&&strstr(status,"disabled"));poweroff=0;
    change(LM_DROP,0,1);dirty_cards=0;state_read_error=PS1_BLOB_COLD;change(LM_STATE_LOAD,0,1);
    assert(fault&&menu&&!rich_menu&&leased);resume_game();assert(!unpauses);
    commands=state_commands;change(LM_CAPTURE,0,1);change(LM_STATE_SAVE,0,1);change(LM_STATE_LOAD,0,1);change(LM_DROP,0,1);
    assert(commands==state_commands);
    reset_test();cold_start();key(1u<<PB_MENU);down(1);key(1u<<PB_A);
    down(9);key(1u<<PB_RIGHT);down(1);key(1u<<PB_A);down(1);key(1u<<PB_A);
    down(1);key(1u<<PB_A);key(1u<<PB_UP);key(1u<<PB_A);down(1);key(1u<<PB_A);down(9);key(1u<<PB_A);
    session_body();assert(!leased&&state_saves==1&&state_loads==2&&state_drops==3&&last_state_slot==1);
    reset_test();rich=1;
    int actions[]={LM_CAPTURE,LM_SLOT,LM_STATE_SAVE,LM_STATE_LOAD,LM_DROP,LM_STATE_LOAD,LM_DROP,LM_EXIT};
    rich_used=(int)(sizeof actions/sizeof actions[0]);memcpy(rich_actions,actions,sizeof actions);
    cold_start();key(1u<<PB_MENU);for(int i=0;i<rich_used;i++)key(1u<<PB_A);
    session_body();assert(!leased&&rich_cursor==rich_used&&state_saves==1&&state_loads==2&&state_drops==3&&last_state_slot==1);
    /* A fresh automatic point follows persisted cards, replacing only an
     * in-memory manual capture. Normal exit publishes no boot marker. */
    reset_test();leased=1;launch.card_enabled=3;dirty_cards=3;captured=1;bind_input();
    assert(finish(0)&&!leased&&!powered&&!resume_marks&&!state_saves&&!state_loads);
    assert(!strcmp(trace,"12DCSIE")&&auto_writes==1&&profile_writes==1&&auto_stage==3);
    for(unsigned theme=0;theme<2;theme++) {
        reset_test();rich=(int)theme;power_request=1;cold_start();session_body();
        assert(!strcmp(trace,"BDCSIEMFP")&&frames==1&&powered==1&&resume_marks==1&&!leased);
    }
    reset_test();leased=1;poweroff=1;launch.card_enabled=3;dirty_cards=3;captured=1;save_error=PS1_BLOB_IO;bind_input();
    assert(!finish(0)&&leased&&captured&&dirty_cards==3&&!state_drops&&!auto_writes&&!profile_writes&&!powered);
    save_error=0;auto_write_error=PS1_BLOB_IO;
    assert(!finish(0)&&leased&&captured&&!dirty_cards&&auto_stage==1&&auto_writes==1&&!profile_writes&&!closes);
    unsigned frozen=state_commands;
    change(LM_CAPTURE,0,1);change(LM_RESTORE,0,1);change(LM_DROP,0,1);change(LM_STATE_LOAD,0,1);
    change(LM_STATE_SAVE,0,1);change(LM_SLOT,1,0);change(LM_RESET,0,1);resume_game();
    assert(state_commands==frozen&&captured&&!unpauses&&!state_slot);
    auto_write_error=0;assert(finish(0)&&!leased&&powered==1&&resume_marks==1&&auto_writes==2&&state_drops==1);
    reset_test();leased=1;poweroff=1;profile_write_error=PS1_BLOB_IO;bind_input();
    assert(!finish(0)&&auto_stage==2&&captured&&leased&&auto_writes==1&&profile_writes==1&&!closes&&!resume_marks);
    profile_write_error=0;close_error=PS1_BLOB_IO;
    assert(!finish(0)&&auto_stage==3&&fault&&leased&&auto_writes==1&&profile_writes==2&&!resume_marks&&!powered);
    unsigned paused_count=pauses;close_error=0;
    assert(finish(0)&&!leased&&powered==1&&resume_marks==1&&pauses==paused_count&&auto_writes==1&&profile_writes==2);
    reset_test();leased=1;poweroff=1;close_error=PS1_BLOB_IO;bind_input();assert(!finish(0)&&auto_stage==3);
    profile_clear_error=PS1_BLOB_IO;assert(!finish(1)&&leased&&profile_available&&!powered&&closes==1);
    profile_clear_error=close_error=0;assert(finish(1)&&!leased&&!profile_available&&!resume_marks&&powered==1);
    reset_test();leased=1;pending_writer=1;dirty_cards=3;launch.card_enabled=3;captured=1;bind_input();
    assert(!finish(0)&&leased&&dirty_cards==3&&captured&&!state_commands&&!auto_writes&&!profile_writes&&!closes);
    /* Automatic reopen restores all sixteen profiles before any guest frame,
     * never creates cards, and drops the imported temporary capture afterward. */
    for(unsigned profile=0;profile<16;profile++) {
        reset_test();profile_available=1;
        expected_region=saved_profile.region=profile&1u;
        expected_fractional=saved_profile.fractional=(profile>>1)&1u;
        expected_cards=saved_profile.card_enabled=profile>>2;
        buttons[used++]=0;key(1u<<PB_MENU);down(8);key(1u<<PB_A);session_body();
        assert(starts==1&&launch_requests==1&&auto_reads==1&&frames>0&&auto_writes==1&&!leased&&!errors);
        assert(!strncmp(trace,"BRD",3)&&!launch.card_create&&saved_profile.card_enabled==expected_cards);
    }
    for(unsigned fresh=0;fresh<3;fresh++) {
        reset_test();profile_available=1;saved_profile=(struct ps1_resume_profile){1,1,3};
        if(fresh==0)raw=1u<<PB_B;
        else if(fresh==1)resume_requested=0;
        else request_extension="st1";
        cold_start();key(1u<<PB_MENU);down(8);key(1u<<PB_A);session_body();
        assert(starts==1&&!auto_reads&&launch_requests==1&&!leased);
    }
    for(unsigned failure=0;failure<3;failure++) {
        reset_test();profile_available=1;auto_read_error=failure==0?PS1_BLOB_IO:failure==1?PS1_BLOB_CHANGED:PS1_BLOB_COLD;
        buttons[used++]=0;down(8);key(1u<<PB_A);session_body();
        assert(fault&&starts==1&&auto_reads==1&&!frames&&!leased&&!auto_writes&&!profile_writes&&!resume_marks);
    }
    reset_test();profile_available=1;begin_error=PS1_BLOB_IO;session_body();
    assert(errors==1&&starts==1&&!auto_reads&&!frames&&!leased);
    reset_test();expected_cd=0;poweroff=1;leased=1;launch.cd=0;bind_input();assert(finish(0));
    assert(powered==1&&!auto_writes&&!auto_reads&&!profile_writes&&!resume_marks);expected_cd=1;
    puts("PS1 automatic card/capture/suspend/index/close/boot-marker ordering, retry retention, discard and all reopen profiles passed");
    puts("PS1 both-menu manual slot capture/save/load/release, wrapped selection, writer/error retention and bounded read-only painting passed");
    puts("PS1 actual frontend cancellation, both menus, paused present, faults, dirty/save/discard/power retention passed");return 0;
}
