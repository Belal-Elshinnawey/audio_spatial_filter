#pragma once
#include <cstdint>
#include <netinet/in.h>
#include "config.h"

class UdpIO
{
public:
    UdpIO(uint16_t ctrl_port, uint16_t chan_port,
          uint16_t beam_port, uint16_t raw_port);

    bool init();
    void poll();
    void close_all();

    bool has_client() const;
    void send_power(const float *power);
    void send_beam(const int16_t *samples);
    void send_raw(uint32_t burst_id, const uint8_t *raw);

    bool angle_changed();
    float steer_angle() const;

private:
    uint16_t ctrl_port_, chan_port_, beam_port_, raw_port_;
    int ctrl_fd_ = -1;
    int chan_fd_ = -1;
    int beam_fd_ = -1;
    int raw_fd_ = -1;

    bool has_client_ = false;
    sockaddr_in client_ = {};
    float steer_angle_ = 0.0f;
    bool angle_changed_ = false;
};
