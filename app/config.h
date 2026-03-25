#pragma once
#include <cstdint>
#include <cstring>
#include <atomic>

// constants
constexpr int CHANNELS = 8;
constexpr int SAMPLES = 128;
constexpr int BITS = 16;
constexpr int WORD_BYTES = (CHANNELS * BITS) / 8;
constexpr int BURST_BYTES = SAMPLES * WORD_BYTES;
constexpr int SAMPLE_RATE = 43403;
constexpr int BEAM_BYTES = SAMPLES * sizeof(int16_t);
constexpr int POWER_BYTES = CHANNELS * sizeof(float);
constexpr int FRAG_PAYLOAD = 1024;
constexpr int FRAG_COUNT = BURST_BYTES / FRAG_PAYLOAD;

// Lock-free SPSC ring buffer
constexpr int RING_SLOTS = 8;

struct alignas(64) RawRing
{
    struct Slot
    {
        uint8_t data[BURST_BYTES];
        uint32_t id;
    };
    Slot slots[RING_SLOTS];
    alignas(64) std::atomic<uint32_t> head{0};
    alignas(64) std::atomic<uint32_t> tail{0};

    bool push(const uint8_t *buf, uint32_t id)
    {
        uint32_t h = head.load(std::memory_order_relaxed);
        if (h - tail.load(std::memory_order_acquire) >= RING_SLOTS)
            return false;
        auto &s = slots[h % RING_SLOTS];
        memcpy(s.data, buf, BURST_BYTES);
        s.id = id;
        head.store(h + 1, std::memory_order_release);
        return true;
    }

    bool pop(uint8_t *buf, uint32_t &id)
    {
        uint32_t t = tail.load(std::memory_order_relaxed);
        if (t == head.load(std::memory_order_acquire))
            return false;
        auto &s = slots[t % RING_SLOTS];
        memcpy(buf, s.data, BURST_BYTES);
        id = s.id;
        tail.store(t + 1, std::memory_order_release);
        return true;
    }
};

// Fragment packet for udp debug. MTU is 1500, have to fragment
#pragma pack(push, 1)
struct FragPacket
{
    uint32_t burst_id;
    uint8_t frag_index;
    uint8_t frag_total;
    uint8_t channel_mask;
    uint8_t reserved;
    uint8_t payload[FRAG_PAYLOAD];
};
#pragma pack(pop)
