#pragma once
#include "font.h"
#include "net_policy.h"
#define BG 0x0884
#define MINT 0x4ff7
#define WHITE 0xffff
#define GREY 0xa5f8
#define DARK 0x11a7
#define AMBER 0xfd88
#define DIM 0x3a6d
enum { UP=256, DOWN, PREV, NEXT, CANCEL, EDIT, TAP=300 };
enum view { FORM, LIST, ERROR_EDIT, ERROR_RETRY, LEAVE, DASH, DARK_SCREEN, RESCAN };
// Capture an entire short press between polls. Require a stable release
// before another selection. A press always wins over simultaneous motion.
typedef struct { bool locked; int64_t released_at; } click_filter_t;
static bool select_press(click_filter_t *f,bool edge,bool down,int64_t us){
    if(edge || down){
        bool first=!f->locked;
        f->locked=true;
        f->released_at=down?0:us;
        return first;
    }
    if(f->locked){
        if(!f->released_at) f->released_at=us;
        if(us-f->released_at>=40000) f->locked=false;
    }
    return false;
}
static int ball(enum view mode,int index,int level){
    (void)level;
    if(mode==DARK_SCREEN) return 13;
    if(mode==LIST) return UP+index;
    return index==2 && mode==ERROR_EDIT?EDIT:0;
}
static int resolve_input(enum view mode,bool click,bool locked,int touch_key,int movement){
    if(click) return 13;
    if(locked) return 0;
    if(touch_key) return touch_key;
    return movement>=0?ball(mode,movement,0):0;
}
static int hit(enum view mode,int x,int y){
    if(x<0 || x>=320 || y<0 || y>=240) return 0;
    if(mode==DARK_SCREEN) return 13;
    if(y<204) return mode==LIST && y>=36 ? TAP+(y-36)/28 : 0;
    if(mode==LIST) return x<106?PREV:x<213?'r':NEXT;
    if(mode==ERROR_EDIT) return x<106?CANCEL:x<213?EDIT:13;
    if(mode==LEAVE) return x<160?CANCEL:0;
    if(mode==RESCAN) return 'r';
    return x<160?CANCEL:13;
}

// Paint directly into the SPI scanline. The emulator consumes the same bytes.
static uint16_t row[320];
static void fill(int x,int w,int color){
    for(int i=x;i<x+w;i++) row[i]=__builtin_bswap16(color);
}
static void text_row(int x,int v,int scale,const char *s,int color){
    if(v<0 || v>=scale*8) return;
    for(;*s && x+scale*8<=316;s++,x+=scale*8){
        unsigned c=(unsigned char)*s;
        unsigned bits=font8x8_basic[c<32||c>126?'?':c][v/scale];
        for(int k=0;k<8;k++) if(bits&(1u<<k)) fill(x+k*scale,scale,color);
    }
}
static void band(int y,int h,int z,const char *s,int fg,int bg){
    window(y,h);
    for(int j=0;j<h;j++){
        fill(0,320,bg);
        text_row(8,j-(h-8*z)/2,z,s,fg);
        pixels(row);
    }
}
// Original 14x12 pixel frog. Each row is a bitmask, drawn at 2x.
static void frog(int j,bool happy){
    static const unsigned short body[]={
        0x0f3c,0x1fbe,0x1ffe,0x1ffe,0x3fff,0x3fff,
        0x3fff,0x1ffe,0x0ffc,0x1ffe,0x3fff,0x3c0f
    };
    if(j<6 || j>=30) return;
    int r=(j-6)/2;
    for(int x=0;x<14;x++){
        if(!(body[r]&(1<<x))) continue;
        int a=x<7?x:13-x;
        int color=0x97ed;
        if(r>=1 && r<=3 && a>=2 && a<=4) color=WHITE;
        if((r==2 || r==3) && a==3) color=BG;
        if(r==5 && a<3) color=0xfd91;
        if((r==6 && a>=5) || (happy && r==5 && a==4)) color=BG;
        if((r==8 || r==9) && a>=4) color=0xeff3;
        fill(8+x*2,2,color);
    }
}
static void header(const char *title,const char *badge,int fg){
    window(0,36);
    for(int j=0;j<36;j++){
        fill(0,320,DARK);
        frog(j,badge[0]=='^');
        text_row(44,j-10,2,title,WHITE);
        int scale=(badge[0]=='^' || badge[0]=='o' || badge[0]==':') ? 2 : 1;
        text_row(312-8*scale*(int)strlen(badge),j-18+4*scale,scale,badge,fg);
        pixels(row);
    }
}
static void footer(const char *a,const char *b,const char *c){
    int count=b?3:2;
    window(204,36);
    for(int j=0;j<36;j++){
        fill(0,320,DARK);
        for(int i=0;i<count;i++){
            const char *s=i==0?a:i==count-1?c:b;
            int x=320*i/count;
            if(i && j>8 && j<27) fill(x,1,DIM);
            text_row(x+(160/count)-4*(int)strlen(s),j-14,1,s,i==count-1?MINT:WHITE);
        }
        pixels(row);
    }
}
static void password_dots(int len){
    char count[8];
    snprintf(count,sizeof count,"%02d",len);
    int visible=len>14?14:len;
    window(84,68);
    for(int j=0;j<68;j++){
        fill(0,320,DARK);
        int edge=(j==30 || j==37)?2:(j==31 || j==36);
        if(j>=30 && j<38)
            for(int i=0;i<visible;i++) fill(12+i*16+edge,8-2*edge,MINT);
        if(j>=41 && j<43) fill(10+16*visible,12,MINT);
        text_row(280,j-26,2,count,WHITE);
        pixels(row);
    }
}
static void network_row(int pos,const wifi_ap_record_t *ap,bool selected){
    int y=36+pos*28;
    if(!ap){band(y,28,1,"",WHITE,BG);return;}
    char label[23];
    snprintf(label,sizeof label,"%.22s",(const char *)ap->ssid);
    if(strlen((const char*)ap->ssid)>22) memcpy(label+20,"..",2);
    int n=1+(ap->rssi>=-80)+(ap->rssi>=-67)+(ap->rssi>=-55);
    int fg=selected?BG:!supported(ap->authmode)?GREY:WHITE;
    int accent=selected?BG:ap->authmode==WIFI_AUTH_OPEN?AMBER:GREY;
    window(y,28);
    for(int j=0;j<28;j++){
        fill(0,320,selected?MINT:BG);
        if(selected) text_row(8,j-10,1,">",BG);
        text_row(24,j-10,1,label,fg);
        text_row(216,j-10,1,security(ap->authmode),accent);
        for(int i=0;i<4;i++) if(j>=16-i*4 && j<20)
            fill(280+i*8,5,i<n?(selected?BG:MINT):(selected?0x3552:DIM));
        pixels(row);
    }
}
static void notice(const char *title,const char *name,const char *hint,const char *left,const char *right){
    header("WiFrog","T-DECK",MINT);
    band(36,66,2,title,WHITE,BG);
    band(102,34,1,name,GREY,BG);
    band(136,68,1,hint,AMBER,BG);
    footer(left,NULL,right);
}
static void show_error(const char *name,int why,bool edit){
    char detail[40];
    snprintf(detail,sizeof detail,"Wi-Fi event %d",why);
    header(why==LOST?"Link lost":"Join failed",":(",AMBER);
    band(36,48,1,name,GREY,BG);
    band(84,56,2,failure(why),AMBER,BG);
    band(140,64,1,why>0?detail:"Check signal or try another network",GREY,BG);
    footer("Networks",edit?"Edit":NULL,"Retry");
}
static void show_usb(int usb,const char *gateway){
    header("WiFrog",usb==1?"^_^":"o_o",usb==1?MINT:AMBER);
    band(120,48,2,usb==1?"USB configured":usb==2?"USB suspended":"USB waiting",usb==1?MINT:AMBER,DARK);
    band(168,36,1,usb==1?gateway:usb==2?"Wake host or reconnect USB":"Connect a USB data cable",WHITE,DARK);
}
static void show_station(const char *name,const char *addr){
    band(36,24,1,name,GREY,BG);
    band(60,34,2,"Wi-Fi connected",MINT,BG);
    band(94,26,1,addr,WHITE,BG);
    footer("Leave",NULL,"Screen off");
}
