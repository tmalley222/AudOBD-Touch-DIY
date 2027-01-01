#include "link.h"
#include "hardware.h"

#include <BLEDevice.h>
#include <BLESecurity.h>
#include <esp_gattc_api.h>
#include <esp_gatt_common_api.h>
#include "phone.h"
#include "boot_diag.h"
#include <esp_gap_ble_api.h>
#include <Preferences.h>

Link carLink;

namespace {

// The CX's BLE UART. Service FFF0, write FFF2, notify FFF1.
constexpr uint16_t SVC_ID = 0xFFF0, TX_ID = 0xFFF2, RX_ID = 0xFFF1;   // we write TX, RX notifies
BLEUUID SVC_UUID(SVC_ID);
esp_bt_uuid_t uuid16(uint16_t v) { esp_bt_uuid_t u = {}; u.len = ESP_UUID_LEN_16; u.uuid.uuid16 = v; return u; }

// The gauge's own connection to the adapter. The library's BLEClient removes
// its app from the Bluetooth stack after every failed dial and every lost
// link, and the stack then drops each link that no app holds: the phone's.
// With no adapter in range the phone was cut off every 13 s.
// This app is registered once and stays.
constexpr uint16_t APP_ID = 0x4F42;
std::atomic<int> gattIf{ESP_GATT_IF_NONE};
std::atomic<uint16_t> connId{0};
std::atomic<uint64_t> dialMac{0};      // the address being dialled or connected
std::atomic<bool> dialing{false};
std::atomic<uint16_t> sendHandle{0};   // 0 until the UART is open

// Notifications land in a BLE callback, not on the OBD task, so the handoff is
// a lock-free ring. It is sized for several full 247-byte MTU packets: a
// multi-frame reply can arrive as more than one notification and losing the
// tail of a reply is indistinguishable from a truncated one.
const size_t RX_CAP = 2048;
volatile uint8_t rxBuf[RX_CAP];
std::atomic<size_t> rxHead{0};   // written by the BLE callback
std::atomic<size_t> rxTail{0};   // read by the OBD task
std::atomic<uint32_t> rxDropped{0};

std::atomic<bool> adapterConnected{false};
std::atomic<bool> carCongested{false},closing{false};
std::atomic<uint32_t> lostLinks{0};
std::atomic<uint16_t> lastReason{0};
std::atomic<uint64_t> bondedMac{0};
// The chosen adapter as 48 bits, most significant byte first as printed.
std::atomic<uint64_t> adapterMac{0};
void macBytes(uint64_t mac, uint8_t out[6]) {
  for (int i = 0; i < 6; i++) out[i] = (uint8_t)(mac >> (8 * (5 - i)));
}
uint64_t macOf(const uint8_t *b) {
  uint64_t m = 0;
  for (int i = 0; i < 6; i++) m = (m << 8) | b[i];
  return m;
}
std::atomic<int> registerResult{-1},openResult{-1},authResult{-1},notifyResult{-1},descriptorResult{-1},searchResult{-1};
std::atomic<uint16_t> receiveHandle{0},descriptorHandle{0},mtuNow{0};
class SecurityCB:public BLESecurityCallbacks {
 uint32_t onPassKeyRequest() override {return 0;}
 void onPassKeyNotify(uint32_t) override {}
 bool onSecurityRequest() override {return true;}
 bool onConfirmPIN(uint32_t) override {return true;}
 void onAuthenticationComplete(esp_ble_auth_cmpl_t result) override {
  if(macOf(result.bd_addr)==dialMac.load()){
    if(result.success)bondedMac=macOf(result.bd_addr);
    authResult=result.success?0:result.fail_reason;
  }
  else phoneSecurityEvent(result.bd_addr,result.success);
 }
};
SecurityCB securityCB;
bool waitStatus(std::atomic<int> &result,uint32_t timeout){
 const uint32_t start=millis();
 while(result.load()<0&&millis()-start<timeout&&adapterConnected)vTaskDelay(pdMS_TO_TICKS(5));
 return adapterConnected&&result.load()==0;
}
// For what does not need the link to be up.
bool waitAnswer(std::atomic<int> &result,uint32_t timeout){
 const uint32_t start=millis();
 while(result.load()<0&&millis()-start<timeout)vTaskDelay(pdMS_TO_TICKS(5));
 return result.load()>=0;
}
void onNotify(const uint8_t *data, size_t len);
void lostPeer(const uint8_t *address,uint16_t id,uint16_t reason){
 if(macOf(address)!=dialMac||id!=connId||!adapterConnected.exchange(false))return;
 sendHandle=0;
 // CLOSE and DISCONNECT can both report the same loss. Local closes include
 // failed setup and a manual adapter change, counted separately from RF loss.
 if(!closing){lastReason=reason;lostLinks++;}
}
void gattHandler(esp_gattc_cb_event_t event,esp_gatt_if_t interface,esp_ble_gattc_cb_param_t *p){
 if(event==ESP_GATTC_REG_EVT){
  if(p->reg.app_id==APP_ID){if(p->reg.status==ESP_GATT_OK)gattIf=interface;registerResult=p->reg.status;}
  return;
 }
 if(gattIf==ESP_GATT_IF_NONE||(interface!=gattIf&&interface!=ESP_GATT_IF_NONE))return;
 switch(event){
  case ESP_GATTC_CANCEL_OPEN_EVT:
   if(dialing&&macOf(p->cancel_open.remote_bda)==dialMac&&p->cancel_open.status==ESP_GATT_OK){
    dialing=false;openResult=ESP_GATT_CANCEL;
   }
   break;
  case ESP_GATTC_OPEN_EVT:
   if(!dialing||macOf(p->open.remote_bda)!=dialMac)break;
   if(p->open.status==ESP_GATT_OK){
    connId=p->open.conn_id;adapterConnected=true;
    esp_ble_gattc_send_mtu_req(interface,p->open.conn_id);   // large packets from the start, as the library asks
   }
   dialing=false;openResult=p->open.status;break;
  // Sent for every link, the phone's included.
  case ESP_GATTC_DISCONNECT_EVT:lostPeer(p->disconnect.remote_bda,p->disconnect.conn_id,p->disconnect.reason);break;
  case ESP_GATTC_CLOSE_EVT:lostPeer(p->close.remote_bda,p->close.conn_id,p->close.reason);break;
  case ESP_GATTC_CONGEST_EVT:if(adapterConnected&&p->congest.conn_id==connId)carCongested=p->congest.congested;break;
  case ESP_GATTC_DIS_SRVC_CMPL_EVT:if(p->dis_srvc_cmpl.conn_id==connId)searchResult=p->dis_srvc_cmpl.status;break;
  case ESP_GATTC_SEARCH_CMPL_EVT:if(p->search_cmpl.conn_id==connId)searchResult=p->search_cmpl.status;break;
  case ESP_GATTC_CFG_MTU_EVT:if(p->cfg_mtu.conn_id==connId&&p->cfg_mtu.status==ESP_GATT_OK)mtuNow=p->cfg_mtu.mtu;break;
  case ESP_GATTC_REG_FOR_NOTIFY_EVT:if(p->reg_for_notify.handle==receiveHandle)notifyResult=p->reg_for_notify.status;break;
  case ESP_GATTC_WRITE_DESCR_EVT:if(p->write.handle==descriptorHandle&&p->write.conn_id==connId)descriptorResult=p->write.status;break;
  case ESP_GATTC_NOTIFY_EVT:if(adapterConnected&&p->notify.handle==receiveHandle&&p->notify.conn_id==connId)onNotify(p->notify.value,p->notify.value_len);break;
  default:break;
 }
}
void closeLink();
// The OBD task sets this before requesting an open and clears it only
// once the link is accepted or a timed-out attempt has been cleaned up.
bool pendingOpen=false;
bool cancelDial(){
 // Disconnect is for an established ACL. A pending open needs its own cancel
 // and completion. Never erase an OPEN that raced the timeout or start a
 // second scan/dial while the controller still owns the first attempt.
 if(!pendingOpen)return true;
 if(dialing){
  esp_ble_gattc_cancel_open_params_t p={};
  p.gattc_if=esp_gatt_if_t(gattIf.load());macBytes(dialMac,p.remote_bda);
  esp_ble_gattc_cancel_open(&p);
 }
 if(!waitAnswer(openResult,3000)){Serial.println(F("ble: dial still pending"));return false;}
 // OPEN may have won the race against cancellation. Finish closing the
 // orphan first. A manual scan of a healthy connection skips this path.
 closeLink();
 if(adapterConnected)return false;
 pendingOpen=false;
 phoneHold(false);
 return true;
}
void closeLink(){
 if(!adapterConnected)return;
 closing=true;
 const uint16_t oldConn=connId.load();
 const uint64_t oldPeer=dialMac.load();
 const auto stillOpen=[&]{
  return adapterConnected&&connId==oldConn&&dialMac==oldPeer;
 };
 const auto waitForClose=[&]{
  const uint32_t start=millis();
  while(stillOpen()&&millis()-start<2000)vTaskDelay(pdMS_TO_TICKS(5));
 };
 if(esp_ble_gattc_close(esp_gatt_if_t(gattIf.load()),oldConn)==ESP_OK)waitForClose();
 // A rejected close or missing completion can block all subsequent scans.
 // Disconnect only the old CX by its own address, never the phone or the
 // newly selected adapter. Still require the stack to confirm teardown.
 if(oldPeer&&stillOpen()){
  uint8_t peer[6];macBytes(oldPeer,peer);
  Serial.println(F("ble: adapter close stalled, releasing old link"));
  if(esp_ble_gap_disconnect(peer)==ESP_OK)waitForClose();
 }
}

// The adapter's own announcement, heard before it is dialled, and how strongly.
std::atomic<bool> listening{false}, heard{false};
std::atomic<int> signalNow{0};                       // dBm; 0 = not heard
std::atomic<int> scanReady{-1}, scanEnded{-1};
std::atomic<bool> anySignal{false};                  // heard at all in this scan, however faintly
bool hearAdapter(uint32_t ms){
 esp_ble_scan_params_t p={};
 p.scan_type=BLE_SCAN_TYPE_PASSIVE;p.own_addr_type=BLE_ADDR_TYPE_PUBLIC;p.scan_filter_policy=BLE_SCAN_FILTER_ALLOW_ALL;
 // 60 and 40 ms; with a phone on the line 100 and 30, for it is served every 30 ms.
 p.scan_interval=phoneConnected()?160:96;p.scan_window=phoneConnected()?48:64;
 p.scan_duplicate=BLE_SCAN_DUPLICATE_DISABLE;
 heard=false;anySignal=false;scanReady=-1;listening=true;
 if(esp_ble_gap_set_scan_params(&p)!=ESP_OK||!waitAnswer(scanReady,2000)||scanReady!=0){listening=false;return false;}
 scanReady=-1;
 // Bound the controller scan too. A rejected STOP may leave it running
 // and cause the next scan configuration to be refused. Give START its
 // two-second acknowledgement window and one second of rounding margin.
 // A dial still requires an explicit successful STOP below.
 const uint32_t scanSeconds=ms/1000+3;
 if(esp_ble_gap_start_scanning(scanSeconds)!=ESP_OK){listening=false;return false;}
 const bool started=waitAnswer(scanReady,2000)&&scanReady==0;
 const uint32_t start=millis();
 while(started&&!heard&&millis()-start<ms)vTaskDelay(pdMS_TO_TICKS(5));
 listening=false;scanEnded=-1;
 if(!anySignal)signalNow=0;                          // unplugged: the last strength no longer holds
 if(!heard&&signalNow&&signalNow<Link::FAINT)Serial.printf("ble: adapter too faint, %d dBm\n",signalNow.load());
 const bool stopped=esp_ble_gap_stop_scanning()==ESP_OK&&waitAnswer(scanEnded,1000)&&scanEnded==0;
 return started&&stopped&&heard;
}
// Phase 0 capture.
volatile uint16_t grantedInterval = 0;   // units of 1.25 ms
volatile uint8_t connParamStatus = 0xFF;

void onNotify(const uint8_t *data, size_t len) {
  // The BLE task is the only producer. Publish a notification in one
  // operation so multi-frame replies don't fence both cores per byte.
  size_t head=rxHead.load(std::memory_order_relaxed);
  const size_t tail=rxTail.load(std::memory_order_acquire);
  for (size_t i = 0; i < len; i++) {
    const size_t next = (head + 1) % RX_CAP;
    if (next == tail) { rxDropped++; break; }
    rxBuf[head] = data[i];
    head = next;
  }
  rxHead.store(head,std::memory_order_release);
}

// Called for EVERY GAP event, after the core's own handler. This is the only
// place the CX-granted connection interval is observable on this device.

void gapHandler(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *param) {
  switch (event) {
    case ESP_GAP_BLE_SCAN_PARAM_SET_COMPLETE_EVT: if (listening) scanReady = param->scan_param_cmpl.status; return;
    case ESP_GAP_BLE_SCAN_START_COMPLETE_EVT: if (listening) scanReady = param->scan_start_cmpl.status; return;
    case ESP_GAP_BLE_SCAN_STOP_COMPLETE_EVT: scanEnded = param->scan_stop_cmpl.status; return;
    case ESP_GAP_BLE_ADV_START_COMPLETE_EVT: phoneOffered(param->adv_start_cmpl.status == ESP_BT_STATUS_SUCCESS); return;
    case ESP_GAP_BLE_ADV_STOP_COMPLETE_EVT: phoneOfferStopped(param->adv_stop_cmpl.status==ESP_BT_STATUS_SUCCESS); return;
    case ESP_GAP_BLE_READ_RSSI_COMPLETE_EVT:
      if (param->read_rssi_cmpl.status == ESP_BT_STATUS_SUCCESS && macOf(param->read_rssi_cmpl.remote_addr) == adapterMac.load())
        signalNow = param->read_rssi_cmpl.rssi;
      return;
    case ESP_GAP_BLE_SCAN_RESULT_EVT:
      if (listening && param->scan_rst.search_evt == ESP_GAP_SEARCH_INQ_RES_EVT && macOf(param->scan_rst.bda) == adapterMac.load()) {
        signalNow = param->scan_rst.rssi;
        anySignal = true;
        if (signalNow >= Link::FAINT) heard = true;
      }
      return;
    case ESP_GAP_BLE_UPDATE_CONN_PARAMS_EVT: break;
    default: return;
  }

  // WHICH PEER. The phone link negotiates its own parameters (24-36, i.e.
  // 45 ms) on the same stack, and without this filter whichever connection
  // updated last would be reported as the answer. Phase 0 exists to measure
  // what the CAR ADAPTER grants; a phone's 45 ms recorded as the CX's would be
  // a wrong number presented as a measurement, which is the one thing this
  // project refuses to ship.
  const bool isAdapter = macOf(param->update_conn_params.bda) == adapterMac.load();

  if (!isAdapter) return;
  grantedInterval = param->update_conn_params.conn_int;
  connParamStatus = param->update_conn_params.status;
}

}  // namespace

void Link::loadAdapter() {
  uint64_t mac = 0;
  Preferences prefs;
  if (prefs.begin("link", true)) {
    char text[18] = "";
    uint64_t stored = 0;
    if (prefs.getString("adapter", text, sizeof(text)) && adapterParse(text, stored)) mac = stored;
    prefs.end();
  }
  adapterMac = mac;
  if (prefs.begin("link", true)) {
    char last[80] = "";
    if (prefs.getString("trouble", last, sizeof(last))) Serial.printf("ble: last saved trouble: %s\n", last);
    prefs.end();
  }
  char shown[18];
  adapterFormat(mac, shown);
  Serial.printf("ble: adapter %s\n", shown);
}

uint64_t Link::adapter() const { return adapterMac.load(); }

bool Link::setAdapter(uint64_t mac) {
  if (!mac) return false;
  char text[18];
  adapterFormat(mac, text);
  Preferences prefs;
  if (!prefs.begin("link", false)) return false;
  const bool ok = prefs.putString("adapter", text) == strlen(text);
  prefs.end();
  if (ok) { adapterMac = mac; lastFail_ = LF_NONE; failures_ = 0; }
  return ok;
}

// Keep the Bluedroid bond-list walk off the rendering and phone paths. Read
// it at startup and before a new dial, then track authentication and removal.
bool Link::bonded() const {const uint64_t mac=adapterMac.load();return mac&&mac==bondedMac;}
static void refreshBond(uint64_t mac) {
  const int n = esp_ble_get_bond_device_num();
  if (n <= 0) {if(n==0)bondedMac=0;return;}
  int count = n < 16 ? n : 16;
  auto *list = static_cast<esp_ble_bond_dev_t *>(malloc(sizeof(esp_ble_bond_dev_t) * count));
  if (!list) return;
  bool found = false;
  if (esp_ble_get_bond_device_list(&count, list) == ESP_OK){
    for (int i = 0; i < count && !found; i++) found = macOf(list[i].bd_addr) == mac;
    bondedMac=found?mac:0;
  }
  free(list);
}

void Link::forgetBond() {
  uint8_t b[6];
  macBytes(adapterMac.load(), b);
  const esp_err_t rc = esp_ble_remove_bond_device(b);
  if(rc==ESP_OK)bondedMac=0;
  Serial.printf("ble: adapter bond removed rc=%d\n", (int)rc);
}

void Link::fail(LinkFail why) {
  lastFail_ = why;
  failures_++;
  lastFailAt_ = millis();
}

void Link::noteSetupFailed() { noteTrouble("elm", 0); fail(LF_SETUP); }

// What went wrong after the adapter answered, kept through a power cycle: in
// the car there is no serial log. At most four writes per boot.
void Link::noteTrouble(const char *step, int code) {
  char line[80];
  snprintf(line, sizeof(line), "%s code=%d link=%d bonded=%d phone=%d at=%lus heap=%u", step, code,
           (int)adapterConnected.load(), (int)bonded(), (int)phoneConnected(),
           (unsigned long)(millis() / 1000), (unsigned)ESP.getMaxAllocHeap());
  Serial.printf("ble: trouble %s\n", line);
  static uint8_t saved = 0;
  if (saved >= 4) return;
  Preferences prefs;
  if (!prefs.begin("link", false)) return;
  prefs.putString("trouble", line);
  prefs.end();
  saved++;
}

uint8_t Link::scan(uint32_t seconds, AdapterSeen *out, uint8_t max) {
  if(!cancelDial())return 0;
  BLEScan *scanner = BLEDevice::getScan();
  scanner->setActiveScan(true);
  scanner->setInterval(100);
  scanner->setWindow(99);
  BLEScanResults *results = scanner->start(seconds, false);
  uint8_t n = 0;
  const int count = results ? results->getCount() : 0;
  for (int i = 0; i < count && n < max; i++) {
    BLEAdvertisedDevice d = results->getDevice(i);
    const uint64_t mac = macOf(d.getAddress().getNative());
    String name = d.haveName() ? d.getName() : String("");
    String lower = name;
    lower.toLowerCase();
    const bool fff0 = d.haveServiceUUID() && d.isAdvertisingService(SVC_UUID);
    const bool obdName = lower.indexOf("obd") >= 0 || lower.indexOf("vlink") >= 0 ||
                         lower.indexOf("vgate") >= 0 || lower.indexOf("elm") >= 0;
    // Phones, TVs and watches are noise here. Keep adapters and the chosen one.
    if (!(fff0 || obdName) && mac != adapterMac.load()) continue;
    if (!mac || lower.indexOf("obdeleven") >= 0) continue;
    AdapterSeen &a = out[n++];
    adapterFormat(mac, a.address);
    snprintf(a.name, sizeof(a.name), "%s", name.c_str());
    a.rssi = (int8_t)d.getRSSI();
    a.obd = fff0 || obdName;
  }
  scanner->clearResults();
  Serial.printf("ble: scan heard %d, %u adapter(s)\n", count, (unsigned)n);
  return n;
}

uint16_t Link::negotiatedMtu() { return mtuNow; }
uint32_t Link::drops() {return lostLinks;}
uint16_t Link::dropReason() {return lastReason;}
int Link::signal() { return signalNow; }
void Link::pollSignal() {
  if (!adapterConnected || listening || dialing) return;
  uint8_t b[6];
  macBytes(adapterMac.load(), b);
  esp_ble_gap_read_rssi(b);
}
float Link::grantedIntervalMs() { return grantedInterval * 1.25f; }
uint16_t Link::grantedIntervalRaw() { return grantedInterval; }
uint8_t Link::lastConnParamStatus() { return connParamStatus; }

bool Link::begin() {
  // init() fails SILENTLY if you do not check it. That cost hours once.
  loadAdapter();
  if (!BLEDevice::init(AUDOBD_TRI ? "AudOBD Tri" : AUDOBD_LITE ? "AudOBD Lite" : AUDOBD_TOUCH ? "AudOBD Touch" : "audobd")) {
    Serial.println(F("ble: init FAILED"));
    state_ = LINK_FAILED;
    return false;
  }
  BLEDevice::setCustomGapHandler(gapHandler);
  BLEDevice::setCustomGattcHandler(gattHandler);
  BLEDevice::setSecurityCallbacks(&securityCB);
  BLESecurity::setAuthenticationMode(ESP_LE_AUTH_REQ_SC_BOND);
  BLESecurity::setCapability(ESP_IO_CAP_NONE);
  BLESecurity::setInitEncryptionKey(ESP_BLE_ENC_KEY_MASK | ESP_BLE_ID_KEY_MASK);
  BLESecurity::setRespEncryptionKey(ESP_BLE_ENC_KEY_MASK | ESP_BLE_ID_KEY_MASK);
  BLESecurity::setForceAuthentication(false);
  BLEDevice::setMTU(247);
  refreshBond(adapterMac.load());
  // Standalone DIY firmware acts as a client of the car adapter only.
  // Leave the optional companion server and phone advertising off.
  Serial.printf("ble: init ok, heap=%u largest=%u\n",
                (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
  state_ = LINK_IDLE;
  return true;
}

bool Link::connect() {
  state_ = LINK_CONNECTING;
  const uint64_t target=adapterMac.load();
  if (!target) {
    Serial.println(F("ble: select your CX on the gauge or in the app"));
    state_ = LINK_FAILED;
    fail(LF_REFUSED);
    return false;
  }

  uint8_t peer[6];
  macBytes(target, peer);
  if (gattIf == ESP_GATT_IF_NONE) {
    registerResult = -1;
    if (esp_ble_gattc_app_register(APP_ID) != ESP_OK || !waitAnswer(registerResult, 3000) || gattIf == ESP_GATT_IF_NONE) {
      Serial.printf("ble: client registration failed %d\n", registerResult.load());
      state_ = LINK_FAILED;
      fail(LF_NO_ANSWER);
      return false;
    }
  }
  // Never two links in the making at once. A dial used to stay open for up to
  // 30 s while the gauge also offered itself to the phone. The Bluetooth
  // controller then gave a phone that joined meanwhile the connection number it
  // had promised to the adapter, and restarted the gauge when the adapter
  // answered (ASSERT_PARAM llc.c 135, Touch). So: listen for the
  // adapter with nothing dialled, and only once it is heard hold the phone off
  // for the moment the dial takes.
  if(!cancelDial()){state_=LINK_FAILED;return false;}
  closeLink();
  if(adapterConnected){state_=LINK_FAILED;return false;}
  rxHead = rxTail = 0;
  bootObdStage(10);
  const uint32_t listenFrom = millis();
  if (!hearAdapter(10000)) {
    Serial.println(F("ble: adapter not heard"));
    state_ = LINK_FAILED;
    fail(LF_NO_ANSWER);
    return false;
  }
  Serial.printf("ble: heard adapter %d dBm after %lu ms\n", signalNow.load(), (unsigned long)(millis() - listenFrom));
  bootObdStage(11);
  if(!phoneHold(true)||target!=adapterMac.load()){
    phoneHold(false);state_=LINK_FAILED;return false;
  }
  refreshBond(target);
  const bool known=bonded();
  bootObdStage(12);
  authResult=-1;sendHandle=0;receiveHandle=0;descriptorHandle=0;grantedInterval=0;
  carCongested=false;closing=false;
  searchResult = -1; openResult = -1; mtuNow = 23; dialMac = target; pendingOpen=true; dialing = true;
  esp_err_t rc = ESP_FAIL;
  // The stack refuses for a moment while it is busy with the phone.
  for (int attempt = 0; attempt < 5; attempt++) {
    if (attempt) vTaskDelay(pdMS_TO_TICKS(200));
    rc = esp_ble_gattc_open(esp_gatt_if_t(gattIf.load()), peer, BLE_ADDR_TYPE_PUBLIC, true);
    if (rc != ESP_ERR_INVALID_STATE) break;
  }
  if (rc != ESP_OK) { dialing = false; openResult = ESP_GATT_ERROR; }
  waitAnswer(openResult, 5000);
  const bool opened = openResult == ESP_GATT_OK && adapterConnected;
  if (!opened) {
    Serial.printf("ble: connect failed %d (submit %d)\n", openResult.load(), rc);
    cancelDial();
    state_ = LINK_FAILED;
    fail(LF_NO_ANSWER);
    return false;
  }
  // Keep new phones out through encryption, service discovery and ELM setup.
  // An already attached phone stays connected throughout.
  pendingOpen=false;
  bootObdStage(13);
  // A first pairing takes several seconds, and the UART only opens on a paired
  // link. Going on before it finished failed further down and was reported as
  // a wrong adapter (Touch). With keys saved it is quick, and a
  // missing completion event is not treated as a refusal.
  const uint32_t pairingFrom = millis();
  esp_ble_set_encryption(peer, ESP_BLE_SEC_ENCRYPT);
  const bool secured = waitStatus(authResult, known ? 4000 : 20000);
  const int auth = authResult.load();
  Serial.printf("ble: pairing %s auth=%d in %lu ms\n", known ? "known" : "new", auth, (unsigned long)(millis() - pairingFrom));
  if (!secured && (auth > 0 || !known || !adapterConnected)) {
    if (auth > 0) lastAuthReason_ = auth;
    noteTrouble(known ? "auth" : "pair", auth);
    closeLink();
    phoneHold(false);
    state_ = LINK_FAILED;
    fail(auth <= 0 && known ? LF_NO_ANSWER : LF_PAIRING);
    return false;
  }
  bootObdStage(14);
  const LinkFail uart = openGatt();
  if (uart != LF_NONE) {
    closeLink();
    phoneHold(false);
    state_ = LINK_FAILED;
    fail(uart);
    return false;
  }
  lastFail_ = LF_NONE;

  // Ask for the fastest interval the CX will grant. Advisory -- the peer may
  // refuse, and gapHandler() records what actually happened.
  esp_ble_conn_update_params_t fast = {};
  memcpy(fast.bda, peer, sizeof(peer));
  fast.min_int = 6; fast.max_int = 12; fast.latency = 0; fast.timeout = 400;   // 7.5-15 ms, 4 s supervision
  esp_ble_gap_update_conn_params(&fast);
  Serial.println(F("ble: conn params requested 6-12 (7.5-15 ms)"));

  state_ = LINK_READY;
  Serial.println(F("ble: CONNECTED"));
  return true;
}

// Straight to the Bluetooth stack, with a limit on every wait. The library's
// getService() starts the search before it starts waiting for the answer, and
// waits without a limit. After pairing, the answer is already cached and
// arrives first, so the gauge hung on "Connecting" (Touch).
LinkFail Link::openGatt() {
  const esp_gatt_if_t gatt = esp_gatt_if_t(gattIf.load());
  const uint16_t conn = connId;
  uint8_t peer[6];
  macBytes(dialMac, peer);
  esp_gattc_service_elem_t svc = {};
  esp_gattc_char_elem_t tx = {}, rx = {};
  esp_gattc_descr_elem_t cccd = {};
  bool found = false, answered = false;
  // The stack lists the services by itself once connected. Ask only if that
  // did not come.
  for (int attempt = 0; attempt < 4 && adapterConnected && !found; attempt++) {
    if (attempt) {
      vTaskDelay(pdMS_TO_TICKS(300));
      searchResult = -1;
      esp_bt_uuid_t only = uuid16(SVC_ID);
      if (esp_ble_gattc_search_service(gatt, conn, &only) != ESP_OK) continue;
    }
    if (!waitStatus(searchResult, attempt ? 6000 : 2500)) continue;
    esp_gattc_service_elem_t any = {};
    uint16_t n = 1;
    if (esp_ble_gattc_get_service(gatt, conn, nullptr, &any, &n, 0) == ESP_GATT_OK && n) answered = true;
    n = 1;
    esp_bt_uuid_t want = uuid16(SVC_ID);
    if (esp_ble_gattc_get_service(gatt, conn, &want, &svc, &n, 0) != ESP_GATT_OK || !n) continue;
    n = 1;
    if (esp_ble_gattc_get_char_by_uuid(gatt, conn, svc.start_handle, svc.end_handle, uuid16(TX_ID), &tx, &n) != ESP_GATT_OK || !n) continue;
    n = 1;
    if (esp_ble_gattc_get_char_by_uuid(gatt, conn, svc.start_handle, svc.end_handle, uuid16(RX_ID), &rx, &n) != ESP_GATT_OK || !n) continue;
    n = 1;
    if (esp_ble_gattc_get_descr_by_char_handle(gatt, conn, rx.char_handle, uuid16(0x2902), &cccd, &n) != ESP_GATT_OK || !n) continue;
    found = true;
  }
  if (!found) {
    noteTrouble(answered ? "uart" : "search", searchResult.load());
    // Only an adapter that is still here and did list its services is the wrong one.
    return answered && adapterConnected && !svc.start_handle ? LF_NO_SERVICE : LF_SETUP;
  }
  receiveHandle = rx.char_handle;
  descriptorHandle = cccd.handle;
  notifyResult = -1;
  if (esp_ble_gattc_register_for_notify(gatt, peer, receiveHandle) != ESP_OK ||
      !waitStatus(notifyResult, 3000)) {
    noteTrouble("notify", notifyResult.load());
    return LF_SETUP;
  }
  uint8_t enable[2] = {1, 0};
  for (int attempt = 0; attempt < 3 && adapterConnected; attempt++) {
    if (attempt) vTaskDelay(pdMS_TO_TICKS(500));
    descriptorResult = -1;
    if (esp_ble_gattc_write_char_descr(gatt, conn, descriptorHandle, sizeof(enable), enable,
                                       ESP_GATT_WRITE_TYPE_RSP, ESP_GATT_AUTH_REQ_NONE) == ESP_OK &&
        waitStatus(descriptorResult, 3000)) {
      sendHandle = tx.char_handle;
      return LF_NONE;
    }
  }
  noteTrouble("subscribe", descriptorResult.load());
  return LF_SETUP;
}

bool Link::isReady() const { return state_ == LINK_READY && adapterConnected.load(); }

void Link::disconnect() {
  closeLink();
  sendHandle=0;
  state_ = LINK_IDLE;
}

bool Link::write(const char *text) {
  const uint16_t handle = sendHandle.load();
  if (!handle || !adapterConnected) return false;
  const size_t len = strlen(text);
  // Every command is terminated by CR; the adapter answers with '>' when done.
  static char buf[256];   // several requests can share one message
  if (len + 2 > sizeof(buf)) return false;
  memcpy(buf, text, len);
  buf[len] = '\r';
  buf[len + 1] = '\0';
  // The phone and the CX share controller buffers. Give a transient queue
  // stall time to clear before counting a write as a missed adapter reply.
  const uint32_t start=millis();
  while(adapterConnected&&(carCongested||!esp_ble_get_cur_sendable_packets_num(connId))){
    if(millis()-start>=150)return false;
    vTaskDelay(pdMS_TO_TICKS(5));
  }
  if(!adapterConnected)return false;
  return esp_ble_gattc_write_char(esp_gatt_if_t(gattIf.load()), connId, handle, len + 1, (uint8_t *)buf,
                                  ESP_GATT_WRITE_TYPE_NO_RSP, ESP_GATT_AUTH_REQ_NONE) == ESP_OK;
}

void Link::drain() { rxTail = rxHead.load(); }

int Link::readToPrompt(char *out, size_t cap, uint32_t timeoutMs) {
  size_t n = 0;
  const uint32_t deadline = millis() + timeoutMs;
  const uint32_t droppedAtStart=rxDropped;
  bool overflow=false;
  while ((int32_t)(millis() - deadline) < 0) {
    while (rxTail != rxHead) {
      const uint8_t c = rxBuf[rxTail];
      rxTail = (rxTail + 1) % RX_CAP;
      if (c == '>') {                       // the adapter is done talking
        if (n < cap) out[n] = '\0';
        else out[cap - 1] = '\0';
        // A reply that lost bytes is unusable, but the stream is still framed
        // by '>', so the link itself is fine. The caller decides when a run of
        // failures means the adapter is really gone.
        if(overflow||rxDropped!=droppedAtStart)return -1;
        return (int)n;
      }
      if (n + 1 < cap) out[n++] = (char)c; else overflow=true;
    }
    noteServiced(micros());
    if(!adapterConnected)break;
    // Yield rather than spin: this task must not starve the BLE stack, which
    // shares core 0 with it.
    vTaskDelay(1);
  }
  if (n < cap) out[n] = '\0';
  // No disconnect here. Tearing the adapter link down on one late reply cost
  // a full reconnect (connect, encryption, ATZ, session) for a single missed
  // sample. The OBD task absorbs a late reply and only drops the link after
  // several failures in a row.
  return -1;
}

// ------------------------------------------------------------- Phase 0

void Link::noteServiced(uint32_t nowMicros) {
  if (lastServiceMicros_ != 0) {
    const uint32_t gap = nowMicros - lastServiceMicros_;
    if (gap > gapMax_) gapMax_ = gap;
    const uint32_t ms = gap / 1000;
    gapHist_[ms < GAP_BUCKETS - 1 ? ms : GAP_BUCKETS - 1]++;
    gapCount_++;
  }
  lastServiceMicros_ = nowMicros;
}

uint32_t Link::serviceGapP50Micros() const {
  if (gapCount_ == 0) return 0;
  const uint32_t half = gapCount_ / 2;
  uint32_t seen = 0;
  for (uint8_t i = 0; i < GAP_BUCKETS; i++) {
    seen += gapHist_[i];
    if (seen >= half) return (uint32_t)i * 1000;
  }
  return (uint32_t)(GAP_BUCKETS - 1) * 1000;
}

void Link::resetServiceStats() {
  gapMax_ = 0;
  gapCount_ = 0;
  lastServiceMicros_ = 0;
  for (uint8_t i = 0; i < GAP_BUCKETS; i++) gapHist_[i] = 0;
}
