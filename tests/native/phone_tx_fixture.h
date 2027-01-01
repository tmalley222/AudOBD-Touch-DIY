#include <atomic>
#include <algorithm>
#include <string>
#include <vector>
#include <cstring>
#include <cstdio>
#include "phone_tx.h"
#include "live_queue.h"
using std::min;
#ifndef TEST_LIVE_BYTES
#define TEST_LIVE_BYTES 256
#endif
using LiveReadings=LiveQueue<TEST_LIVE_BYTES>;
LiveReadings liveStore;LiveReadings *live=&liveStore;
uint8_t progress[8]={};bool progressReady=false;
constexpr uint32_t CATALOGUE_HASH=0x11223344,bootID=7;
char reply[7424];uint16_t connID=1;
std::atomic<bool> connected{true},encrypted{true},resetTx{false},congested{false};
bool approved=true,updating=false;
bool phoneLockOpen(){return approved;}
bool fastLink(){return updating;}
char lastID[40]="";
std::atomic<uint32_t> dropped{0},sent{0};
uint32_t clockMs=0,calls=0;
uint32_t millis(){return clockMs;}
#define portENTER_CRITICAL(x) ((void)0)
#define portEXIT_CRITICAL(x) ((void)0)
struct BLECharacteristic {uint16_t handle;uint16_t getHandle(){return handle;}};
struct BLE2902 {bool enabled=true;bool getNotifications(){return enabled;}};
struct TestServer {uint16_t mtu=23;unsigned disconnects=0;uint16_t getPeerMTU(uint16_t){return mtu;}
 void disconnect(uint16_t){disconnects++;}};
TestServer testServer;TestServer *server=&testServer;
BLECharacteristic testTx{10},testStream{20};BLECharacteristic *tx=&testTx,*stream=&testStream;
BLE2902 testTxCccd,testStreamCccd;BLE2902 *txCccd=&testTxCccd,*streamCccd=&testStreamCccd;
using esp_gatts_cb_event_t=int;using esp_gatt_if_t=uint8_t;
constexpr uint8_t ESP_GATT_IF_NONE=255,ESP_GATT_OK=0,ESP_GATT_CONGESTED=143;
constexpr int ESP_GATTS_CONF_EVT=1,ESP_GATTS_CONGEST_EVT=2,ESP_OK=0;
struct esp_ble_gatts_cb_param_t {struct {uint16_t conn_id,handle;uint8_t status;} conf;
 struct {uint16_t conn_id;bool congested;} congest;};
bool sendable=true,enqueue=true;
std::vector<std::string> packets;
int esp_ble_get_cur_sendable_packets_num(uint16_t){return sendable?1:0;}
int esp_ble_gatts_send_indicate(uint8_t,uint16_t,uint16_t,size_t n,uint8_t *data,bool){
 calls++;if(!enqueue)return -1;packets.emplace_back((char*)data,n);return 0;
}
