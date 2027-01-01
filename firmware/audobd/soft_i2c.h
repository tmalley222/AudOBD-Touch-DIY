#pragma once
#include <Arduino.h>
#include <stddef.h>

// Open-drain third bus. Each high phase has a bounded clock-stretch wait.
// No interrupt masking: the adapter and phone remain serviced on core 0.
class SoftI2C {
 public:
 void begin(uint8_t sda,uint8_t scl) {
  data_=sda;clock_=scl;
  pinMode(data_,OUTPUT_OPEN_DRAIN);pinMode(clock_,OUTPUT_OPEN_DRAIN);
  // Arduino-ESP32 3 ignores digitalWrite before a pin is configured as GPIO.
  digitalWrite(data_,HIGH);digitalWrite(clock_,HIGH);delayMicroseconds(5);
  // The OLED stays powered during an ESP reset. Finish an interrupted byte
  // before probing it, then issue STOP so the first address starts cleanly.
  for(uint8_t pulse=0;pulse<9&&digitalRead(data_)==LOW;pulse++){
   digitalWrite(clock_,LOW);delayMicroseconds(2);
   if(!raiseClock())break;
  }
  digitalWrite(clock_,LOW);digitalWrite(data_,LOW);delayMicroseconds(2);
  raiseClock();digitalWrite(data_,HIGH);delayMicroseconds(2);
 }
 void beginTransmission(uint8_t address) {
  error_=0;
  digitalWrite(data_,HIGH);
  if(!raiseClock()||digitalRead(data_)==LOW){error_=4;return;}
  digitalWrite(data_,LOW);delayMicroseconds(2);digitalWrite(clock_,LOW);
  write(uint8_t(address<<1));
 }
 void write(uint8_t byte) {
  if(error_)return;
  for(uint8_t bit=0;bit<8;bit++){
   digitalWrite(data_,byte&0x80?HIGH:LOW);delayMicroseconds(2);
   if(!raiseClock()){error_=4;return;}
   digitalWrite(clock_,LOW);byte<<=1;
  }
  digitalWrite(data_,HIGH);delayMicroseconds(2);
  if(!raiseClock()){error_=4;return;}
  if(digitalRead(data_)!=LOW)error_=2;
  digitalWrite(clock_,LOW);
 }
 void write(const uint8_t *data,size_t count){for(size_t i=0;i<count&&!error_;i++)write(data[i]);}
 uint8_t endTransmission() {
  digitalWrite(clock_,LOW);digitalWrite(data_,LOW);delayMicroseconds(2);
  if(!raiseClock())error_=4;
  digitalWrite(data_,HIGH);delayMicroseconds(2);
  return error_;
 }
 private:
 bool raiseClock(){
  digitalWrite(clock_,HIGH);const uint32_t began=micros();
  while(digitalRead(clock_)==LOW)if(uint32_t(micros()-began)>=250)return false;
  delayMicroseconds(2);return true;
 }
 uint8_t data_=18,clock_=19,error_=0;
};
