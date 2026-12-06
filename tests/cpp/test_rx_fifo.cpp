// RxFifo: the receive buffer both buses parse frames from.
#include "harness.h"
using namespace sim;
using esphome::broan_erv_proxy::RxFifo;

int main() {
  section("Receive buffer");
  {
    RxFifo f;
    for (uint8_t b : {1, 2, 3, 4, 5}) f.push_back(b);
    CHECK(f.size() == 5 && f[0] == 1 && f.data()[4] == 5, "bytes come out in order");
    f.drop_front(2);
    CHECK(f.size() == 3 && f[0] == 3 && f.data()[0] == 3, "dropping from the front moves the read position");
    f.drop_front(10);
    CHECK(f.empty(), "dropping more than is there empties it");
    for (size_t i = 0; i < RxFifo::CAPACITY; i++) f.push_back((uint8_t) i);
    f.drop_front(RxFifo::CAPACITY - 3);
    f.push_back(0xAA);
    CHECK(f.size() == 4 && f[3] == 0xAA && f[0] == (uint8_t) (RxFifo::CAPACITY - 3), "full storage is compacted, nothing lost");
    for (size_t i = 0; i < RxFifo::CAPACITY + 10; i++) f.push_back(0x55);
    CHECK(f.size() == RxFifo::CAPACITY, "never grows past its capacity (oldest bytes dropped)");
  }
  return finish("RxFifo");
}
