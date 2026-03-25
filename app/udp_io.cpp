// Warning, this UDP streamer is generated with AI, I did not check it.
// its only for debugging.

#include "udp_io.h"
#include <cstdio>
#include <cstring>
#include <iostream>
#include <fcntl.h>
#include <unistd.h>
#include <sys/socket.h>
#include <arpa/inet.h>
UdpIO::UdpIO(uint16_t ctrl_port, uint16_t chan_port,
             uint16_t beam_port, uint16_t raw_port)
    : ctrl_port_(ctrl_port), chan_port_(chan_port), beam_port_(beam_port), raw_port_(raw_port) {}

bool UdpIO::init()
{
    ctrl_fd_ = socket(AF_INET, SOCK_DGRAM, 0);
    if (ctrl_fd_ < 0)
    {
        perror("ctrl socket");
        return false;
    }
    int reuse = 1;
    setsockopt(ctrl_fd_, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(ctrl_port_);
    if (bind(ctrl_fd_, (sockaddr *)&addr, sizeof(addr)) < 0)
    {
        perror("ctrl bind");
        return false;
    }
    int flags = fcntl(ctrl_fd_, F_GETFL, 0);
    fcntl(ctrl_fd_, F_SETFL, flags | O_NONBLOCK);

    int sndbuf = 2 * 1024 * 1024;
    chan_fd_ = socket(AF_INET, SOCK_DGRAM, 0);
    beam_fd_ = socket(AF_INET, SOCK_DGRAM, 0);
    raw_fd_ = socket(AF_INET, SOCK_DGRAM, 0);
    if (chan_fd_ < 0 || beam_fd_ < 0 || raw_fd_ < 0)
    {
        perror("send socket");
        return false;
    }
    setsockopt(chan_fd_, SOL_SOCKET, SO_SNDBUF, &sndbuf, sizeof(sndbuf));
    setsockopt(beam_fd_, SOL_SOCKET, SO_SNDBUF, &sndbuf, sizeof(sndbuf));
    setsockopt(raw_fd_, SOL_SOCKET, SO_SNDBUF, &sndbuf, sizeof(sndbuf));

    std::cout << "ctrl     : " << ctrl_port_ << "\n"
              << "ch power : " << chan_port_ << "  (8 × float32)\n"
              << "beam sum : " << beam_port_ << "  (128 × int16)\n"
              << "raw 8-ch : " << raw_port_ << "  (fragments)\n"
              << "Send \"SUBSCRIBE [angle]\" to start.\n";
    return true;
}

void UdpIO::poll()
{
    char buf[64];
    sockaddr_in sender{};
    socklen_t slen = sizeof(sender);
    ssize_t n = recvfrom(ctrl_fd_, buf, sizeof(buf) - 1, 0,
                         (sockaddr *)&sender, &slen);
    if (n <= 0)
        return;
    buf[n] = '\0';

    if (strncmp(buf, "SUBSCRIBE", 9) == 0)
    {
        float angle = (n > 10) ? strtof(buf + 10, nullptr) : 0.0f;
        client_ = sender;
        client_.sin_port = 0;
        has_client_ = true;
        steer_angle_ = angle;
        angle_changed_ = true;
        std::cout << "Client: " << inet_ntoa(sender.sin_addr)
                  << "  angle: " << angle << "°\n";
    }
    else if (strncmp(buf, "STEER", 5) == 0 && n > 6)
    {
        steer_angle_ = strtof(buf + 6, nullptr);
        angle_changed_ = true;
    }
    else if (strncmp(buf, "UNSUBSCRIBE", 11) == 0)
    {
        has_client_ = false;
        std::cout << "Client unsubscribed.\n";
    }
}

bool UdpIO::has_client() const { return has_client_; }

float UdpIO::steer_angle() const { return steer_angle_; }

bool UdpIO::angle_changed()
{
    bool v = angle_changed_;
    angle_changed_ = false;
    return v;
}

void UdpIO::send_power(const float *power)
{
    if (!has_client_)
        return;
    sockaddr_in dst = client_;
    dst.sin_port = htons(chan_port_);
    sendto(chan_fd_, power, POWER_BYTES, 0, (sockaddr *)&dst, sizeof(dst));
}

void UdpIO::send_beam(const int16_t *samples)
{
    if (!has_client_)
        return;
    sockaddr_in dst = client_;
    dst.sin_port = htons(beam_port_);
    sendto(beam_fd_, samples, BEAM_BYTES, 0, (sockaddr *)&dst, sizeof(dst));
}

void UdpIO::send_raw(uint32_t burst_id, const uint8_t *raw)
{
    if (!has_client_)
        return;
    FragPacket fp{};
    fp.burst_id = burst_id;
    fp.frag_total = FRAG_COUNT;
    fp.channel_mask = 0xFF;
    sockaddr_in dst = client_;
    dst.sin_port = htons(raw_port_);
    for (int i = 0; i < FRAG_COUNT; i++)
    {
        fp.frag_index = static_cast<uint8_t>(i);
        memcpy(fp.payload, raw + i * FRAG_PAYLOAD, FRAG_PAYLOAD);
        sendto(raw_fd_, &fp, sizeof(fp), 0, (sockaddr *)&dst, sizeof(dst));
    }
}

void UdpIO::close_all()
{
    if (ctrl_fd_ >= 0)
        close(ctrl_fd_);
    if (chan_fd_ >= 0)
        close(chan_fd_);
    if (beam_fd_ >= 0)
        close(beam_fd_);
    if (raw_fd_ >= 0)
        close(raw_fd_);
}
