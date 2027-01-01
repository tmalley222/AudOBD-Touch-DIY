// The BLE link to the OBDLink CX.
//
// Runs entirely on the OBD task (core 0). Nothing here may ever be called from
// the render loop.
//
// Hard-won facts this file must not relearn, all measured on this hardware:
//
//   * Bluedroid, NEVER NimBLE. NimBLE-Arduino 2.3.7's init() returns false on
//     ESP32 core 3.3.11 and the stack never comes up, which presents exactly
//     like a wrong scan filter or a dead antenna. Always check the return of
//     init() AND of scan->start(); both fail silently otherwise.
//   * The CX is BLE-only: service FFF0, write FFF2, notify FFF1, MTU 247.
//   * Do not filter a scan on the advertised service UUID alone -- most
//     devices, the CX included, only expose service UUIDs after connecting.
//     Match service OR name.
//   * Bonding is only open for the first 5 minutes after the adapter powers
//     up. Miss that window and the dongle must be unplugged and replugged.
#pragma once

#include <Arduino.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <atomic>

// An unconfigured gauge waits for adapter selection on the phone.

enum LinkState : uint8_t {
  LINK_IDLE = 0,
  LINK_SCANNING,
  LINK_CONNECTING,
  LINK_READY,
  LINK_FAILED,
};

// Why the last attempt to reach the adapter failed, for the phone. "No
// answer" is what a CX already connected to another device looks like: it
// stops advertising and a direct dial simply times out.
enum LinkFail : uint8_t {
  LF_NONE = 0,
  LF_NO_ANSWER,      // dial timed out or was refused at the radio
  LF_PAIRING,        // connected, then encryption/bonding failed
  LF_NO_SERVICE,     // connected and listed its services, but no FFF0 UART
  LF_SETUP,          // connected, but opening the UART or the ELM setup failed
  LF_REFUSED,        // a known wrong device (the OBDeleven dongle)
};

// One device a scan heard.
struct AdapterSeen {
  char address[18];
  char name[24];
  int8_t rssi;
  bool obd;          // advertises the FFF0 UART or has an OBD-like name
};

// "02:00:00:00:00:ab" <-> 48 bits, most significant byte first as printed.
inline bool adapterParse(const char *text, uint64_t &mac) {
  if (!text || strlen(text) != 17) return false;
  uint64_t m = 0;
  for (int i = 0; i < 17; i++) {
    const char c = text[i];
    if (i % 3 == 2) { if (c != ':') return false; continue; }
    const int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 :
                  c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    if (v < 0) return false;
    m = (m << 4) | (uint64_t)v;
  }
  mac = m;
  return m != 0;
}

inline void adapterFormat(uint64_t mac, char out[18]) {
  uint8_t b[6];
  for (int i = 0; i < 6; i++) b[i] = (uint8_t)(mac >> (8 * (5 - i)));
  snprintf(out, 18, "%02x:%02x:%02x:%02x:%02x:%02x", b[0], b[1], b[2], b[3], b[4], b[5]);
}

class Link {
 public:
  // Load the chosen adapter from NVS. Before begin().
  void loadAdapter();
  uint64_t adapter() const;
  // Persist a new adapter. The caller reconnects.
  bool setAdapter(uint64_t mac);
  // True when this gauge holds bonding keys for the adapter.
  bool bonded() const;
  // Drop this gauge's bond for the adapter, so the next dial pairs afresh.
  // The CX only accepts a NEW bond for about 5 minutes after it powers up.
  void forgetBond();
  LinkFail lastFail() const { return lastFail_; }
  int lastAuthReason() const { return lastAuthReason_; }
  uint32_t failures() const { return failures_; }
  uint32_t lastFailAt() const { return lastFailAt_; }
  void noteSetupFailed();
  // Blocking active scan. Adapters (and the chosen address) only.
  uint8_t scan(uint32_t seconds, AdapterSeen *out, uint8_t max);

  bool begin();
  bool connect();
  void disconnect();
  bool isReady() const;
  LinkState state() const { return state_; }

  // Write a command. The CX takes write-without-response.
  bool write(const char *text);

  // Read until the '>' prompt or the timeout. Reading to the prompt rather
  // than sleeping a fixed time is worth 35 ms against 280 ms per command.
  // Returns the number of bytes placed in `out`, or -1 on timeout.
  int readToPrompt(char *out, size_t cap, uint32_t timeoutMs);

  void drain();

  // ---------------------------------------------------------- PHASE 0
  //
  // The firmware has REQUESTED 7.5-15 ms since about companion-20 and logs
  // only the request's own return code. What the CX actually GRANTED has never
  // been read back by anything -- verified absent from the repo, the companion
  // logs and 329 Codex sessions. The core logs it at info level, but log_i is
  // compiled out at CORE_DEBUG_LEVEL=0, so a custom GAP handler is the route.
  //
  // This is the one number that decides how good the whole design can be:
  //   15 ms -> ~22 req/s -> ~132 values/s
  //   30 ms -> ~15 req/s -> ~90 values/s
  //   50 ms -> ~12.5 req/s -> ~75 values/s
  //
  // Temper it: Windows accepted a ThroughputOptimized request with status
  // Success and the interval still stayed at 15.00 ms. The CX may refuse
  // anything below 15 ms, in which case 15 ms is the floor for every host.
  static float grantedIntervalMs();
  static uint16_t grantedIntervalRaw();   // units of 1.25 ms, 0 = never seen
  static uint8_t lastConnParamStatus();
  static uint16_t negotiatedMtu();
  static uint32_t drops();
  static uint16_t dropReason();
  // Weaker than this, a dial fails after half a minute in which no phone can join:
  // the car is outside and the gauge is not in it. In the car it is above -80.
  static constexpr int FAINT = -93;
  // How strongly the adapter was last heard, in dBm; 0 = not heard.
  static int signal();
  static void pollSignal();               // asks for a fresh value while connected

  // Service-call spacing under load. If this tracks an 18.3 ms panel push
  // rather than the connection interval, the old gauge's ~20 ms quantisation
  // was the display and no amount of connection-parameter work would move it.
  // With the link on its own task it should no longer track rendering at all,
  // and this is how we prove it.
  void noteServiced(uint32_t nowMicros);
  uint32_t serviceGapP50Micros() const;
  uint32_t serviceGapMaxMicros() const { return gapMax_; }
  uint32_t serviceCount() const { return gapCount_; }
  void resetServiceStats();

 private:
  LinkFail openGatt();
  void noteTrouble(const char *step, int code);
  void fail(LinkFail why);
  std::atomic<LinkFail> lastFail_{LF_NONE};
  std::atomic<int> lastAuthReason_{0};
  std::atomic<uint32_t> failures_{0}, lastFailAt_{0};
  std::atomic<LinkState> state_{LINK_IDLE};

  uint32_t lastServiceMicros_ = 0;
  uint32_t gapMax_ = 0;
  uint32_t gapCount_ = 0;
  // A coarse histogram is enough to see a 15 ms grid against a 20 ms one, and
  // costs 64 words instead of keeping every sample.
  static const uint8_t GAP_BUCKETS = 64;
  uint32_t gapHist_[GAP_BUCKETS] = {0};   // 1 ms per bucket, last is overflow
};

extern Link carLink;
