#pragma once
constexpr int ESP_RST_POWERON=1;
inline int fakeReason=ESP_RST_POWERON;
inline int esp_reset_reason(){return fakeReason;}
