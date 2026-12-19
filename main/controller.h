#pragma once
static wifi_ap_record_t aps[48];
static int total;
static bool enter(int k){return k==13 || k==10;}
static bool back(int k){return k==8 || k==127 || k==CANCEL;}
static int wait_key(enum view mode){
    int k;
    do{k=input(mode);}while(!k);
    return k;
}
static int choose(void){
    int at=0;
    for(;;){
        wifi_ap_record_t prev={0};
        if(total) prev=aps[at];
        notice("Scanning...","2.4 GHz networks","","","");
        uint16_t n=48;
        bool ok=scan(aps,&n);
        total=ok?compact(aps,n):0;
        at=0;
        if(!total){
            notice(ok?"No networks":"Scan failed","","Press a key or tap below","","Rescan");
            wait_key(RESCAN);
            continue;
        }
        for(int i=0;i<total;i++) if(same_group(&prev,aps+i)) at=i;
        int last_at=-1;
        for(;;){
            int page=at/6;
            if(last_at<0 || last_at/6!=page){
                char pages[24];
                snprintf(pages,sizeof pages,"%d / %d",page+1,(total+5)/6);
                header("Networks",pages,MINT);
                for(int i=0;i<6;i++){
                    int p=page*6+i;
                    network_row(i,p<total?aps+p:NULL,p==at);
                }
                footer(total>6?"< Prev":"","R Rescan",total>6?"Next >":"");
            }else if(last_at!=at){
                network_row(last_at%6,aps+last_at,false);
                network_row(at%6,aps+at,true);
            }
            last_at=at;
            int k=wait_key(LIST);
            if(k>=TAP && page*6+k-TAP<total) return page*6+k-TAP;
            if(k==UP||k=='w'||k=='W') at=(at+total-1)%total;
            if(k==DOWN||k=='s'||k=='S'||k==' ') at=(at+1)%total;
            if(k==NEXT && total>6) at=(page+1)*6>=total?0:(page+1)*6;
            if(k==PREV && total>6) at=page==0?(total-1)/6*6:(page-1)*6;
            if(k=='r'||k=='R') break;
            if(enter(k)) return at;
        }
    }
}
static bool password(wifi_config_t *cfg,const char *name,const char *auth){
    header("Password",auth,MINT);
    band(36,48,1,name,WHITE,BG);
    footer("Cancel",NULL,"Join");
    int len=strlen((char*)cfg->sta.password);
    bool warn=false;
    for(;;){
        password_dots(len);
        band(152,52,1,warn?(len==63?"Maximum length reached":"Use 8 to 63 characters"):
             "Backspace deletes   Enter joins",warn?AMBER:GREY,BG);
        int k=wait_key(FORM);
        if(k==CANCEL) return false;
        warn=false;
        if(back(k)){
            if(!len) return false;
            cfg->sta.password[--len]=0;
        }else if(enter(k)){
            if(len>=8) return true;
            warn=true;
        }else if(k>=32 && k<=126){
            if(len<63) cfg->sta.password[len++]=k;
            else warn=true;
        }
    }
}
static int connected(const char *name){
    int usb=-1;
    uint32_t prev_ip=0,prev_gw=0;
    int64_t next=0;
    for(;;){
        int event=link_event();
        if(event!=ONLINE) return event;
        if(now_us()>=next){
            next=now_us()+500000;
            uint32_t ip=local_ip(false),gw=local_ip(true);
            if(!ip) return LOST;
            char caption[40];
            if(ip!=prev_ip){
                format_ip(caption,"Wi-Fi IP",ip);
                show_station(name,caption);
                prev_ip=ip;
            }
            int status=usb_state();
            if(status!=usb || gw!=prev_gw){
                format_ip(caption,"USB gateway",gw);
                show_usb(status,gw?caption:"Waiting for gateway");
                prev_gw=gw;
                usb=status;
            }
        }
        int k=input(DASH);
        if(back(k)) return 0;
        if(enter(k)){
            // Only switch the LCD backlight. Do not suspend the USB or Wi-Fi tasks.
            backlight(false);
            while(link_event()==ONLINE && !input(DARK_SCREEN)) {}
            backlight(true);
        }
    }
}
static void join(int at){
    wifi_ap_record_t *ap=aps+at;
    const char *name=(const char*)ap->ssid;
    bool open=ap->authmode==WIFI_AUTH_OPEN;
    if(!supported(ap->authmode)){
        notice("Unsupported",name,"Choose open or WPA2 / WPA3 Personal","Networks","Back");
        wait_key(FORM);
        return;
    }
    wifi_config_t cfg={0};
    memcpy(cfg.sta.ssid,name,32);
    if(ambiguous(aps,total,at)){
        cfg.sta.bssid_set=true;
        memcpy(cfg.sta.bssid,ap->bssid,6);
    }
    if(open){
        notice("Open network",name,"Traffic may be unencrypted","Cancel","Join");
        if(!enter(wait_key(FORM))) return;
    }else{
        cfg.sta.threshold.authmode=ap->authmode==WIFI_AUTH_WPA3_PSK?WIFI_AUTH_WPA3_PSK:WIFI_AUTH_WPA2_PSK;
        cfg.sta.sae_pwe_h2e=WPA3_SAE_PWE_BOTH;
    }
    bool edit=!open, use_driver=false;
    for(;;){
        if(edit && !password(&cfg,name,security(ap->authmode))) break;
        notice("Joining...",name,"","Cancel","");
        int result=start_link(use_driver?NULL:&cfg);
        int64_t deadline=now_us()+22000000;
        while(result==JOINING){
            if(back(input(LEAVE))) goto leave;
            result=link_event();
            if(result==JOINING && now_us()>=deadline) result=TIMEOUT;
        }
        if(result==ONLINE){
            explicit_bzero(cfg.sta.password,sizeof cfg.sta.password);
            use_driver=true;
            result=connected(name);
            if(!result) break;
        }
        stop_link();
        show_error(name,result,!open);
        int k;
        do{k=wait_key(open?ERROR_RETRY:ERROR_EDIT);}
        while(!back(k) && !enter(k) && (open || (k!=EDIT && k!='e' && k!='E')));
        if(back(k)) break;
        edit=!enter(k);
        if(edit) use_driver=false;
    }
leave:
    explicit_bzero(&cfg,sizeof cfg);
    stop_link();
    clear_link(&cfg);
}
