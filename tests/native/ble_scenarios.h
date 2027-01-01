int main(){
 // A constructor STOP, a failed START automatically retried by Arduino,
 // and a delayed STOP acknowledgement across millis() wrap.
 offer();phoneOfferStopped(true);phoneOffered(false);
 assert(offerState==STARTING);
 unsigned steps=0;
 tick=[&]{
   offer();assert(adv.starts==1);
   if(++steps==3)phoneOffered(true);
   if(steps==10){assert(adv.stops==1);phoneOfferStopped(true);}
 };
 assert(phoneHold(true)&&steps>10&&offerState==OFF);
 offer();assert(adv.starts==1);
 phoneHold(false);offer();assert(adv.starts==2);
 // A lost stop event blocks this attempt. Recovery also needs a real stop.
 phoneOffered(true);tick=nullptr;
 assert(!phoneHold(true)&&offerState==STOPPING);
 phoneHold(false);offer();assert(adv.stops==3);
 phoneOfferStopped(true);offer();assert(adv.starts==3);
 phoneOffered(true);
 // A phone that raced the stop must have finished pairing first.
 steps=0;
 tick=[&]{
   if(++steps==1){connected=true;offerState=OFF;joinedAt=millis();phoneOfferStopped(true);}
   if(steps==12)encrypted=true;
 };
 assert(phoneHold(true)&&encrypted&&millis()-joinedAt.load()>=500);
 const int stops=adv.stops;
 phoneHold(false);offer();tick=nullptr;
 assert(phoneHold(true)&&connected&&adv.stops==stops);
 encrypted=false;assert(!phoneHold(true));connected=false;

 esp_ble_gattc_cb_param_t p={};
 gattIf=1;dialMac=9;pendingOpen=true;dialing=true;
 macBytes(9,p.open.remote_bda);p.open.conn_id=2;
 macBytes(9,p.cancel_open.remote_bda);
 macBytes(9,p.close.remote_bda);p.close.conn_id=2;
 // Missing cancel callback. A late OPEN must be closed before advertising.
 assert(!cancelDial()&&cancels==1&&offerHeld&&dialing);
 gattHandler(ESP_GATTC_OPEN_EVT,1,&p);
 gattHandler(ESP_GATTC_CANCEL_OPEN_EVT,1,&p);
 assert(adapterConnected&&mtuRequests==1&&openResult==ESP_GATT_OK);
 tick=[&]{assert(offerHeld&&closes==1);gattHandler(ESP_GATTC_CLOSE_EVT,1,&p);};
 assert(cancelDial()&&!offerHeld&&!adapterConnected&&!lostLinks&&!pendingOpen);
 assert(phoneHold(true));
 dialing=true;pendingOpen=true;openResult=-1;closing=false;
 tick=[&]{gattHandler(ESP_GATTC_CANCEL_OPEN_EVT,1,&p);};
 assert(cancelDial()&&!offerHeld&&!dialing&&openResult==ESP_GATT_CANCEL);
 gattHandler(ESP_GATTC_OPEN_EVT,1,&p);assert(!adapterConnected);

 // A working adapter survives a phone disconnect, a stale connection ID,
 // and a phone congestion report. Only the actual adapter counts as a loss.
 dialing=true;openResult=-1;gattHandler(ESP_GATTC_OPEN_EVT,1,&p);sendHandle=10;
 p.disconnect.conn_id=2;macBytes(8,p.disconnect.remote_bda);
 gattHandler(ESP_GATTC_DISCONNECT_EVT,ESP_GATT_IF_NONE,&p);
 p.disconnect.conn_id=3;macBytes(9,p.disconnect.remote_bda);
 gattHandler(ESP_GATTC_DISCONNECT_EVT,1,&p);
 p.congest.conn_id=3;p.congest.congested=true;gattHandler(ESP_GATTC_CONGEST_EVT,1,&p);
 assert(adapterConnected&&sendHandle==10&&!lostLinks&&!carCongested);
 p.congest.conn_id=2;gattHandler(ESP_GATTC_CONGEST_EVT,1,&p);assert(carCongested);
 // A notification crossing the end of the ring is still a complete reply.
 receiveHandle=11;rxTail=rxHead=RX_CAP-1;
 p.notify.conn_id=3;p.notify.handle=11;p.notify.value=(const uint8_t*)"OK>";p.notify.value_len=3;
 gattHandler(ESP_GATTC_NOTIFY_EVT,1,&p);assert(rxHead==RX_CAP-1);
 p.notify.conn_id=2;gattHandler(ESP_GATTC_NOTIFY_EVT,1,&p);
 assert(rxHead==2&&rxBuf[RX_CAP-1]=='O'&&rxBuf[0]=='K'&&rxBuf[1]=='>'&&!rxDropped);
 rxTail=4;gattHandler(ESP_GATTC_NOTIFY_EVT,1,&p);assert(rxDropped==1&&rxHead==3);
 p.disconnect.reason=8;p.disconnect.conn_id=2;
 gattHandler(ESP_GATTC_DISCONNECT_EVT,ESP_GATT_IF_NONE,&p);
 gattHandler(ESP_GATTC_CLOSE_EVT,1,&p);
 assert(!adapterConnected&&sendHandle==0&&lostLinks==1&&lastReason==8);
 // The old connection must be released even if the close event never
 // comes. Only the old adapter may be addressed, including after selection.
 connected=true;encrypted=true;adapterMac=8;adapterConnected=true;
 closing=false;sendHandle=10;
 assert(physicalCloses==0);
 tick=[&]{if(physicalCloses)gattHandler(ESP_GATTC_DISCONNECT_EVT,1,&p);};
 closeLink();
 assert(physicalCloses==1&&!adapterConnected&&!sendHandle&&connected&&encrypted&&lostLinks==1);
 // If neither callback arrives there is no permission to overlap a new dial.
 tick=nullptr;adapterConnected=true;closing=false;sendHandle=10;
 closeLink();assert(adapterConnected&&physicalCloses==2);
 gattHandler(ESP_GATTC_DISCONNECT_EVT,1,&p);
 assert(!adapterConnected&&!sendHandle&&lostLinks==1);
 puts("dual BLE: PASS");
}
