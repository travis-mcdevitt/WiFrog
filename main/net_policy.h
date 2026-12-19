#pragma once
// Keep policy independent of display and event-loop code.
static const char *security(wifi_auth_mode_t a) {
    switch (a) {
        case WIFI_AUTH_OPEN: return "OPEN";
        case WIFI_AUTH_WPA2_PSK:
        case WIFI_AUTH_WPA_WPA2_PSK: return "WPA2";
        case WIFI_AUTH_WPA3_PSK: return "WPA3";
        case WIFI_AUTH_WPA2_WPA3_PSK: return "MIX";
        case WIFI_AUTH_ENTERPRISE: case WIFI_AUTH_WPA3_ENTERPRISE:
        case WIFI_AUTH_WPA2_WPA3_ENTERPRISE: case WIFI_AUTH_WPA_ENTERPRISE:
        case WIFI_AUTH_WPA3_ENT_192: return "EAP";
        default: return "N/A";
    }
}
static bool supported(wifi_auth_mode_t a) {
    return a==WIFI_AUTH_OPEN || a==WIFI_AUTH_WPA2_PSK || a==WIFI_AUTH_WPA_WPA2_PSK ||
           a==WIFI_AUTH_WPA3_PSK || a==WIFI_AUTH_WPA2_WPA3_PSK;
}
static bool same_group(const wifi_ap_record_t *a, const wifi_ap_record_t *b) {
    return a->authmode == b->authmode && !strcmp((const char *)a->ssid,(const char *)b->ssid);
}
static int compact(wifi_ap_record_t *list, int n) {
    int count=0;
    for(int i=0;i<n;i++){
        if(!list[i].ssid[0]) continue;
        int j=0;
        while(j<count && !same_group(list+j,list+i)) j++;
        if(j==count || list[i].rssi>list[j].rssi) list[j]=list[i];
        if(j==count) count++;
    }
    return count;
}
static bool ambiguous(const wifi_ap_record_t *list, int n, int at) {
    for(int i=0;i<n;i++)
        if(i!=at && !strcmp((const char *)list[i].ssid,(const char *)list[at].ssid)) return true;
    return false;
}
enum { LOST=-4, SETUP=-3, TIMEOUT=-2, ONLINE=-1, JOINING=0 };
static const char *failure(int r) {
    switch(r){
        case WIFI_REASON_NO_AP_FOUND: return "Network gone";
        case WIFI_REASON_AUTH_FAIL: return "Check password";
        case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
        case WIFI_REASON_HANDSHAKE_TIMEOUT: return "Handshake timeout";
        case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
        case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD: return "Security mismatch";
        case TIMEOUT: return "Join timed out";
        case SETUP: return "Cannot start Wi-Fi";
        case LOST: return "Wi-Fi link lost";
        default: return "Disconnected";
    }
}
