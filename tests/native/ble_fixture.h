#pragma once
#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <mutex>

uint32_t clockMs=0xfffffff0u;
uint32_t millis(){return clockMs;}
std::function<void()> tick;
void vTaskDelay(uint32_t ms){clockMs+=ms;if(tick)tick();}
#define pdMS_TO_TICKS(ms) (ms)
#define F(s) (s)
struct SerialStub{void println(const char*){}} Serial;
std::atomic<bool> connected{false},encrypted{false},advertise{true};
struct Advertiser{
 int starts=0,stops=0;
 bool start(){starts++;return true;}
 bool stop(){stops++;return true;}
} adv;
struct BLEDevice{static Advertiser *getAdvertising(){return &adv;}};
void phoneOfferStopped(bool);

using esp_gatt_if_t=uint8_t;
constexpr uint8_t ESP_GATT_IF_NONE=255,ESP_GATT_OK=0,ESP_GATT_CANCEL=146;
enum esp_gattc_cb_event_t {
 ESP_GATTC_REG_EVT,ESP_GATTC_CANCEL_OPEN_EVT,ESP_GATTC_OPEN_EVT,ESP_GATTC_DISCONNECT_EVT,
 ESP_GATTC_CLOSE_EVT,ESP_GATTC_CONGEST_EVT,ESP_GATTC_DIS_SRVC_CMPL_EVT,ESP_GATTC_SEARCH_CMPL_EVT,
 ESP_GATTC_CFG_MTU_EVT,ESP_GATTC_REG_FOR_NOTIFY_EVT,ESP_GATTC_WRITE_DESCR_EVT,ESP_GATTC_NOTIFY_EVT
};
struct esp_ble_gattc_cb_param_t{
 struct Fields{
  uint8_t remote_bda[6],status;
  uint16_t conn_id,app_id,reason,mtu,handle,value_len;
  bool congested;
  const uint8_t *value;
 } reg,cancel_open,open,disconnect,close,congest,dis_srvc_cmpl,search_cmpl,cfg_mtu,reg_for_notify,write,notify;
};
struct esp_ble_gattc_cancel_open_params_t{esp_gatt_if_t gattc_if;uint8_t remote_bda[6];};
unsigned cancels=0,closes=0,mtuRequests=0,physicalCloses=0;
constexpr int ESP_OK=0;
int esp_ble_gap_disconnect(uint8_t *peer){
 assert(peer[5]==9);physicalCloses++;return ESP_OK;
}
void esp_ble_gattc_cancel_open(esp_ble_gattc_cancel_open_params_t *p){
 assert(p->gattc_if==1&&p->remote_bda[5]==9);cancels++;
}
void esp_ble_gattc_send_mtu_req(esp_gatt_if_t,uint16_t){mtuRequests++;}
int esp_ble_gattc_close(esp_gatt_if_t id,uint16_t conn){
 assert(id==1&&conn==2);closes++;return ESP_OK;
}
