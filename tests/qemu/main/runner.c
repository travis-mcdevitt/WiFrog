// Compile the real renderer and interaction loop on the host and ESP32-S3.
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <assert.h>
#ifdef ESP_PLATFORM
#include "esp_wifi.h"
#else
typedef enum {WIFI_AUTH_OPEN,WIFI_AUTH_WPA2_PSK,WIFI_AUTH_WPA_WPA2_PSK,WIFI_AUTH_WPA3_PSK,
    WIFI_AUTH_WPA2_WPA3_PSK,WIFI_AUTH_ENTERPRISE,WIFI_AUTH_WPA3_ENTERPRISE,
    WIFI_AUTH_WPA2_WPA3_ENTERPRISE,WIFI_AUTH_WPA_ENTERPRISE,WIFI_AUTH_WPA3_ENT_192} wifi_auth_mode_t;
enum {WIFI_REASON_NO_AP_FOUND=201,WIFI_REASON_AUTH_FAIL=202,WIFI_REASON_HANDSHAKE_TIMEOUT=204,
    WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY=210,WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD=211,
    WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT=15,WPA3_SAE_PWE_BOTH=3};
typedef struct {uint8_t ssid[33],bssid[6]; int rssi; wifi_auth_mode_t authmode;} wifi_ap_record_t;
typedef struct {struct {uint8_t ssid[32],password[64],bssid[6];bool bssid_set;struct{int authmode;}threshold;int sae_pwe_h2e;}sta;}wifi_config_t;
static uint16_t frame[240][320];
#endif
static int y,endrow;
static uint32_t hashes[240];
static void window(int top,int h){
    assert(y==endrow && top>=0 && h>0 && top+h<=240);
    y=top;endrow=top+h;
}
static void pixels(const uint16_t *p){
    assert(y<endrow);
    uint32_t h=0;
    for(int i=0;i<320;i++)h=h*31+p[i];
    hashes[y]=h;
#ifndef ESP_PLATFORM
    memcpy(frame[y],p,640);
#endif
    y++;
}
#include "ui.h"
static void capture(const char *label){
    uint32_t h=0;
    for(int i=0;i<240;i++){assert(hashes[i]);h=h*31+hashes[i];}
    printf("FRAME %s %08x\n",label,(unsigned)h);
#ifndef ESP_PLATFORM
    char filename[80];
    snprintf(filename,sizeof filename,"%s.rgb",label);
    FILE *fp=fopen(filename,"wb");assert(fp);
    assert(fwrite(frame,1,sizeof frame,fp)==sizeof frame);
    fclose(fp);
#endif
}
static bool lit=true;
static int toggles=0;
static void backlight(bool on){assert(lit!=on);lit=on;toggles++;}
static int64_t t;
static int event,usb,tries,clears,scans;
static int script[256],len,pos;
static wifi_config_t driver;
static bool edit_test;
static int64_t now_us(void){return t;}
static int link_event(void){return event;}
static int usb_state(void){return usb;}
static uint32_t local_ip(bool u){return u?1:42;}
static void format_ip(char *out,const char *label,uint32_t addr){
    snprintf(out,40,"%s   192.168.%d.%d",label,addr==1?0:1,(int)addr);
}
static void add(int k){assert(len<256);script[len++]=k;}
static void type(const char *s){while(*s)add(*s++);}
static void reset(void){len=pos=tries=0;edit_test=false;}
enum { GOT_IP=900, SNAP=800, FAIL, WAIT, PLUG, UNPLUG, SUSPEND, DROP, LONGMASK };
static int input(enum view v){
    t+=20000;
    assert(pos<len);
    int k=script[pos++];
    switch(k){
        case GOT_IP:event=ONLINE;return 0;
        case SNAP:capture(v==LIST?"networks":v==DASH?"ready":"password");return 0;
        case FAIL:capture("recovery");return 0;
        case WAIT:t+=23000000;return 0;
        case PLUG:capture("waiting");usb=1;t+=600000;return 0;
        case UNPLUG:usb=0;t+=600000;return 0;
        case SUSPEND:usb=2;t+=600000;return 0;
        case DROP:event=LOST;return 0;
        case LONGMASK:capture("maxlength");return 0;
        default:return k;
    }
}
static void stop_link(void){event=LOST;}
static void clear_link(wifi_config_t *c){
    const unsigned char *data=(const unsigned char*)c;
    for(size_t i=0;i<sizeof *c;i++)assert(!data[i]);
    driver=*c;clears++;
}
static int start_link(wifi_config_t *c){
    tries++;
    if(c)driver=*c;
    if(edit_test){
        assert(driver.sta.bssid_set && driver.sta.bssid[0]==7);
        assert(driver.sta.threshold.authmode==WIFI_AUTH_WPA2_PSK);
        assert(!strcmp((char*)driver.sta.password,tries==1?"SwR!123x":"SwR!1234"));
        if(tries==1)return WIFI_REASON_AUTH_FAIL;
    }
    return event=JOINING;
}
static bool scan(wifi_ap_record_t *out,uint16_t *n){
    wifi_ap_record_t sample[]={
      {.ssid="Cedar House",.authmode=WIFI_AUTH_WPA2_PSK,.rssi=-48,.bssid={7}},
      {.ssid="Workshop",.authmode=WIFI_AUTH_WPA3_PSK,.rssi=-52},
      {.ssid="Cedar House",.authmode=WIFI_AUTH_OPEN,.rssi=-57},
      {.ssid="Library",.authmode=WIFI_AUTH_WPA2_WPA3_PSK,.rssi=-64},
      {.ssid="A very long network name 1234567",.authmode=WIFI_AUTH_WPA2_PSK,.rssi=-75},
      {.ssid="Campus",.authmode=WIFI_AUTH_ENTERPRISE,.rssi=-83},
      {.ssid="Terrace",.authmode=WIFI_AUTH_OPEN,.rssi=-90},
      {.ssid="Cedar House",.authmode=WIFI_AUTH_WPA2_PSK,.rssi=-89},
      {.ssid=""}};
    scans++;
    *n=sizeof sample/sizeof sample[0];
    memcpy(out,sample,sizeof sample);return true;
}
#include "controller.h"
void app_main(void){
    assert(ball(LIST,0,1)==UP && ball(LIST,1,0)==DOWN && ball(LIST,2,1)==PREV && ball(LIST,3,1)==NEXT);
    assert(ball(FORM,2,0)==0 && ball(ERROR_EDIT,2,1)==EDIT);
    click_filter_t b={0};
    bool c=select_press(&b,true,true,1000);
    assert(resolve_input(LIST,c,b.locked,0,1)==13); // click with simultaneous downward motion
    assert(!select_press(&b,false,false,21000));
    assert(!select_press(&b,true,true,26000)); // bounce
    assert(!select_press(&b,false,true,300000)); // held
    assert(!select_press(&b,false,false,320000));
    assert(!select_press(&b,false,false,360000) && !b.locked);
    assert(select_press(&b,true,false,380000)); // short click between polls
    assert(!select_press(&b,false,false,425000) && !b.locked);
    assert(select_press(&b,false,true,450000)); // polling fallback
    assert(hit(DASH,220,210)==13 && hit(DARK_SCREEN,14,40)==13);
    assert(hit(DASH,20,220)==CANCEL && ball(DARK_SCREEN,1,1)==13);
    assert(hit(LEAVE,0,203)==0 && hit(LEAVE,0,204)==CANCEL);
    assert(hit(LIST,10,36)==TAP && hit(LIST,10,203)==TAP+5);
    assert(hit(LIST,110,204)=='r' && hit(ERROR_EDIT,150,221)==EDIT);
    assert(hit(FORM,159,204)==CANCEL && hit(FORM,160,204)==13);
    add(SNAP);add(DOWN);add('R');add(13);
    assert(choose()==1 && scans==2 && total==7);
    reset();add(NEXT);add(TAP+5);add(TAP);assert(choose()==6);
    reset();add(UP);add(PREV);add(13);assert(choose()==0);
    reset();edit_test=true;
    type("SwR!123x");add(SNAP);add(13);add(FAIL);add(EDIT);add(8);add('4');add(13);
    add(GOT_IP);add(PLUG);add(SNAP);add(13);add(CANCEL);add(SUSPEND);add(UNPLUG);add(DROP);add(13);add(GOT_IP);add(CANCEL);
    join(0);assert(tries==3 && clears==1 && pos==len && toggles==2 && lit);
    reset();add(CANCEL);join(2);assert(!tries);
    reset();add(13);add(WAIT);add(8);join(2);assert(tries==1 && pos==len);
    reset();add(13);join(5);assert(!tries);
    reset();type("abc");add(13);for(int i=0;i<64;i++)add('a');
    add(LONGMASK);add(13);add(CANCEL);join(4);assert(tries==1);
    reset();add(8);join(1);assert(!tries);
    reset();type("abc");add(CANCEL);join(0);assert(!tries);
    assert(!strcmp(failure(15),failure(204)) && !strcmp(failure(210),failure(211)));
    assert(!strcmp(failure(201),"Network gone") && !strcmp(failure(TIMEOUT),"Join timed out"));
    assert(ambiguous(aps,total,2) && !ambiguous(aps,total,1));
    assert(!supported(WIFI_AUTH_ENTERPRISE) && supported(WIFI_AUTH_WPA3_PSK));
    wifi_ap_record_t pair[2]={{.ssid="same",.rssi=-80},{.ssid="same",.rssi=-44}};
    assert(compact(pair,2)==1 && pair[0].rssi==-44);
    for(int i=0;i<10;i++){
        reset();add(TAP+1);type("Rsw!3456");add(13);add(GOT_IP);add(CANCEL);
        join(choose());assert(pos==len && tries==1);
    }
    reset();type("12345678");add(13);add(GOT_IP);add(13);add(DROP);add(CANCEL);
    join(0);assert(lit && toggles==4 && pos==len);
    puts("PASS deck interface");fflush(stdout);
}
#ifndef ESP_PLATFORM
int main(void){app_main();return 0;}
#endif
