#pragma once
#include <cstdint>
#include <functional>
#include "config.h"

class SpiReader
{
public:
    SpiReader(int core, int gpio_trigger, int gpio_cs,
              const char *spi_dev, uint32_t spi_speed);

    bool init();
    void run(RawRing *rings[], int n_rings, std::function<void()> per_iter);
    void cleanup();
    static void set_realtime_priority(int offset = 0);
    static void set_cpu_affinity(int core);

private:
    int spi_init();

    static int gpio_export_out(int gpio, int initial_value);
    static int gpio_export_irq(int gpio, const char *edge);
    static void gpio_write(int gpio_fd, int val);
    static void gpio_unexport(int gpio);

    int core_;
    int gpio_trigger_;
    int gpio_cs_;
    const char *spi_dev_;
    uint32_t spi_speed_;

    int trigger_fd_ = -1;
    int cs_fd_ = -1;
    int spi_fd_ = -1;
    uint32_t burst_id_ = 0;
    uint8_t rx_buf_[BURST_BYTES] = {};
};
