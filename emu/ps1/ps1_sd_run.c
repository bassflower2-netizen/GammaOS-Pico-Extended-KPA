/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Frontend only. All interpreter, arena, frame, state and card operations run
 * through the reusable PS1 worker; no core/session call is made on this thread. */
#include <string.h>
#include <stdio.h>
#include <kernel/thread.h>
#include <platform/ayaneo_volume_input.h>
#include "ps1_sd_run.h"
#include "ps1_cart_path.h"
#include "ps1_cards.h"
#include "ps1_worker.h"
#include "ps1_resume_profile.h"
#include "../gba/rom_archive.h"
#include "../gba/pico_input.h"
#include "../gba/pico_igm.h"
#include "../gba/card_writer.h"

extern void ayaneo_joypad_poll(void),mtk_wdt_restart(void);
extern unsigned ayaneo_joypad_dpad(void);
extern void ayaneo_menu_audio_silence(void);
extern unsigned *ayaneo_canvas_back(unsigned *,unsigned *,unsigned *);
extern void ayaneo_canvas_present(void);
extern void ayaneo_menu_overlay(void (*)(unsigned *,unsigned,unsigned,unsigned),int);
extern void ayaneo_menu_overlay_mark_dirty(void);
extern void ayaneo_fill(unsigned *,unsigned,int,int,int,int,unsigned);
extern int ayaneo_text(unsigned *,unsigned,int,int,int,unsigned,const char *);
extern int ayaneo_brightness_pct(void),ayaneo_brightness_step(int);
extern int ayaneo_gbc_audio_get_volume(void);
extern void ayaneo_gbc_audio_set_volume(int),ayaneo_gbc_osd_show(int,int);
extern void ayaneo_menu_settings_persist(void),ayaneo_settings_persist_flush(void);
extern void ayaneo_resume_clear(void),ayaneo_resume_mark(const char *);
extern int gba_launch_state(char *),ayaneo_power_hold(int,int);
extern void ayaneo_power_off_now(void),ayaneo_fps_tick(void);
extern int priamry_display_wait_for_vsync(void);
extern volatile int g_genesis_aspect,g_genesis_filter,g_dbg_igm_toggle,g_dbg_force_close;
extern int gba_punch_ready;

#define HELD(m,k) ((m)&(1u<<(k)))
enum { LM_CARDS=20,LM_CAPTURE,LM_RESTORE,LM_RESET,LM_EXIT,LM_DISCARD,
       LM_BRIGHT,LM_VOLUME,LM_ASPECT,LM_FILTER,LM_SLOT,LM_STATE_SAVE,LM_STATE_LOAD,LM_DROP };
static fat_vol *vol;
static const gba_rom_entry *rom;
static struct ps1_launch launch;
static int requested,menu,rich_menu,selection,exit_game,fault,poweroff,dirty,card_dirty;
static unsigned settings_age;
static unsigned state_slot;
/* No frames or manual state/reset mutation once automatic shutdown starts.
 * Stages retain the fresh capture/file across write or close retries. */
static unsigned auto_stopping,auto_stage;
static char status[96];
static struct igm_core igm;
static struct igm_row rows[16];
static int simple[14],n_simple;

static void note(const char *s) { snprintf(status,sizeof status,"%s",s); }
static void result(const char *s,int rc)
{ if(rc) snprintf(status,sizeof status,"%s (%d)",s,rc); else note(s); }
static void persist(void)
{ if(dirty) { ayaneo_menu_settings_persist();dirty=0;settings_age=0; } }
static unsigned menu_keys(unsigned raw)
{
    unsigned k=0,j=ayaneo_joypad_dpad();
    if(HELD(raw,PB_UP)||(j&1)) k|=IGM_K_UP;
    if(HELD(raw,PB_DOWN)||(j&2)) k|=IGM_K_DOWN;
    if(HELD(raw,PB_LEFT)||(j&4)) k|=IGM_K_LEFT;
    if(HELD(raw,PB_RIGHT)||(j&8)) k|=IGM_K_RIGHT;
    if(HELD(raw,PB_A)) k|=IGM_K_A;
    if(HELD(raw,PB_B)) k|=IGM_K_B;
    if(HELD(raw,PB_L)) k|=IGM_K_L;
    if(HELD(raw,PB_R)) k|=IGM_K_R;
    return k;
}
static void canvas(void (*draw)(unsigned *,unsigned,unsigned,unsigned))
{
    unsigned pitch,w,h,*b=ayaneo_canvas_back(&pitch,&w,&h);
    if(b) { ayaneo_fill(b,pitch,0,0,(int)w,(int)h,0xff10141cu);draw(b,pitch,w,h);ayaneo_canvas_present(); }
    priamry_display_wait_for_vsync();
}
/* Card creation is an explicit cold choice. A missing/unreadable file never
 * authorizes formatting; Use saved is validated by the worker before CPU boot. */
static int cold_row,cold_card[2];
static const char *const card_modes[]={"Off","Use saved","New (overwrite on save)"};
static void cold_paint(unsigned *b,unsigned pitch,unsigned w,unsigned h)
{
    int x=((int)w-600)/2,y=((int)h-380)/2;
    const char *names[]={"Region","Timing","Card 1","Card 2","Start game"};
    const char *values[]={launch.region?"PAL":"NTSC",launch.fractional?"Native":"Standard",
                          card_modes[cold_card[0]],card_modes[cold_card[1]],""};
    ayaneo_text(b,pitch,x+16,y,3,0xffffffffu,"PS1 launch options");
    for(int i=0;i<5;i++) {
        int yy=y+48+i*45;
        if(i==cold_row) ayaneo_fill(b,pitch,x+4,yy-3,592,36,0xff304c70u);
        ayaneo_text(b,pitch,x+16,yy,2,0xffffffffu,names[i]);
        ayaneo_text(b,pitch,x+210,yy,2,0xffa0c8ffu,values[i]);
    }
    ayaneo_text(b,pitch,x+16,y+292,1,0xffffffffu,"New cards replace saved images on Save cards or automatic CD suspend/exit.");
    ayaneo_text(b,pitch,x+16,y+320,1,0xffffffffu,"CD: capture/save a slot; load with the same build, options and saved cards.");
    ayaneo_text(b,pitch,x+16,y+352,2,0xffffffffu,"Left/Right Change   A Select   B Cancel");
}
static int cold_options(void)
{
    unsigned prev=~0u;
    cold_row=0;
    for(unsigned i=0;i<2;i++) {
        fat_file f;
        cold_card[i]=fat_open(vol,i?"/saves/ps1/CARD2.MCD":"/saves/ps1/CARD1.MCD",&f)==0?1:0;
    }
    for(;;) {
        ayaneo_joypad_poll();
        unsigned keys=menu_keys(pico_input_raw()),edge=keys&~prev; prev=keys;
        if(edge&IGM_K_B) return 0;
        if(edge&IGM_K_UP) cold_row=(cold_row+4)%5;
        if(edge&IGM_K_DOWN) cold_row=(cold_row+1)%5;
        if((edge&IGM_K_A)&&cold_row==4) break;
        int dir=(edge&IGM_K_LEFT)?-1:(edge&(IGM_K_RIGHT|IGM_K_A))?1:0;
        if(dir) {
            if(cold_row==0) launch.region^=1u;
            if(cold_row==1) launch.fractional^=1u;
            if(cold_row==2 || cold_row==3) cold_card[cold_row-2]=(cold_card[cold_row-2]+dir+3)%3;
        }
        canvas(cold_paint); mtk_wdt_restart();
    }
    launch.card_enabled=launch.card_create=0;
    for(unsigned i=0;i<2;i++) {
        if(cold_card[i]) launch.card_enabled|=1u<<i;
        if(cold_card[i]==2) launch.card_create|=1u<<i;
    }
    return 1;
}
static const char *label(int i)
{
    switch(i) {
    case LM_CARDS:return "Save cards";
    case LM_CAPTURE:return "Capture temporary snapshot";
    case LM_RESTORE:return "Restore temporary snapshot";
    case LM_RESET:return "Reset Game";
    case LM_EXIT:return poweroff?"Power off":"Exit Game";
    case LM_DISCARD:return poweroff?"Discard cards and power off":"Discard cards and exit";
    case LM_BRIGHT:return "Brightness"; case LM_VOLUME:return "Volume";
    case LM_ASPECT:return "Aspect Ratio"; case LM_FILTER:return "Filter";
    case LM_SLOT:return "State slot";
    case LM_STATE_SAVE:return "Save snapshot to slot";
    case LM_STATE_LOAD:return "Load slot";
    case LM_DROP:return "Release temporary snapshot";
    default:return "";
    }
}
/* Called from the worker's cached-video overlay callback too. Read frontend
 * metadata only: a worker command from this callback would be reentry. */
static const char *value(int i,char *b)
{
    b[0]=0;
    if(i==LM_CARDS) snprintf(b,96,"%s",card_dirty<0?"Unavailable":card_dirty?"Unsaved":"Saved / off");
    if(i==LM_BRIGHT) snprintf(b,96,"%d%%",ayaneo_brightness_pct());
    if(i==LM_VOLUME) snprintf(b,96,"%d%%",ayaneo_gbc_audio_get_volume());
    if(i==LM_ASPECT) {
        static const char *const names[]={"Pixel","Core","Stretch","4:3","Square","16:9"};
        snprintf(b,96,"%s",names[(unsigned)g_genesis_aspect<6u?g_genesis_aspect:1]);
    }
    if(i==LM_FILTER) snprintf(b,96,"%d",g_genesis_filter);
    if(i==LM_SLOT) snprintf(b,96,"%u / %u",state_slot+1,PS1_SESSION_MANUAL_SLOTS);
    return b;
}
static int state_item(int i)
{ return i==LM_CAPTURE || i==LM_RESTORE || i==LM_SLOT || i==LM_STATE_SAVE || i==LM_STATE_LOAD || i==LM_DROP; }
static int state_storage_ready(void)
{
    card_writer_flush();
    if(card_writer_pending()) { note("Card writer busy; retry after pending writes finish");return 0; }
    return 1;
}
static void state_result(int rc)
{
    card_dirty=ps1_worker_card_dirty();
    if(rc==PS1_BLOB_ENGINE || rc==PS1_BLOB_COLD || card_dirty<0) {
        fault=1;menu=1;rich_menu=0;selection=0;
    }
}
static void bind_input(void)
{ pico_input_game(vol,GBA_CONSOLE_PS1,rom->name,&igm,-1);pico_input_hold_back(); }
static int prepare_suspend(void)
{
    if(auto_stage==3)return 0;
    if(!state_storage_ready())return PS1_BLOB_BUSY;
    int rc=0;
    if(!auto_stage) {
        int cards=ps1_worker_card_dirty();if(cards<0)return cards;
        for(unsigned k=0;k<2;k++)if((unsigned)cards&(1u<<k)) {
            rc=ps1_worker_card_save(k);if(rc)return rc;mtk_wdt_restart();
        }
        cards=ps1_worker_card_dirty();if(cards)return cards<0?cards:PS1_BLOB_DIRTY;
        /* A manually retained capture can predate the final frames/cards.
         * Replace it only after successful card persistence, never a slot. */
        rc=ps1_worker_snapshot_drop();if(rc)return rc;
        rc=ps1_worker_snapshot_capture();if(rc)return rc;
        auto_stage=1;
    }
    if(auto_stage==1) {
        rc=ps1_worker_snapshot_suspend();if(rc)return rc;
        auto_stage=2;mtk_wdt_restart();
    }
    if(auto_stage==2) {
        struct ps1_resume_profile profile={launch.region,launch.fractional,launch.card_enabled};
        rc=ps1_resume_profile_write(vol,launch.path,&profile);if(rc)return rc;
        auto_stage=3;
    }
    return 0;
}
static int stop_failed(const char *message,int rc)
{
    menu=1;rich_menu=0;selection=0;
    pico_igm_overlay(0);ayaneo_menu_audio_silence();
    (void)ps1_worker_pause(1);state_result(rc);result(message,rc);
    return 0;
}
/* Keep input/overlay teardown inside the held admission. If close refuses,
 * rebind and stay in the menu; never return to another core with a live arena. */
static int finish(unsigned discard)
{
    int rc=0;
    if(launch.cd && !discard && (!fault || auto_stopping)) {
        auto_stopping=1;
        if(auto_stage!=3) {
            if(ps1_worker_pause(1))return stop_failed("Pause failed; retry exit or discard",PS1_BLOB_ENGINE);
            menu=1;ayaneo_menu_audio_silence();
            rc=prepare_suspend();
            if(rc)return stop_failed("Suspend failed: retry exit or explicitly discard",rc);
        }
    }
    if(discard && launch.cd) {
        if(!state_storage_ready())return stop_failed("Writer busy; retry discard",PS1_BLOB_BUSY);
        rc=ps1_resume_profile_clear(vol,launch.path);
        if(rc)return stop_failed("Resume index clear failed; retry discard",rc);
        auto_stage=0;ayaneo_resume_clear();
    }
    pico_input_game_end();pico_igm_overlay(0);ayaneo_menu_overlay(0,0);
    persist();card_writer_flush();
    rc=card_writer_pending()?PS1_BLOB_BUSY:ps1_worker_end(discard);
    if(rc) {
        if(rc!=PS1_BLOB_DIRTY) fault=1; /* partial cleanup cannot resume guest execution */
        bind_input();menu=1;rich_menu=0;selection=0;
        (void)ps1_worker_pause(1);
        card_dirty=ps1_worker_card_dirty();
        result("Close refused: save cards/retry or discard",rc);
        return 0;
    }
    exit_game=1;
    if(poweroff) {
        /* Publish the boot marker only after checked state/index writes and
         * successful worker close. A failed close keeps its prepared stage. */
        if(auto_stage==3 && !discard)ayaneo_resume_mark(rom->name);
        else ayaneo_resume_clear();
        ayaneo_menu_settings_persist();card_writer_flush();ayaneo_settings_persist_flush();
        ayaneo_power_off_now();
    }
    return 1;
}
static int change(int i,int dir,int act)
{
    int rc=0;
    if((auto_stopping || poweroff) && (state_item(i) || i==LM_RESET)) {
        note("Suspend/exit requested; state changes disabled. Retry exit or discard.");return 0;
    }
    switch(i) {
    case LM_CARDS: if(act) {
        card_writer_flush();
        if(card_writer_pending()) { note("Card writer busy; retry after pending writes finish");break; }
        for(unsigned k=0;k<2;k++) if(launch.card_enabled&(1u<<k)) {
            rc=ps1_worker_card_save(k);if(rc) break;
        }
        result(rc?"Card save failed":"Cards saved",rc);
        card_dirty=ps1_worker_card_dirty();
    } break;
    case LM_CAPTURE: if(act && launch.cd && !fault) {
        rc=ps1_worker_snapshot_capture();state_result(rc);
        if(rc==PS1_BLOB_BUSY) note("Snapshot retained; release it before capturing a newer state");
        else result(rc?"Snapshot failed":"Snapshot captured; restore it or save it to a slot",rc);
    } break;
    case LM_RESTORE: if(act && launch.cd && !fault) {
        rc=ps1_worker_snapshot_restore();state_result(rc);
        result(rc?"No usable temporary snapshot":"Temporary snapshot restored",rc);
    } break;
    case LM_SLOT: if(launch.cd && !fault) {
        int step=dir>0?1:dir<0?-1:act?1:0;
        state_slot=(state_slot+PS1_SESSION_MANUAL_SLOTS+step)%PS1_SESSION_MANUAL_SLOTS;
    } break;
    case LM_STATE_SAVE: if(act && launch.cd && !fault && state_storage_ready()) {
        rc=ps1_worker_snapshot_save(state_slot);state_result(rc);
        if(!rc) snprintf(status,sizeof status,"Snapshot saved to slot %u",state_slot+1);
        else if(rc==PS1_BLOB_ARGUMENT) note("Capture a snapshot before saving a slot");
        else if(rc==PS1_BLOB_IO) note("Slot write failed; snapshot retained for retry");
        else result("Slot save failed; snapshot retained",rc);
    } break;
    case LM_STATE_LOAD: if(act && launch.cd && !fault) {
        if(poweroff) {note("Power off requested; slot loading is disabled");break;}
        if(!state_storage_ready())break;
        rc=ps1_worker_snapshot_load(state_slot);state_result(rc);
        if(!rc) snprintf(status,sizeof status,"Slot %u loaded; snapshot retained for restore",state_slot+1);
        else if(rc==PS1_BLOB_BUSY) note("Release the temporary snapshot before loading a slot");
        else if(rc==PS1_BLOB_DIRTY) note("Save cards before loading a slot");
        else if(rc==PS1_BLOB_CHANGED) note("Slot does not match this build, game, options or card images");
        else if(rc==PS1_BLOB_IO) note("Slot missing or unreadable; current game retained");
        else result("Slot load failed",rc);
    } break;
    case LM_DROP: if(act && launch.cd && !fault) {
        rc=ps1_worker_snapshot_drop();state_result(rc);
        result(rc?"Snapshot release failed":"Temporary snapshot released; saved slots kept",rc);
    } break;
    case LM_RESET: if(act && !fault) {
        rc=ps1_worker_reset();card_dirty=ps1_worker_card_dirty();
        if(rc==PS1_BLOB_CHANGED) note("Media changed; exit and launch again");
        else result(rc?"Reset refused (save cards first)":"Game reset",rc);
        if(rc && rc!=PS1_BLOB_DIRTY) { fault=1;menu=1;rich_menu=0;selection=0; }
        if(!rc) return 1;
    } break;
    case LM_EXIT: if(act) return finish(0); break;
    case LM_DISCARD: if(act) return finish(1); break;
    case LM_BRIGHT: if(dir) { ayaneo_brightness_step(dir);dirty=1;settings_age=0; } break;
    case LM_VOLUME: if(dir) {
        int v=ayaneo_gbc_audio_get_volume()+5*dir;
        ayaneo_gbc_audio_set_volume(v<0?0:v>100?100:v);dirty=1;settings_age=0;
    } break;
    case LM_ASPECT: if(dir) g_genesis_aspect=(g_genesis_aspect+dir+6)%6; break;
    case LM_FILTER: if(dir) g_genesis_filter=(g_genesis_filter+dir+6)%6; break;
    }
    return 0;
}
static void setup_menu(void)
{
    static const struct igm_row all[]={
        {LM_CARDS,IGM_TOP,IGM_ACTION},{LM_CAPTURE,IGM_TOP,IGM_ACTION},{LM_RESTORE,IGM_TOP,IGM_ACTION},
        {IGM_DISPLAY,IGM_TOP,IGM_LINK},{IGM_SOUND,IGM_TOP,IGM_LINK},
        {LM_RESET,IGM_TOP,IGM_ACTION},{LM_EXIT,IGM_TOP,IGM_ACTION},{LM_DISCARD,IGM_TOP,IGM_ACTION},
        {LM_BRIGHT,IGM_DISPLAY,IGM_VALUE},{LM_ASPECT,IGM_DISPLAY,IGM_VALUE},
        {LM_FILTER,IGM_DISPLAY,IGM_VALUE},{LM_VOLUME,IGM_SOUND,IGM_VALUE},
        {LM_SLOT,IGM_TOP,IGM_VALUE},{LM_STATE_SAVE,IGM_TOP,IGM_ACTION},
        {LM_STATE_LOAD,IGM_TOP,IGM_ACTION},{LM_DROP,IGM_TOP,IGM_ACTION}
    };
    static const int items[]={LM_CARDS,LM_CAPTURE,LM_RESTORE,LM_BRIGHT,LM_VOLUME,LM_ASPECT,LM_FILTER,LM_RESET,LM_EXIT,LM_DISCARD,
        LM_SLOT,LM_STATE_SAVE,LM_STATE_LOAD,LM_DROP};
    memset(&igm,0,sizeof igm);n_simple=0;
    for(unsigned i=0;i<sizeof all/sizeof all[0];i++)
        if(launch.cd || !state_item(all[i].item)) rows[igm.nrows++]=all[i];
    for(unsigned i=0;i<sizeof items/sizeof items[0];i++)
        if(launch.cd || !state_item(items[i])) simple[n_simple++]=items[i];
    igm.rows=rows;igm.slot_item=igm.save_item=igm.load_item=-1;
    igm.reset_item=LM_RESET;igm.exit_item=LM_EXIT;
    igm.label=label;igm.value=value;igm.change=change;igm.status=status;
    igm.system=GBA_CONSOLE_PS1;igm.game=rom->uname[0]?rom->uname:rom->name;
}
static void paint(unsigned *b,unsigned pitch,unsigned w,unsigned h)
{
    int x=((int)w-600)/2,y=((int)h-460)/2;char s[96];
    ayaneo_fill(b,pitch,x,y,600,460,0xf010141cu);
    ayaneo_text(b,pitch,x+16,y+12,3,0xffffffffu,"PS1");
    snprintf(s,sizeof s,"%d / %d",selection+1,n_simple);
    ayaneo_text(b,pitch,x+504,y+20,1,0xffa0c8ffu,s);
    int first=selection>=10?selection-9:0;
    for(int i=first;i<n_simple && i<first+10;i++) {
        int yy=y+52+30*(i-first);
        if(i==selection) ayaneo_fill(b,pitch,x+8,yy-2,584,28,0xff304c70u);
        ayaneo_text(b,pitch,x+16,yy,2,0xffffffffu,label(simple[i]));
        ayaneo_text(b,pitch,x+446,yy,2,0xffa0c8ffu,value(simple[i],s));
    }
    ayaneo_text(b,pitch,x+16,y+378,1,0xffa0e0a0u,status);
    ayaneo_text(b,pitch,x+16,y+412,1,0xffffffffu,
        fault || poweroff || auto_stopping?"A Select   Discard permanently loses unsaved card changes.":
        "A Select   B Resume   Discard permanently loses unsaved card changes.");
    if(fault || poweroff || auto_stopping) ayaneo_text(b,pitch,x+16,y+438,1,0xffffffffu,"Choose save/exit or explicit discard. Resume is unavailable.");
}
static void open_menu(void)
{
    int rc=ps1_worker_pause(1);
    if(rc) { fault=1;result("Pause failed",rc); }
    menu=1;rich_menu=!fault&&!poweroff&&pico_igm_on();selection=0;
    ayaneo_menu_audio_silence();
    if(rich_menu) pico_igm_open(&igm);
}
static void resume_game(void)
{
    if(fault || poweroff || auto_stopping || exit_game) return;
    int rc=ps1_worker_pause(0);
    if(rc) { fault=1;rich_menu=0;result("Resume failed",rc);return; }
    menu=0;pico_input_hold_back();persist();
}
static void session_body(void)
{
    char path[256],extension[4];
    unsigned prev=~0u,prevkeys=~0u;
    memset(&launch,0,sizeof launch);launch.volume=vol;launch.path=path;
    exit_game=menu=rich_menu=selection=fault=poweroff=dirty=card_dirty=0;
    settings_age=0;status[0]=0;
    state_slot=auto_stopping=auto_stage=0;
    int resume=gba_launch_state(extension),automatic=0;
    if(ps1_cart_path(vol,gba_sd_rom_dir(rom),rom->first_clus,rom->size,rom->ex_nofat,
                     path,sizeof path,&launch.cd)) { gba_rom_set_error(RA_ERR_START);return; }
    /* Common settings decide resume-on-boot/open. B consumes the request but
     * starts fresh through the explicit cold menu. Only our checked path index
     * can supply launch options; no persisted card_create bit exists. */
    if(resume && launch.cd && !HELD(pico_input_raw(),PB_B) && !strcmp(extension,"sus")) {
        struct ps1_resume_profile profile;
        card_writer_flush();
        if(!card_writer_pending() && !ps1_resume_profile_read(vol,path,&profile)) {
            launch.region=profile.region;launch.fractional=profile.fractional;
            launch.card_enabled=profile.card_enabled;automatic=1;
        }
    }
    if(!automatic && !cold_options()) return;
    gba_punch_ready=0;setup_menu();
    int rc=ps1_worker_begin(&launch);
    if(rc && ps1_worker_retained()<=0) { gba_rom_set_error(RA_ERR_START);return; }
    bind_input();ayaneo_resume_clear();
    card_dirty=ps1_worker_card_dirty();
    if(rc) { fault=1;open_menu();result("Start failed; retry exit to release session",rc); }
    else if(automatic) {
        rc=ps1_worker_snapshot_resume();state_result(rc);
        if(rc) {
            fault=1;open_menu();
            result("Suspend load refused; exit/reopen, or hold B at launch for a fresh game",rc);
        } else {
            /* The restored point becomes ordinary live execution. A fresh
             * capture at the next exit is independent of manual snapshots. */
            rc=ps1_worker_snapshot_drop();state_result(rc);
            if(rc) {fault=1;open_menu();result("Resume capture release failed; retry exit",rc);}
        }
    }
    while(!exit_game) {
        ayaneo_joypad_poll();
        unsigned raw=pico_input_raw();
        pico_input_frame(menu);
        int tap=HELD(raw,PB_MENU)&&!HELD(prev,PB_MENU);
        if(g_dbg_igm_toggle) { g_dbg_igm_toggle=0;tap=1; }
        unsigned keys=menu_keys(raw),edge=keys&~prevkeys;
        prevkeys=keys;prev=raw;
        if(tap) {
            if(!menu) { open_menu();edge=0; }
            else if(rich_menu) pico_igm_dismiss();
            else resume_game();
        }
        if(menu) {
            if(rich_menu) { if(pico_igm_frame(keys)>=0) resume_game(); }
            else {
                if(edge&IGM_K_UP) selection=(selection+n_simple-1)%n_simple;
                if(edge&IGM_K_DOWN) selection=(selection+1)%n_simple;
                if(edge&IGM_K_LEFT) change(simple[selection],-1,0);
                if(edge&IGM_K_RIGHT) change(simple[selection],1,0);
                if((edge&IGM_K_A) && change(simple[selection],0,1)) resume_game();
                if(edge&IGM_K_B) resume_game();
                if(edge) ayaneo_menu_overlay_mark_dirty();
            }
        }
        if(g_dbg_force_close) { g_dbg_force_close=0;(void)finish(0); }
        if(exit_game) break;
        if(rich_menu) pico_igm_overlay(menu); else ayaneo_menu_overlay(paint,menu);
        if(!menu) {
            rc=ps1_worker_frame((uint16_t)pico_input_pad(),0);
            card_dirty=ps1_worker_card_dirty();
            if(rc) { fault=1;open_menu();result("Frame failed; save cards/exit",rc); }
            else ayaneo_fps_tick();
        } else if(ps1_worker_present()) canvas(paint);
        int direction=ayaneo_volume_dir();
        if(direction) {
            if(HELD(raw,PB_SELECT)) { change(LM_BRIGHT,direction,0);ayaneo_gbc_osd_show(2,ayaneo_brightness_pct()); }
            else { change(LM_VOLUME,direction,0);ayaneo_gbc_osd_show(1,ayaneo_gbc_audio_get_volume()); }
        }
        if(dirty && ++settings_age>=75) persist();
        mtk_wdt_restart();
        if(ayaneo_power_hold(menu,1)) {
            poweroff=1;open_menu();
            if(launch.cd && !fault)(void)finish(0);
            else note("Save cards, then Power off; or explicitly discard.");
        }
    }
    persist();
}
void ps1_sd_session(fat_vol *v,const gba_rom_entry *r)
{
    if(!v || !v->mounted || !r || r->arc || r->type!=GBA_CONSOLE_PS1) { gba_rom_set_error(RA_ERR_START);return; }
    enter_critical_section();
    if(requested) { exit_critical_section();gba_rom_set_error(RA_ERR_START);return; }
    requested=1;exit_critical_section();
    vol=v;rom=r;session_body();vol=0;rom=0;
    enter_critical_section();requested=0;exit_critical_section();
}
