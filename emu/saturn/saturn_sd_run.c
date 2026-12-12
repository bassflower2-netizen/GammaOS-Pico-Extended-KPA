/* SPDX-License-Identifier: GPL-2.0-or-later; explicit Saturn SD launch. */
#include "saturn_sd_run.h"
#include "saturn_cart_path.h"
#include "saturn_lk_host.h"
#include "../gba/pico_input.h"
#include "../gba/pico_igm.h"
#include "../gba/pico_clock.h"
#include "../gba/rom_archive.h"
#include "../gba/fat_wr.h"
#include "../gba/card_writer.h"
#include <kernel/thread.h>
#include <stdio.h>
#include <string.h>
extern void ayaneo_joypad_poll(void),mtk_wdt_restart(void),ayaneo_menu_audio_silence(void);
extern unsigned ayaneo_joypad_dpad(void),gpt4_get_current_tick(void);
extern unsigned *ayaneo_canvas_back(unsigned *,unsigned *,unsigned *);
extern void ayaneo_canvas_present(void);
extern void ayaneo_fill(unsigned *,unsigned,int,int,int,int,unsigned);
extern int ayaneo_text(unsigned *,unsigned,int,int,int,unsigned,const char *);
extern int priamry_display_wait_for_vsync(void),ayaneo_volume_dir(void),ayaneo_power_hold(int,int);
extern void ayaneo_power_off_now(void),ayaneo_fps_tick(void),ayaneo_resume_clear(void);
extern int ayaneo_brightness_pct(void),ayaneo_brightness_step(int),ayaneo_gbc_audio_get_volume(void);
extern void ayaneo_gbc_audio_set_volume(int),ayaneo_menu_settings_persist(void),ayaneo_settings_persist_flush(void);
extern volatile int g_dbg_igm_toggle,g_dbg_force_close;
extern int gba_punch_ready;
static unsigned requested;
static struct {
    fat_vol *volume;
    char path[256],backup_name[256],bios[16][128],status[96];
    unsigned bios_count,bios_choice,pal,cart,backup;
    uint8_t seed[65536];
    unsigned menu,fault,power,controls,done,row;
    uint32_t deadline,remainder;
} game;
#define HELD_KEY(raw,key) (((raw)&(1u<<(key)))!=0)
static unsigned keys(unsigned raw)
{
    unsigned k=0,d=ayaneo_joypad_dpad();
    if(HELD_KEY(raw,PB_UP)||(d&1))k|=IGM_K_UP;
    if(HELD_KEY(raw,PB_DOWN)||(d&2))k|=IGM_K_DOWN;
    if(HELD_KEY(raw,PB_LEFT)||(d&4))k|=IGM_K_LEFT;
    if(HELD_KEY(raw,PB_RIGHT)||(d&8))k|=IGM_K_RIGHT;
    if(HELD_KEY(raw,PB_A))k|=IGM_K_A;
    if(HELD_KEY(raw,PB_B))k|=IGM_K_B;
    return k;
}
static void note(const char *text,int rc)
{if(rc)snprintf(game.status,sizeof game.status,"%s (%d)",text,rc);else snprintf(game.status,sizeof game.status,"%s",text);}
static void line(unsigned *b,unsigned pitch,int x,int y,const char *title,const char *value,unsigned selected)
{
    if(selected)ayaneo_fill(b,pitch,x-8,y-3,720,32,0xff304c70u);
    ayaneo_text(b,pitch,x,y,2,0xffffffffu,title);
    if(value)ayaneo_text(b,pitch,x+290,y,1,0xffa0c8ffu,value);
}
static void paint(unsigned cold)
{
    unsigned pitch,w,h,*b=ayaneo_canvas_back(&pitch,&w,&h);
    if(b) {
        int x=((int)w-740)/2,y=((int)h-470)/2;
        ayaneo_fill(b,pitch,0,0,(int)w,(int)h,0xff10141cu);
        ayaneo_text(b,pitch,x,y,3,0xffffffffu,cold?"Saturn launch options":"Saturn");
        if(cold) {
            static const char *names[]={"BIOS","Region","RAM cartridge","Internal backup","Start game"};
            static const char *backups[]={"Off","Load saved","New blank (overwrites on save)"};
            const char *values[]={game.bios_count?game.bios[game.bios_choice]:"No 512 KiB .bin in /bios",
                game.pal?"PAL":"NTSC",game.cart==2?"4 MiB":game.cart?"1 MiB":"Off",backups[game.backup],""};
            char bios_label[64];snprintf(bios_label,sizeof bios_label,"%.52s",values[0]);values[0]=bios_label;
            for(unsigned i=0;i<5;i++)line(b,pitch,x,y+58+(int)i*48,names[i],values[i],game.row==i);
            ayaneo_text(b,pitch,x,y+334,1,0xffffffffu,"New blank replaces the saved backup when changed data is saved or the game exits.");
        } else if(game.controls) {
            unsigned n=(unsigned)pico_input_rows(),first=game.row>=8?game.row-7:0;
            for(unsigned i=first;i<n&&i<first+8;i++)line(b,pitch,x,y+55+(int)(i-first)*36,
                pico_input_row_title((int)i),pico_input_row_value((int)i),game.row==i);
        } else {
            static const char *names[]={"Resume","Save internal backup","Controls","Brightness","Volume","Exit game","Discard backup and exit","Reset game (keeps backup)"};
            for(unsigned i=0;i<8;i++) {
                char value[24]="";if(i==1&&!game.backup)strcpy(value,"Off");if(i==3)snprintf(value,sizeof value,"%d%%",ayaneo_brightness_pct());
                if(i==4)snprintf(value,sizeof value,"%d%%",ayaneo_gbc_audio_get_volume());
                line(b,pitch,x,y+54+(int)i*42,names[i],value,game.row==i);
            }
        }
        ayaneo_text(b,pitch,x,y+380,1,0xffa0e0a0u,game.status);
        ayaneo_text(b,pitch,x,y+414,1,0xffffffffu,cold?"Left/Right Change   A Select   B Cancel":"A Select   B Back   Discard loses unsaved backup changes");
        ayaneo_canvas_present();
    }
    priamry_display_wait_for_vsync();mtk_wdt_restart();
}
static int bios_list(void)
{
    fat_dir dir;fat_dirent e;if(fat_opendir(game.volume,"/bios",&dir))return -1;
    while(fat_readdir(&dir,&e)) {
        const char *dot=strrchr(e.name,'.');size_t n=strlen(e.name);
        if(e.is_dir||e.size!=524288u||!dot||!fat_name_eq(dot,".bin"))continue;
        if(n>=sizeof game.bios[0]||strchr(e.name,'/')||strchr(e.name,'\\'))continue;
        if(game.bios_count==16)return -1;
        strcpy(game.bios[game.bios_count++],e.name);
    }
    return game.bios_count?0:-1;
}
static int options(void)
{
    unsigned prev=~0u;
    if(bios_list()){game.bios_count=0;note("Place up to 16 owned 512 KiB BIOS .bin files in /bios",0);}
    for(;;) {
        ayaneo_joypad_poll();unsigned k=keys(pico_input_raw()),edge=k&~prev;prev=k;
        if(edge&IGM_K_B)return 0;
        if(edge&IGM_K_UP)game.row=(game.row+4)%5;
        if(edge&IGM_K_DOWN)game.row=(game.row+1)%5;
        if((edge&IGM_K_A)&&game.row==4&&game.bios_count)return 1;
        int direction=edge&IGM_K_LEFT?-1:edge&(IGM_K_RIGHT|IGM_K_A)?1:0;
        if(direction) {
            if(game.row==0&&game.bios_count)game.bios_choice=(game.bios_choice+game.bios_count+(unsigned)direction)%game.bios_count;
            if(game.row==1)game.pal^=1u;
            if(game.row==2)game.cart=(game.cart+3u+(unsigned)direction)%3u;
            if(game.row==3)game.backup=(game.backup+3u+(unsigned)direction)%3u;
        }
        paint(1);
    }
}
static int save(void *context,const uint8_t *bytes,size_t n)
{
    if(context!=&game||n!=65536u||!game.volume->wr)return -1;
    card_writer_flush();if(card_writer_pending())return -1;
    if(fat_wr_mkpath(game.volume,"/saves/saturn")||fat_wr_put(game.volume,"/saves/saturn",game.backup_name,bytes,(uint32_t)n))return -1;
    char path[280];fat_file file;snprintf(path,sizeof path,"/saves/saturn/%s",game.backup_name);
    if(fat_open(game.volume,path,&file)||file.size!=n)return -1;
    uint8_t check[512];
    for(uint32_t offset=0;offset<n;offset+=sizeof check) {
        if(fat_read(&file,offset,check,sizeof check)!=sizeof check||memcmp(check,bytes+offset,sizeof check))return -1;
        mtk_wdt_restart();
    }
    return 0;
}
static void open_menu(void)
{game.menu=1;game.controls=0;game.row=0;(void)saturn_lk_pause(1);ayaneo_menu_audio_silence();}
static void resume(void)
{
    if(game.done||game.fault||game.power)return;
    int rc=saturn_lk_pause(0);if(rc){game.fault=1;note("Resume failed",rc);return;}
    game.menu=0;game.deadline=gpt4_get_current_tick();game.remainder=0;pico_input_hold_back();
}
static void finish(unsigned discard)
{
    int rc=saturn_lk_end(discard);
    if(rc||saturn_lk_retained()>0){open_menu();note("Close failed; retry or explicitly discard",rc?rc:-2);return;}
    pico_input_game_end();card_writer_flush();ayaneo_menu_settings_persist();ayaneo_settings_persist_flush();
    game.done=1;if(game.power)ayaneo_power_off_now();
}
static uint16_t pads(unsigned p)
{
    static const unsigned from[]={PJ_UP,PJ_DOWN,PJ_LEFT,PJ_RIGHT,PJ_START,PJ_B,PJ_A,PJ_R2,PJ_Y,PJ_X,PJ_L2,PJ_L,PJ_R};
    uint16_t result=0;for(unsigned i=0;i<13;i++)if(p&(1u<<from[i]))result|=(uint16_t)(1u<<i);return result;
}
static void frame(void)
{
    uint32_t now=gpt4_get_current_tick();
    while((int32_t)(game.deadline-now)>0) {thread_sleep(1);mtk_wdt_restart();now=gpt4_get_current_tick();}
    unsigned fps=game.pal?50u:60u;game.remainder+=13000000u;game.deadline+=game.remainder/fps;game.remainder%=fps;
    int rc=saturn_lk_frame(pads(pico_input_pad()),0);
    if(rc){game.fault=1;open_menu();note("Frame failed; save backup and exit",rc);}
    else ayaneo_fps_tick();
    now=gpt4_get_current_tick();if((int32_t)(now-game.deadline)>260000)game.deadline=now;
}
static void run(const gba_rom_entry *rom)
{
    if(saturn_cart_path(game.volume,gba_sd_rom_dir(rom),rom->first_clus,rom->size,rom->ex_nofat,game.path,sizeof game.path)) {gba_rom_set_error(RA_ERR_START);return;}
    const char *base=strrchr(game.path,'/');base=base?base+1:game.path;
    strcpy(game.backup_name,base);char *dot=strrchr(game.backup_name,'.');if(!dot){gba_rom_set_error(RA_ERR_START);return;}strcpy(dot,".bkr");
    card_writer_flush();if(card_writer_pending()){gba_rom_set_error(RA_ERR_START);return;}
    if(!options())return;
    char bios[256];snprintf(bios,sizeof bios,"/bios/%s",game.bios[game.bios_choice]);
    if(game.backup==1) {
        char path[280];fat_file f;snprintf(path,sizeof path,"/saves/saturn/%s",game.backup_name);
        if(fat_open(game.volume,path,&f)||f.size!=sizeof game.seed||fat_read(&f,0,game.seed,sizeof game.seed)!=sizeof game.seed) {gba_rom_set_error(RA_ERR_START);return;}
    }
    long long utc=pico_clock_utc();if(utc<0||utc>253402300799LL){gba_rom_set_error(RA_ERR_START);return;}
    struct saturn_session_request q={.volume=game.volume,.bios_path=bios,.media_path=game.path,.stack_seed=gpt4_get_current_tick()|1u,
        .config={.size=sizeof q.config,.version=SATURN_LK_VERSION,.pointer_bits=sizeof(void *)*8u,.context=&game,
            .flags=game.pal?SATURN_LK_PAL:0,.rtc_unix_seconds=(uint64_t)utc,.cart_ram_mib=game.cart==2?4u:game.cart,.pad_ports=1,
            .save_backup=game.backup?save:0,.backup_ram=game.backup==1?game.seed:0,.backup_bytes=game.backup==1?sizeof game.seed:0},
        .live={ {&game,sizeof game} },.live_count=1};
    int rc=saturn_lk_begin_card(&q);if(rc&&saturn_lk_retained()<=0){gba_rom_set_error(RA_ERR_START);return;}
    gba_punch_ready=0;ayaneo_resume_clear();pico_input_game(game.volume,GBA_CONSOLE_SATURN,rom->name,0,-1);pico_input_hold_back();
    if(rc){game.fault=1;open_menu();note("Start failed; retry exit",rc);}
    unsigned prev=~0u,prev_raw=~0u;game.deadline=gpt4_get_current_tick();
    while(!game.done) {
        ayaneo_joypad_poll();unsigned raw=pico_input_raw(),k=keys(raw),edge=k&~prev;prev=k;pico_input_frame((int)game.menu);
        int menu=HELD_KEY(raw,PB_MENU)&&!HELD_KEY(prev_raw,PB_MENU);prev_raw=raw;
        if(g_dbg_igm_toggle){g_dbg_igm_toggle=0;menu=1;}
        if(menu){if(game.menu)resume();else open_menu();edge=0;}
        if(g_dbg_force_close){g_dbg_force_close=0;open_menu();finish(0);}
        if(game.done)break;
        if(game.menu) {
            unsigned n=game.controls?(unsigned)pico_input_rows():8u;
            if(game.controls&&pico_input_busy())pico_input_listen();
            else {
                if(edge&IGM_K_UP)game.row=(game.row+n-1)%n;
                if(edge&IGM_K_DOWN)game.row=(game.row+1)%n;
                int direction=edge&IGM_K_LEFT?-1:edge&IGM_K_RIGHT?1:0;
                if(game.controls) {
                    if((direction||(edge&IGM_K_A))&&!pico_input_row_head((int)game.row))pico_input_row_change((int)game.row,direction);
                    if(edge&IGM_K_B){game.controls=0;game.row=0;}
                } else {
                    if(game.row==3&&direction){ayaneo_brightness_step(direction);ayaneo_menu_settings_persist();}
                    if(game.row==4&&direction){ayaneo_gbc_audio_set_volume(ayaneo_gbc_audio_get_volume()+direction*5);ayaneo_menu_settings_persist();}
                    if(edge&IGM_K_A) {
                        if(game.row==0)resume();
                        if(game.row==1){if(game.backup)note("Backup save",saturn_lk_backup_flush());else note("Internal backup storage is Off",0);}
                        if(game.row==2){game.controls=1;game.row=0;pico_input_page_open();}
                        if(game.row==5)finish(0);
                        if(game.row==6)finish(1);
                        if(game.row==7) {
                            int reset=saturn_lk_reset();if(reset)game.fault=1;
                            note(reset?"Reset failed; save backup and exit":"Reset complete; Resume to continue",reset);
                        }
                    }
                    if(edge&IGM_K_B)resume();
                }
            }
            if(!game.done&&game.menu)paint(0);
        } else frame();
        int volume=ayaneo_volume_dir();if(volume){ayaneo_gbc_audio_set_volume(ayaneo_gbc_audio_get_volume()+volume*5);ayaneo_menu_settings_persist();}
        mtk_wdt_restart();if(!game.done&&ayaneo_power_hold((int)game.menu,1)){game.power=1;open_menu();finish(0);}
    }
}
void saturn_sd_session(fat_vol *volume,const gba_rom_entry *rom)
{
    if(!volume||!volume->mounted||volume->is_exfat||!rom||rom->arc||rom->type!=GBA_CONSOLE_SATURN){gba_rom_set_error(RA_ERR_START);return;}
    enter_critical_section();if(requested){exit_critical_section();gba_rom_set_error(RA_ERR_START);return;}requested=1;exit_critical_section();
    memset(&game,0,sizeof game);game.volume=volume;run(rom);
    game.volume=0;enter_critical_section();requested=0;exit_critical_section();
}
