/* Neo Geo session on its own reusable KPA worker and boot-reserved arena. */
#include <string.h>
#include <stdio.h>
#include <platform/ayaneo_volume_input.h>
#include "geo_sd_run.h"
#include "geo_kpa_owner.h"
#include "geo_state_menu.h"
#include "../gba/rom_archive.h"
#include "../gba/pico_igm.h"
#include "../gba/pico_input.h"
#include "../gba/card_writer.h"
#include "../gba/emu_stack.h"
#include <kernel/event.h>

#define HELD(mask,k) ((mask)&(1u<<(k)))

extern void ayaneo_menu_audio_silence(void);
extern void ayaneo_gbc_audio_pause(int);
extern void ayaneo_joypad_poll(void);
extern unsigned ayaneo_joypad_dpad(void);
extern void mtk_wdt_restart(void);
extern void ayaneo_menu_overlay(void (*)(unsigned *,unsigned,unsigned,unsigned),int);
extern void ayaneo_menu_overlay_mark_dirty(void);
extern void ayaneo_fill(unsigned *,unsigned,int,int,int,int,unsigned);
extern int ayaneo_text(unsigned *,unsigned,int,int,int,unsigned,const char *);
extern int ayaneo_brightness_pct(void), ayaneo_brightness_step(int);
extern int ayaneo_gbc_audio_get_volume(void);
extern void ayaneo_gbc_audio_set_volume(int);
extern void ayaneo_gbc_osd_show(int,int);
extern void ayaneo_menu_settings_persist(void);
extern void ayaneo_settings_persist_flush(void);
extern void ayaneo_resume_mark(const char *);
extern void ayaneo_resume_clear(void);
extern int gba_launch_state(char *);
extern int ayaneo_power_hold(int,int);
extern void ayaneo_power_off_now(void);
extern int priamry_display_wait_for_vsync(void);
extern void ayaneo_fps_tick(void);
extern volatile int g_genesis_aspect,g_genesis_filter;
extern volatile unsigned g_genesis_aspect_x1000;
extern volatile int g_dbg_igm_toggle,g_dbg_force_close;
extern int gba_punch_ready;

static fat_vol *vol;
static const gba_rom_entry *rom;
static unsigned launch_mode;
static int exit_game,menu,rich_menu,slot,selection,dirty;
static char status[96];
static unsigned settings_age;
volatile unsigned g_geo_frames;
volatile int g_geo_loadrc;
static void state_picture(const char *extension)
{
    /* A launch that exits before presenting a frame must not reuse another
     * game's retained display picture. Missing thumbnails are supported. */
    if(g_geo_frames) (void)geo_state_menu_shot(vol,rom,launch_mode,extension);
}

enum { LM_SAVE=20, LM_LOAD, LM_SLOT, LM_RESET, LM_EXIT, LM_BRIGHT, LM_VOLUME, LM_ASPECT, LM_FILTER };
static void note(const char *message) { snprintf(status,sizeof status,"%s",message); }
static void persist(void)
{
    if(dirty) { ayaneo_menu_settings_persist(); dirty=0; settings_age=0; }
}
static const char *label(int i)
{
    switch(i) {
    case LM_SAVE:return "Save state"; case LM_LOAD:return "Load state";
    case LM_SLOT:return "Slot"; case LM_RESET:return "Reset Game"; case LM_EXIT:return "Exit Game";
    case LM_BRIGHT:return "Brightness"; case LM_VOLUME:return "Volume";
    case LM_ASPECT:return "Aspect Ratio"; case LM_FILTER:return "Filter"; default:return "";
    }
}
static const char *value(int i,char *buf)
{
    buf[0]=0;
    if(i==LM_SLOT || i==LM_SAVE || i==LM_LOAD) snprintf(buf,96,"%d",slot+1);
    if(i==LM_BRIGHT) snprintf(buf,96,"%d%%",ayaneo_brightness_pct());
    if(i==LM_VOLUME) snprintf(buf,96,"%d%%",ayaneo_gbc_audio_get_volume());
    if(i==LM_ASPECT) {
        static const char *const names[]={"Pixel","Core","Stretch","4:3","Square","16:9"};
        snprintf(buf,96,"%s",names[(unsigned)g_genesis_aspect<6u?g_genesis_aspect:1]);
    }
    if(i==LM_FILTER) {
        snprintf(buf,96,"%d",g_genesis_filter);
    }
    return buf;
}
static int change(int i,int dir,int act)
{
    status[0]=0;
    switch(i) {
    case LM_SLOT: if(dir) slot=(slot+dir+10)%10; break;
    case LM_SAVE: if(act) {
        int rc=geo_session_save(slot);
        if(!rc) { char ext[4]={'s','t',(char)('0'+slot),0};state_picture(ext); }
        note(rc?"Save failed":"State saved");
    } break;
    case LM_LOAD: if(act) { note(geo_session_load(slot)?"No save state":"State loaded"); } break;
    case LM_RESET: if(act) { if(geo_session_reset()) note("Reset failed"); else return 1; } break;
    case LM_EXIT: if(act) { exit_game=1; return 1; } break;
    case LM_BRIGHT: if(dir) { ayaneo_brightness_step(dir); dirty=1; settings_age=0; } break;
    case LM_VOLUME: if(dir) {
        int v=ayaneo_gbc_audio_get_volume()+dir*5;
        ayaneo_gbc_audio_set_volume(v<0?0:v>100?100:v); dirty=1; settings_age=0;
    } break;
    case LM_ASPECT: if(dir) g_genesis_aspect=(g_genesis_aspect+dir+6)%6; break;
    case LM_FILTER: if(dir) g_genesis_filter=(g_genesis_filter+dir+6)%6; break;
    }
    return 0;
}
static const struct igm_row rows[]={
    {LM_SAVE,IGM_TOP,IGM_ACTION},{LM_LOAD,IGM_TOP,IGM_ACTION},
    {IGM_DISPLAY,IGM_TOP,IGM_LINK},{IGM_SOUND,IGM_TOP,IGM_LINK},
    {LM_RESET,IGM_TOP,IGM_ACTION},{LM_EXIT,IGM_TOP,IGM_ACTION},
    {LM_BRIGHT,IGM_DISPLAY,IGM_VALUE},{LM_ASPECT,IGM_DISPLAY,IGM_VALUE},
    {LM_FILTER,IGM_DISPLAY,IGM_VALUE},{LM_VOLUME,IGM_SOUND,IGM_VALUE}
};
static struct igm_core igm={
    .rows=rows,.nrows=sizeof rows/sizeof rows[0],
    .slot_item=LM_SLOT,.save_item=LM_SAVE,.load_item=LM_LOAD,.reset_item=LM_RESET,.exit_item=LM_EXIT,
    .label=label,.value=value,.change=change,.status=status,.system=-1
};
static const int simple_rows[]={LM_SAVE,LM_LOAD,LM_SLOT,LM_BRIGHT,LM_VOLUME,LM_ASPECT,LM_FILTER,LM_RESET,LM_EXIT};
#define SIMPLE_N ((int)(sizeof simple_rows/sizeof simple_rows[0]))
static void paint(unsigned *buf,unsigned pitch,unsigned w,unsigned h)
{
    int x=((int)w-480)/2,y=((int)h-420)/2;
    char b[96];
    ayaneo_fill(buf,pitch,x,y,480,420,0xe010141cu);
    ayaneo_text(buf,pitch,x+20,y+16,3,0xffffffffu,launch_mode?"Neo Geo AES":"Neo Geo MVS");
    for(int i=0;i<SIMPLE_N;i++) {
        unsigned fg=i==selection?0xff101018u:0xffffffffu;
        int yy=y+55+i*32;
        if(i==selection) ayaneo_fill(buf,pitch,x+8,yy-2,464,30,0xffa0c8ffu);
        ayaneo_text(buf,pitch,x+20,yy,2,fg,label(simple_rows[i]));
        ayaneo_text(buf,pitch,x+340,yy,2,fg,value(simple_rows[i],b));
    }
    ayaneo_text(buf,pitch,x+20,y+360,2,0xff80e080u,status);
    ayaneo_text(buf,pitch,x+20,y+392,1,0xffffffffu,"A Select  B Resume");
}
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
/* The frontend's directory-entry identity is resolved again by the native
 * launcher before the shared overlay is loaded. */
static void session_body(void)
{
    unsigned prev=~0u,prevkeys=~0u;
    int opened=0;
    g_geo_frames=0;
    exit_game=menu=rich_menu=slot=selection=dirty=0;
    settings_age=0;
    status[0]=0;
    g_geo_loadrc=geo_kpa_begin_selected(vol,gba_sd_rom_dir(rom),
        rom->first_clus,rom->size,rom->ex_nofat,launch_mode);
    if(g_geo_loadrc) {
        gba_rom_set_error(RA_ERR_START);
        return;
    }
    opened=1;
    gba_punch_ready=0;
    igm.game=rom->uname[0]?rom->uname:rom->name;
    igm.system=rom->type;
    pico_input_game(vol,rom->type,rom->name,&igm,-1);
    /* Always consume the launch request, including B-for-fresh-launch.
     * A missing suspend point simply starts the newly opened game fresh. */
    {
        char extension[4];
        int resume=gba_launch_state(extension);
        if(resume && !HELD(pico_input_raw(),PB_B)) {
            if(!strcmp(extension,"sus")) (void)geo_session_resume();
            else if(extension[0]=='s' && extension[1]=='t' &&
                    extension[2]>='0' && extension[2]<='9' && !extension[3]) {
                slot=extension[2]-'0';
                (void)geo_session_load(slot);
            }
        }
    }
    while(!exit_game) {
        ayaneo_joypad_poll();
        unsigned raw=pico_input_raw();
        pico_input_frame(menu);
        int tap=HELD(raw,PB_MENU)&&!HELD(prev,PB_MENU);
        if(g_dbg_igm_toggle) { g_dbg_igm_toggle=0; tap=1; }
        if(tap) {
            if(menu) {
                if(rich_menu) pico_igm_dismiss();
                else menu=0;
            } else {
                menu=1;
                rich_menu=pico_igm_on();
                selection=0;
                prevkeys=~0u;
                status[0]=0;
                ayaneo_menu_audio_silence();
                if(rich_menu) pico_igm_open(&igm);
            }
        }
        unsigned keys=menu_keys(raw),edge=keys&~prevkeys;
        prevkeys=keys;
        prev=raw;
        if(menu) {
            if(rich_menu) {
                if(pico_igm_frame(keys)>=0) menu=0;
            } else {
                if(edge&IGM_K_UP) selection=(selection+SIMPLE_N-1)%SIMPLE_N;
                if(edge&IGM_K_DOWN) selection=(selection+1)%SIMPLE_N;
                if(edge&IGM_K_LEFT) change(simple_rows[selection],-1,0);
                if(edge&IGM_K_RIGHT) change(simple_rows[selection],1,0);
                if(edge&IGM_K_A) {
                    if(change(simple_rows[selection],0,1)) menu=0;
                }
                if(edge&IGM_K_B) menu=0;
                if(edge) ayaneo_menu_overlay_mark_dirty();
            }
            if(!menu) { pico_input_hold_back(); persist(); }
        }
        if(rich_menu) pico_igm_overlay(menu);
        else ayaneo_menu_overlay(paint,menu);
        if(g_dbg_force_close) { g_dbg_force_close=0; exit_game=1; }
        if(exit_game) break;
        if(!menu) {
            if(geo_session_frame((uint16_t)pico_input_pad(),0)) {
                gba_rom_set_error(RA_ERR_START);
                break;
            }
            ++g_geo_frames;
            ayaneo_fps_tick();
        } else if(geo_session_present()) {
            priamry_display_wait_for_vsync();
        }
        int direction=ayaneo_volume_dir();
        if(direction) {
            if(HELD(raw,PB_SELECT)) {
                change(LM_BRIGHT,direction,0);
                ayaneo_gbc_osd_show(2,ayaneo_brightness_pct());
            } else {
                change(LM_VOLUME,direction,0);
                ayaneo_gbc_osd_show(1,ayaneo_gbc_audio_get_volume());
            }
        }
        if(dirty && ++settings_age>=75) persist();
        mtk_wdt_restart();
        if(ayaneo_power_hold(menu,1)) {
            ayaneo_menu_audio_silence();
            card_writer_flush();
            int suspended=geo_session_suspend()==0;
            if(suspended) state_picture("sus");
            geo_lk_end();
            opened=0;
            if(suspended) ayaneo_resume_mark(rom->name);
            else ayaneo_resume_clear();
            persist();
            ayaneo_menu_settings_persist();
            card_writer_flush();
            ayaneo_settings_persist_flush();
            ayaneo_power_off_now();
            exit_game=1;
        }
    }
    pico_input_game_end();
    pico_igm_overlay(0);
    ayaneo_menu_overlay(0,0);
    if(opened) {
        ayaneo_menu_audio_silence();
        card_writer_flush();
        if(!geo_session_suspend()) state_picture("sus");
        geo_lk_end();
    }
    persist();
}

/* Request ownership is separate from overlay ownership. This prevents a second
 * caller from replacing the worker's volume and ROM while it is running. */
static thread_t *worker;
static event_t kick,done;
static int requested;

static int run(void *argument)
{
    (void)argument;
    for(;;) {
        event_wait(&kick);
        session_body();
        event_signal(&done,false);
    }
    return 0;
}

void geo_sd_session(fat_vol *volume,const gba_rom_entry *entry,unsigned mode)
{
    if(!volume || !volume->mounted || !entry || entry->arc || entry->type != GBA_CONSOLE_NEO || mode>1u) {
        gba_rom_set_error(RA_ERR_START);
        return;
    }
    enter_critical_section();
    if(requested) {
        exit_critical_section();
        gba_rom_set_error(RA_ERR_START);
        return;
    }
    requested=1;
    exit_critical_section();
    if(!worker) {
        void *stack=ayaneo_emu_stack(EMU_STACK_NEO,262144);
        if(!stack) goto failed;
        event_init(&kick,false,EVENT_FLAG_AUTOUNSIGNAL);
        event_init(&done,false,EVENT_FLAG_AUTOUNSIGNAL);
        worker=thread_create_on_stack("neo_emu",run,NULL,DEFAULT_PRIORITY,stack,262144);
        if(!worker) goto failed;
        thread_resume(worker);
    }
    vol=volume;
    rom=entry;
    launch_mode=mode;
    event_signal(&kick,false);
    event_wait(&done);
    vol=0;
    rom=0;
    enter_critical_section();
    requested=0;
    exit_critical_section();
    return;
failed:
    gba_rom_set_error(RA_ERR_START);
    enter_critical_section();
    requested=0;
    exit_critical_section();
}
