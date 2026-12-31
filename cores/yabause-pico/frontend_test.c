/* SPDX-License-Identifier: GPL-2.0-or-later; real FAT, deterministic KPA UI. */
#include "../../emu/saturn/saturn_sd_run.c"
#include <assert.h>
#include <stdlib.h>
static FILE *disk;
static unsigned running,held,paused,frames,begins,ends,discards,close_fail,force_failure,choice,cancel,power,powered,errors,controls,control_changes;
static unsigned polls,release_key,tick=0xffff0000u,backup_choice;
static uint8_t bytes[65536];
static struct saturn_session_request selected;
static unsigned resets,reset_failure,saved_slots,loaded_slots,slots_done;
static unsigned want_resume,suspend_saves,suspend_loads,fail_suspend,fail_resume,marked,peek_missing;
static unsigned rd(void *ctx,uint32_t lba,uint32_t n,void *out)
{(void)ctx;assert(!fseek(disk,(long)lba*512,SEEK_SET));return (unsigned)fread(out,512,n,disk);}
static unsigned wr(void *ctx,uint32_t lba,uint32_t n,const void *in)
{(void)ctx;assert(!fseek(disk,(long)lba*512,SEEK_SET));return (unsigned)fwrite(in,512,n,disk);}
const char *gba_sd_rom_dir(const gba_rom_entry *r) {(void)r;return "/roms/saturn";}
void gba_rom_set_error(int e) {assert(e==RA_ERR_START);++errors;}
volatile int g_dbg_igm_toggle,g_dbg_force_close;
int gba_punch_ready=1;
void enter_critical_section(void) {}
void exit_critical_section(void) {}
void thread_sleep(time_t delay) {assert(delay==1);tick+=13000;}
void ayaneo_joypad_poll(void) {assert(++polls<2000);}
unsigned ayaneo_joypad_dpad(void) {return 0;}
void mtk_wdt_restart(void) {}
void ayaneo_menu_audio_silence(void) {}
unsigned gpt4_get_current_tick(void) {tick+=13000;return tick;}
static unsigned canvas,language,painted,confirmations,cancels,scans,scan_error,waiting,occupied;
int pico_lang(void) {return (int)language;}
unsigned *ayaneo_canvas_back(unsigned *p,unsigned *w,unsigned *h) {*p=960;*w=960;*h=640;return &canvas;}
void ayaneo_canvas_present(void) {++painted;}
void ayaneo_fill(unsigned *b,unsigned p,int x,int y,int w,int h,unsigned c)
{(void)c;assert(b==&canvas&&p==960&&x>=0&&y>=0&&x+w<=960&&y+h<=640);}
int ayaneo_text(unsigned *b,unsigned p,int x,int y,int scale,unsigned c,const char *t)
{
    (void)c;assert(b==&canvas&&p==960&&x>=0&&y>=0&&scale>0&&y+16*scale<=640);
    assert(x+(int)strlen(t)*scale*8<=960);
    if(strstr(t,"Overwrite slot")||strstr(t,"ueberschreiben?")){assert(game.confirm);++confirmations;}
    if(strstr(t,"checking...")||strstr(t,"pruefe..."))++waiting;
    return 0;
}
int saturn_slot_inventory(fat_vol *v,uint64_t key)
{
    assert(v&&key==123&&held&&paused);++scans;
    if(scan_error){scan_error=0;return -5;}
    return (int)occupied;
}
int priamry_display_wait_for_vsync(void) {return 0;}
int ayaneo_volume_dir(void) {return 0;}
int ayaneo_brightness_pct(void) {return 50;}
int ayaneo_brightness_step(int d) {return 50+d;}
int ayaneo_gbc_audio_get_volume(void) {return 50;}
void ayaneo_gbc_audio_set_volume(int v) {assert(v>=0&&v<=100);}
void ayaneo_menu_settings_persist(void) {}
void ayaneo_settings_persist_flush(void) {}
void ayaneo_resume_clear(void) {}
void ayaneo_resume_mark(const char *name) {assert(!held&&game.power&&game.suspend_saved&&!strcmp(name,"Own"));++marked;}
int gba_launch_state(char *ext) {memcpy(ext,"sus",4);return (int)want_resume;}
uint64_t saturn_slot_game_key(const char *path) {assert(fat_name_eq(path,"/roms/saturn/Own.cue"));return 123;}
int saturn_slot_resume_peek(fat_vol *v,uint64_t key,unsigned candidate,struct saturn_slot_profile *profile)
{
    assert(v&&key==123&&candidate<2&&!held);
    if(candidate||peek_missing)return -5;
    *profile=(struct saturn_slot_profile){.bios="/bios/Own.bin",.pal=1,.cart_ram_mib=4,.backup=1};return 0;
}
void ayaneo_fps_tick(void) {}
long long pico_clock_utc(void) {return 1797076800LL;}
int ayaneo_power_hold(int menu,int enabled) {(void)menu;assert(enabled);return power&&frames>=1&&!game.power;}
void ayaneo_power_off_now(void) {assert(!held&&game.done);++powered;}
void card_writer_flush(void) {}
int card_writer_pending(void) {return 0;}
void pico_input_game(fat_vol *v,int system,const char *name,const struct igm_core *c,int special)
{assert(v&&system==GBA_CONSOLE_SATURN&&name&&!c&&special==-1);running=1;release_key=0;}
void pico_input_game_end(void) {assert(!held);running=0;}
void pico_input_hold_back(void) {}
void pico_input_frame(int menu) {(void)menu;}
unsigned pico_input_pad(void) {return (1u<<PJ_B)|(1u<<PJ_R2)|(1u<<PJ_L2)|(1u<<PJ_L)|(1u<<PJ_START);}
void pico_input_page_open(void) {++controls;}
int pico_input_rows(void) {return 3;}
const char *pico_input_row_title(int i) {(void)i;return "Button";}
const char *pico_input_row_value(int i) {(void)i;return "A";}
int pico_input_row_head(int i) {return i==0;}
int pico_input_row_change(int i,int d) {assert(i==1);(void)d;++control_changes;return 1;}
int pico_input_busy(void) {return 0;}
void pico_input_listen(void) {}
unsigned pico_input_raw(void)
{
    if(release_key){release_key=0;return 0;}
    release_key=1;
    if(!running) {
        if(cancel)return 1u<<PB_B;
        if(game.row==1&&!game.pal)return 1u<<PB_RIGHT;
        if(game.row==2&&game.cart!=2)return 1u<<PB_RIGHT;
        if(game.row==3&&game.backup!=backup_choice)return 1u<<PB_RIGHT;
        if(game.row<4)return 1u<<PB_DOWN;
        return 1u<<PB_A;
    }
    if(!game.menu)return frames<2?0:1u<<PB_MENU;
    if(game.states) {
        if(saved_slots==1023u&&loaded_slots==1023u){slots_done=1;return 1u<<PB_B;}
        unsigned bit=1u<<game.slot;
        if(game.confirm&&game.slot==9&&cancels<2) {
            assert(!saved_slots);
            return ++cancels==1?1u<<PB_B:1u<<PB_UP;
        }
        if(!saved_slots&&!loaded_slots&&game.slot==0&&game.row==0)return 1u<<PB_LEFT; /* wrap 0 to 9 */
        if((saved_slots&bit)&&(loaded_slots&bit)) {
            if(game.row)return 1u<<PB_DOWN;
            return 1u<<PB_RIGHT; /* wrap 9 to 0, then 1..8 */
        }
        unsigned target=(saved_slots&bit)?2u:1u;
        if(game.row!=target)return 1u<<PB_DOWN;
        return 1u<<PB_A;
    }
    if(game.controls) {
        if(game.row==0)return 1u<<PB_DOWN;
        return control_changes?1u<<PB_B:1u<<PB_A;
    }
    unsigned target=choice==8&&!slots_done?8u:choice==7&&!resets?7u:choice==2&&!controls?2u:close_fail||force_failure||backup_choice==0?6u:5u;
    if(game.row!=target)return 1u<<PB_DOWN;
    return 1u<<PB_A;
}
int saturn_lk_begin_card(const struct saturn_session_request *q)
{
    assert(!held&&!q->image_identity&&q->config.flags==SATURN_LK_PAL&&q->config.cart_ram_mib==4&&q->config.pad_ports==1);
    assert(q->config.rtc_unix_seconds==1797076800&&q->live_count==1&&q->live[0].base==&game&&q->live[0].bytes==sizeof game);
    assert(fat_name_eq(q->bios_path,"/bios/Own.bin")&&fat_name_eq(q->media_path,"/roms/saturn/Own.cue"));
    if(backup_choice==1)assert(q->config.backup_bytes==65536&&!memcmp(q->config.backup_ram,bytes,65536));
    else assert(!q->config.backup_ram&&!q->config.backup_bytes);
    assert((q->config.save_backup!=0)==(backup_choice!=0));selected=*q;held=1;paused=0;++begins;return force_failure?-3:0;
}
int saturn_lk_retained(void) {return (int)held;}
int saturn_lk_pause(uint32_t value) {assert(held&&value<2);paused=value;return 0;}
int saturn_lk_reset(void) {assert(held&&paused);++resets;return reset_failure?-3:0;}
int saturn_lk_save_slot(unsigned slot)
{
    assert(held&&paused);
    if(slot==SATURN_SLOT_SUSPEND){++suspend_saves;if(fail_suspend){fail_suspend=0;return -5;}return 0;}
    assert(slot<10&&game.states&&waiting&&!game.confirm);
    if(slot==9)assert(cancels==2&&confirmations>=3);
    saved_slots|=1u<<slot;occupied|=1u<<slot;return slot==4?-5:0;
}
int saturn_lk_load_slot(unsigned slot)
{
    assert(held&&paused);
    if(slot==SATURN_SLOT_SUSPEND){++suspend_loads;if(fail_resume){fail_resume=0;return -1;}return 0;}
    assert(slot<10&&game.states);loaded_slots|=1u<<slot;return slot==5?-1:0;
}
int saturn_lk_frame(uint16_t a,uint16_t b)
{assert(held&&!paused&&!b&&a==(SATURN_PAD_A|SATURN_PAD_C|SATURN_PAD_Z|SATURN_PAD_L|SATURN_PAD_START));++frames;return 0;}
int saturn_lk_backup_flush(void) {assert(held);return selected.config.save_backup?selected.config.save_backup(selected.config.context,bytes,sizeof bytes):-1;}
int saturn_lk_end(uint32_t discard)
{
    assert(held&&discard<2);++ends;
    if(!discard&&choice==1&&!close_fail){++close_fail;return -5;}
    if(!discard&&backup_choice&&saturn_lk_backup_flush())return -5;
    if(discard)++discards;
    held=0;return 0;
}
static void put(fat_vol *v,const char *dir,const char *name,const void *p,unsigned n)
{assert(!fat_wr_mkpath(v,dir)&&!fat_wr_put(v,dir,name,p,n));}
int main(int argc,char **argv)
{
    assert(argc==2);disk=fopen(argv[1],"r+b");assert(disk);fat_vol v;assert(!fat_mount(&v,rd,0));fat_set_writer(&v,wr);
    uint8_t *bios=calloc(1,524288);assert(bios);put(&v,"/bios","Own.bin",bios,524288);free(bios);
    const char cue[]="original test fixture";put(&v,"/roms/saturn","Own.cue",cue,sizeof cue);
    fat_file media;assert(!fat_open(&v,"/roms/saturn/Own.cue",&media));
    gba_rom_entry rom={.name="Own",.type=GBA_CONSOLE_SATURN,.first_clus=media.first_clus,.size=media.size};
    for(unsigned i=0;i<sizeof bytes;i++)bytes[i]=(uint8_t)(i*17u+37u);
    assert(pads(0xffff)==SATURN_PAD_ALL);
    peek_missing=1;assert(!saturn_sd_resume_available(&v,&rom));peek_missing=0;
    assert(saturn_sd_resume_available(&v,&rom)&&!begins&&!held);
    gba_rom_entry wrong=rom;wrong.type=GBA_CONSOLE_PS1;assert(!saturn_sd_resume_available(&v,&wrong));
    cancel=1;saturn_sd_session(&v,&rom);assert(!begins&&!held);cancel=0;polls=release_key=0;
    for(unsigned scenario=0;scenario<11;scenario++) {
        language=scenario%2?LANG_DE:LANG_EN;
        scans=painted=waiting=cancels=confirmations=0;occupied=(1u<<9)|(1u<<4);
        scan_error=scenario==7;
        choice=scenario==7?8u:scenario==5||scenario==6?7u:scenario==1?1u:scenario==2?2u:0;backup_choice=scenario==4?0u:scenario==3?1u:2u;
        reset_failure=scenario==6;resets=saved_slots=loaded_slots=slots_done=0;force_failure=scenario==4;power=scenario==3||scenario==8;want_resume=scenario>=9;fail_suspend=scenario==8;fail_resume=scenario==10;
        suspend_saves=suspend_loads=0;frames=paused=polls=release_key=close_fail=controls=control_changes=0;
        unsigned before=begins;saturn_sd_session(&v,&rom);assert(begins==before+(scenario==10?2u:1u)&&!held&&!running&&!requested);
        assert(fat_name_eq(game.backup_name,"Own.bkr"));if(scenario==1)assert(close_fail&&discards);if(scenario==2)assert(controls&&control_changes);if(scenario==3)assert(powered);if(scenario==5||scenario==6)assert(resets==1);if(scenario==7)assert(saved_slots==1023u&&loaded_slots==1023u&&slots_done&&!game.fault);if(scenario==6)assert(game.fault&&frames==2);
        assert(painted);
        if(scenario==7)assert(cancels==2&&waiting==20&&scans<20);
        else assert(!scans);
        if(scenario==8)assert(suspend_saves==2&&marked==2&&powered==2);
        if(scenario>=9)assert(suspend_loads==1);
    }
    /* Empty, unavailable and read-only must not touch the live core.
     * Paint both languages with the longest selectable BIOS label. */
    memset(&game,0,sizeof game);game.volume=&v;strcpy(game.path,"/roms/saturn/Own.cue");
    game.bios_count=16;game.bios_choice=15;memset(game.bios[15],'L',120);strcpy(game.bios[15]+120,".bin");
    game.states=1;saved_slots=loaded_slots=0;
    for(unsigned lang=0;lang<2;lang++) {
        language=lang?LANG_DE:LANG_EN;game.inventory=0;
        paint(1);slot_command(1);paint(0);
        assert(!strcmp(game.status,lang?"Dieser Speicherplatz ist frei.":"This slot is empty."));
        fat_set_writer(&v,0);slot_command(0);paint(0);fat_set_writer(&v,wr);
        assert(!game.confirm&&!loaded_slots&&!saved_slots);
        held=paused=scan_error=1;
        slot_command(0);paint(0);assert(game.inventory<0&&!game.confirm&&!saved_slots);
        held=paused=0;
    }
    assert(!errors&&ends>=begins);fat_file saved;assert(!fat_open(&v,"/saves/saturn/Own.bkr",&saved)&&saved.size==65536);
    uint8_t copy[65536];assert(fat_read(&saved,0,copy,sizeof copy)==sizeof copy&&!memcmp(copy,bytes,sizeof copy));
    assert(!fat_open(&v,"/roms/saturn/Own.cue",&media)&&media.size==sizeof cue);char check[sizeof cue];assert(fat_read(&media,0,check,sizeof check)==sizeof check&&!memcmp(check,cue,sizeof cue));
    fclose(disk);puts("Saturn real FAT frontend lifecycle passed: explicit BIOS/PAL/cart/backup, mapped pads, timer wrap, pause/controls, all ten slots with wrap, German/English canvas bounds, occupied-slot confirmation, cancel and failure handling, suspend retry and automatic/fallback startup, retained reset/failure parking, saved-backup readback, dirty close/discard, failed start, power cleanup and media preservation");return 0;
}
