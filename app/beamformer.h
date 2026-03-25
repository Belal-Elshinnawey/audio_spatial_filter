#pragma once
#include <cstdint>
#include <atomic>
#include <thread>
#include "config.h"
#include "udp_io.h"

constexpr int BEAM_POWER = 1;
constexpr float BEAM_GAIN = 1.0f;
constexpr float SPEED_OF_SOUND = 343.0f;
constexpr float MIC_RADIUS = 0.04f;
constexpr int MAX_DELAY_SAMPLES = 8;
constexpr float SUB_SCALE = 2.0f;

constexpr float GATE_RATIO_FULL = 1.5f;
constexpr float GATE_RATIO_MIN = 0.3f;
constexpr float GATE_MIN_GAIN = 0.05f;
constexpr float GATE_SMOOTH = 0.9f;

class Beamformer
{
public:
    void set_angle(float angle_deg);
    void process(const uint8_t *raw, int16_t *sum_out,
                 float *power_out, float *p_beam_out);

private:
    static constexpr int BUF_SIZE = MAX_DELAY_SAMPLES + SAMPLES;

    int delay_samples_[CHANNELS] = {};
    float front_weights_[CHANNELS] = {};
    float back_weights_[CHANNELS] = {};
    bool is_front_[CHANNELS] = {};
    int n_front_ = 0, n_back_ = 0;
    int16_t buf_[CHANNELS][BUF_SIZE] = {};
    int write_pos_ = 0;
};

class BeamProcessor
{
public:
    BeamProcessor(int core_beam, int core_omni,
                  RawRing &beam_ring, RawRing &omni_ring,
                  UdpIO &udp);

    void start();
    void stop();
    void set_steer(float angle);

private:
    void beam_task();
    void omni_task();

    int core_beam_;
    int core_omni_;
    RawRing &beam_ring_;
    RawRing &omni_ring_;
    UdpIO &udp_;

    std::atomic<bool> running_{true};
    std::atomic<float> steer_angle_{0.0f};
    std::atomic<bool> steer_changed_{false};
    std::atomic<float> p_omni_{0.0f};

    std::thread beam_thread_;
    std::thread omni_thread_;
};