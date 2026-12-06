#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace esphome {
namespace broan_erv_proxy {

// Receive buffer for one bus. Bytes are appended at the back and consumed from the front by moving a
// read index, so dropping a byte while hunting for a frame start costs nothing. The storage is
// allocated once (CAPACITY bytes) and only compacted when the read index has used up its free room.
// If it ever fills with bytes that never form a frame, the oldest byte is dropped.
class RxFifo {
 public:
  static constexpr size_t CAPACITY = 1024;   // a frame is at most 257 bytes

  RxFifo() { this->buf_.reserve(CAPACITY); }

  size_t size() const { return this->buf_.size() - this->head_; }
  bool empty() const { return this->size() == 0; }
  const uint8_t *data() const { return this->buf_.data() + this->head_; }
  uint8_t operator[](size_t i) const { return this->buf_[this->head_ + i]; }

  void push_back(uint8_t b) {
    if (this->buf_.size() == CAPACITY) {
      if (this->head_ == 0) this->head_ = 1;   // full of unparsed bytes: drop the oldest
      this->compact_();
    }
    this->buf_.push_back(b);
  }

  void drop_front(size_t n) {
    this->head_ += std::min(n, this->size());
    if (this->head_ == this->buf_.size()) this->clear();
  }

  void clear() {
    this->buf_.clear();
    this->head_ = 0;
  }

 protected:
  void compact_() {
    this->buf_.erase(this->buf_.begin(), this->buf_.begin() + this->head_);
    this->head_ = 0;
  }

  std::vector<uint8_t> buf_;
  size_t head_{0};
};

}  // namespace broan_erv_proxy
}  // namespace esphome
