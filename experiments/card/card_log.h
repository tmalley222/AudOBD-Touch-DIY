#pragma once
#include "suite_format.h"

// One writer per drive. Host tests exercise the exact same framing, buffering,
// short-write handling and final block as the SD card task.
template<class Output>
class CardLog {
 public:
  explicit CardLog(Output &file) : file_(file) {}

  bool start(uint32_t catalogue, const uint8_t id[16], uint32_t number, const char *version) {
    if (active_ || file_.size() != 0) return false;
    uint8_t header[64];
    suite::header(header,catalogue,id,number,version);
    used_ = part_ = 0;
    active_ = write(header,sizeof(header)) && sync();
    return active_;
  }

  bool append(const suite::Frame &frame) {
    if (!active_ || !frame.n || frame.n > sizeof(frame.data)) return false;
    if (used_ + frame.n > sizeof(body_) && !flush()) return false;
    memcpy(body_+used_,frame.data,frame.n);
    used_ += frame.n;
    return true;
  }

  bool flush() {
    if (!active_) return false;
    if (!used_) return true;
    active_ = block(body_,used_,false);
    used_ = 0;
    return active_;
  }

  bool finish(uint32_t dropped) {
    if (!flush()) return false;
    active_ = false;
    uint8_t missed[4];
    suite::u32(missed,dropped);
    return block(missed,sizeof(missed),true);
  }
 private:
  bool write(const uint8_t *bytes,size_t size) {
    return file_.write(bytes,size) == size && !file_.getWriteError();
  }
  bool sync() {
    file_.flush();
    return !file_.getWriteError();
  }
  bool block(const uint8_t *bytes,size_t n,bool end) {
    uint8_t h[16];
    suite::block(h,part_++,bytes,n,end);
    return write(h,sizeof(h)) && write(bytes,n) && sync();
  }
  Output &file_;
  uint8_t body_[2048];
  uint32_t part_ = 0;
  size_t used_ = 0;
  bool active_ = false;
};
