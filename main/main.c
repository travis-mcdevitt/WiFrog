#include <stdio.h>
#include <string.h>
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "driver/i2c_master.h"
#include "esp_timer.h"
#include "esp_bridge.h"
#include "esp_event.h"
#include "esp_wifi.h"
#include "esp_random.h"
#include "esp_mac.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#if !CONFIG_BRIDGE_DATA_FORWARDING_NETIF_USB || !CONFIG_BRIDGE_EXTERNAL_NETIF_STATION
#error Enable USB forwarding and station uplink
#endif

static void high(int pin) {
    gpio_set_direction(pin, GPIO_MODE_OUTPUT);
    gpio_set_level(pin, 1);
}
static spi_device_handle_t lcd;
static void send_lcd(int dc, const void *buf, size_t n) {
    gpio_set_level(11, dc);
    spi_transaction_t tr = {.length=n*8, .tx_buffer=buf};
    spi_device_polling_transmit(lcd,&tr);
}
static void command(uint8_t c) { send_lcd(0,&c,1); }
static void display_init(void) {
    spi_bus_config_t b = {.mosi_io_num=41,.miso_io_num=38,.sclk_io_num=40,
                          .quadwp_io_num=-1,.quadhd_io_num=-1};
    spi_device_interface_config_t d = {.clock_speed_hz=20000000,.spics_io_num=12,.queue_size=1};
    if (spi_bus_initialize(SPI2_HOST,&b,SPI_DMA_CH_AUTO)!=ESP_OK) return;
    if (spi_bus_add_device(SPI2_HOST,&d,&lcd)!=ESP_OK) return;
    high(11);
    command(1); vTaskDelay(pdMS_TO_TICKS(160));
    command(0x11); vTaskDelay(pdMS_TO_TICKS(150));
    command(0x36); send_lcd(1,(uint8_t[]){0x60},1);
    command(0x3a); send_lcd(1,(uint8_t[]){0x55},1);
    command(0x21); command(0x29);
}


static i2c_master_dev_handle_t kb;
static void window(int y,int h){
    if(!lcd) return;
    command(0x2a); send_lcd(1,(uint8_t[]){0,0,1,63},4);
    command(0x2b); send_lcd(1,(uint8_t[]){0,y,0,y+h-1},4);
    command(0x2c);
}
static void pixels(const uint16_t *buf){ if(lcd) send_lcd(1,buf,640); }
#include "ui.h"
#include "tusb.h"
#include <stdatomic.h>
static i2c_master_dev_handle_t touch;
static const int pins[]={3,15,1,2};
static int last[4];
static atomic_bool press_pending;
static click_filter_t button;
static void press_isr(void *arg){atomic_store(&press_pending,true);}
static void backlight(bool on){gpio_set_level(GPIO_NUM_42,on);}

static void navigation(i2c_master_bus_handle_t bus){
    for(int i=0;i<4;i++){
        gpio_set_direction(pins[i],GPIO_MODE_INPUT);
        gpio_set_pull_mode(pins[i],GPIO_PULLUP_ONLY);
        last[i]=gpio_get_level(pins[i]);
    }
    gpio_config_t sw={.pin_bit_mask=1ULL<<GPIO_NUM_0,.mode=GPIO_MODE_INPUT,
        .pull_up_en=GPIO_PULLUP_ENABLE,.intr_type=GPIO_INTR_NEGEDGE};
    ESP_ERROR_CHECK(gpio_config(&sw));
    button.locked=!gpio_get_level(GPIO_NUM_0);
    esp_err_t isr=gpio_install_isr_service(0);
    if(isr==ESP_OK || isr==ESP_ERR_INVALID_STATE){
        if(gpio_isr_handler_add(GPIO_NUM_0,press_isr,NULL)!=ESP_OK) gpio_intr_disable(GPIO_NUM_0);
    }else gpio_intr_disable(GPIO_NUM_0);
    for(int a=0;a<2;a++){
        int addr=a?0x14:0x5d;
        if(i2c_master_probe(bus,addr,40)!=ESP_OK) continue;
        i2c_device_config_t dev={.dev_addr_length=I2C_ADDR_BIT_LEN_7,.device_address=addr,.scl_speed_hz=100000};
        i2c_master_bus_add_device(bus,&dev,&touch);
        break;
    }
}
static int tap(enum view mode){
    static bool held;
    uint8_t buf[9];
    if(!touch || i2c_master_transmit_receive(touch,(uint8_t[]){0x81,0x4e},2,buf,sizeof buf,30)!=ESP_OK || !(buf[0]&128)) return 0;
    i2c_master_transmit(touch,(uint8_t[]){0x81,0x4e,0},3,30);
    if(!(buf[0]&15)){held=false; return 0;}
    if(held) return 0;
    held=true;
    int x=buf[4]+256*buf[5], y=239-(buf[2]+256*buf[3]);
    return hit(mode,x,y);
}
static int input(enum view mode) {
    uint8_t k=0;
    vTaskDelay(pdMS_TO_TICKS(20));
    int touch_key=tap(mode),movement=-1;
    for(int i=0;i<4;i++){
        int level=gpio_get_level(pins[i]);
        if(last[i]!=level){
            last[i]=level;
            if(movement<0) movement=i;
        }
    }
    bool edge=atomic_exchange(&press_pending,false);
    bool click=select_press(&button,edge,!gpio_get_level(GPIO_NUM_0),esp_timer_get_time());
    int action=resolve_input(mode,click,button.locked,touch_key,movement);
    if(action) return action;
    if(i2c_master_receive(kb,&k,1,50)!=ESP_OK) return 0;
    return k;
}

// The event task publishes a single state. Query addresses only from the UI task.
static atomic_int link_status;
static void change(void *ctx,esp_event_base_t base,int32_t id,void *data){
    if(base==IP_EVENT){
        if(id==IP_EVENT_STA_GOT_IP){
            if(((ip_event_got_ip_t*)data)->esp_netif==esp_bridge_get_station_netif())
                link_status=ONLINE;
        }else if(link_status==ONLINE) link_status=LOST;
    }else{
        int r=((wifi_event_sta_disconnected_t*)data)->reason;
        link_status=r?r:LOST;
    }
}
static int link_event(void){return link_status;}
static int64_t now_us(void){return esp_timer_get_time();}
static int usb_state(void){return !tud_mounted()?0:tud_suspended()?2:1;}
static uint32_t local_ip(bool usb){
    esp_netif_ip_info_t info;
    esp_netif_t *iface=usb?esp_bridge_get_usb_netif():esp_bridge_get_station_netif();
    return iface && esp_netif_get_ip_info(iface,&info)==ESP_OK?info.ip.addr:0;
}
static void format_ip(char *out,const char *label,uint32_t value){
    esp_ip4_addr_t ip={.addr=value};
    snprintf(out,40,"%s   " IPSTR,label,IP2STR(&ip));
}
static bool scan(wifi_ap_record_t *list,uint16_t *n){
    return esp_wifi_scan_start(NULL,true)==ESP_OK && esp_wifi_scan_get_ap_records(n,list)==ESP_OK;
}
static int start_link(wifi_config_t *cfg){
    link_status=JOINING;
    if(cfg && esp_wifi_set_config(WIFI_IF_STA,cfg)!=ESP_OK) return SETUP;
    return esp_wifi_connect()==ESP_OK?JOINING:SETUP;
}
static void stop_link(void){
    esp_wifi_disconnect();
    vTaskDelay(pdMS_TO_TICKS(250));
}
static void clear_link(wifi_config_t *empty){
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA,empty));
}
#include "controller.h"
void app_main(void){
    high(10); vTaskDelay(pdMS_TO_TICKS(200));
    high(12); high(9); high(39);
    display_init();
    notice("Starting...","T-Deck Plus","","","");
    high(42);
    i2c_master_bus_handle_t bus;
    i2c_master_bus_config_t b={.i2c_port=I2C_NUM_0,.sda_io_num=18,.scl_io_num=8,
        .clk_source=I2C_CLK_SRC_DEFAULT,.glitch_ignore_cnt=7,.flags.enable_internal_pullup=true};
    i2c_device_config_t d={.dev_addr_length=I2C_ADDR_BIT_LEN_7,.device_address=0x55,.scl_speed_hz=100000};
    ESP_ERROR_CHECK(i2c_new_master_bus(&b,&bus));
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus,&d,&kb));
    while(i2c_master_probe(bus,0x55,100)!=ESP_OK){
        notice("Keyboard offline","","Retrying...","","");
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    navigation(bus);
    if(nvs_flash_init()!=ESP_OK){notice("NVS error","","Storage left intact","","");return;}
    uint8_t mac[6];
    esp_fill_random(mac,sizeof mac);
    mac[0]=(mac[0]&0xfc)|2;
    ESP_ERROR_CHECK(esp_base_mac_addr_set(mac));
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT,IP_EVENT_STA_GOT_IP,change,NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT,IP_EVENT_STA_LOST_IP,change,NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT,WIFI_EVENT_STA_DISCONNECTED,change,NULL));
    esp_bridge_create_all_netif();
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    while(1){
        int at=choose();
        if(at>=0) join(at);
    }
}
