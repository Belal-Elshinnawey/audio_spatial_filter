#include "beamformer.h"
#include "spi_reader.h"
#include <cmath>
#include <cstring>
#include <iostream>
#include <unistd.h>
#include <sched.h>

// this does not run often, so left unoptimized
void Beamformer::set_angle(float angle_deg)
{
    float theta = angle_deg * (float)M_PI / 180.0f;

    // Compute delays
    for (int i = 0; i < CHANNELS; i++)
    {
        float mic_angle = i * 2.0f * (float)M_PI / CHANNELS;
        float mx = MIC_RADIUS * cosf(mic_angle);
        float my = MIC_RADIUS * sinf(mic_angle);
        float delay_sec = -(mx * cosf(theta) + my * sinf(theta)) / SPEED_OF_SOUND;
        int d = static_cast<int>(roundf(delay_sec * SAMPLE_RATE)) + MAX_DELAY_SAMPLES;
        if (d < 0)
        {
            d = 0;
        }
        if (d > MAX_DELAY_SAMPLES)
        {
            d = MAX_DELAY_SAMPLES;
        }
        delay_samples_[i] = d;
    }

    // Split front & back, use back to cancel out interference
    n_front_ = 0;
    n_back_ = 0;
    for (int i = 0; i < CHANNELS; i++)
    {
        float mic_angle = i * 2.0f * ((float)M_PI / CHANNELS);
        float diff = mic_angle - theta;
        diff = fmodf(diff + 3.0f * (float)M_PI, 2.0f * (float)M_PI) - (float)M_PI;
        if (fabsf(diff) <= ((float)M_PI / 2.0f))
        {
            is_front_[i] = true;
            n_front_++;
        }
        else
        {
            is_front_[i] = false;
            n_back_++;
        }
    }

    float max_w = 0.0f;
    for (int i = 0; i < CHANNELS; i++)
    {
        front_weights_[i] = 0.0f;
        back_weights_[i] = 0.0f;

        if (is_front_[i])
        {
            float mic_angle = i * 2.0f * (float)M_PI / CHANNELS;
            float diff = mic_angle - theta;
            diff = fmodf(diff + 3.0f * (float)M_PI, 2.0f * (float)M_PI) - (float)M_PI;
            float c = (1.0f + cosf(diff)) / 2.0f;
            float w = c;
            for (int p = 1; p < BEAM_POWER; p++)
                w *= c;
            front_weights_[i] = w;
            if (w > max_w)
                max_w = w;
        }
        else
        {
            back_weights_[i] = 1.0f;
        }
    }

    // Scale front
    if (max_w > 0.0f)
    {
        float scale = BEAM_GAIN / max_w;
        for (int i = 0; i < CHANNELS; i++)
            front_weights_[i] *= scale;
    }

    // Normalize back
    if (n_back_ > 0)
    {
        float inv = 1.0f / n_back_;
        for (int i = 0; i < CHANNELS; i++)
            back_weights_[i] *= inv;
    }
    // print out weights for debugging
    std::cout << "Beam: " << angle_deg << " front(" << n_front_ << ")=[";
    for (int i = 0; i < CHANNELS; i++)
        if (is_front_[i])
            std::cout << "m" << i << ":" << front_weights_[i] << " ";
    std::cout << "]  back(" << n_back_ << ")=[";
    for (int i = 0; i < CHANNELS; i++)
        if (!is_front_[i])
            std::cout << "m" << i << ":" << back_weights_[i] << " ";
    std::cout << "]  sub=" << SUB_SCALE << "\n";
}

void Beamformer::process(const uint8_t *raw, int16_t *sum_out,
                         float *power_out, float *p_beam_out)
{
    const int16_t *in = reinterpret_cast<const int16_t *>(raw); // we are reading only the uppder 16 bits out of 24
    float pwr_acc[CHANNELS] = {};
    float beam_acc = 0.0f;
    float aligned[CHANNELS];
    float back_sum = 0.0f;
    float front_sum = 0.0f;
    float w = 0.0f;
    float v = 0.0f;
    for (int s = 0; s < SAMPLES; s++)
    {
        back_sum = 0.0f;
        front_sum = 0.0f;
        for (int ch = 0; ch < CHANNELS; ch++)
        {
            buf_[ch][(write_pos_ + s) % BUF_SIZE] = in[s * CHANNELS + ch];
            int rp = (write_pos_ + s - delay_samples_[ch] + BUF_SIZE) % BUF_SIZE;
            aligned[ch] = static_cast<float>(buf_[ch][rp]);
            if (!is_front_[ch])
            {
                w = back_weights_[ch] * aligned[ch];
                back_sum += w;
                pwr_acc[ch] += w * w;
            }
            else
            {
                w = front_weights_[ch] * aligned[ch];
                front_sum += w;
                pwr_acc[ch] += w * w;
            }
        }

        v = front_sum - SUB_SCALE * back_sum;
        if (v > 32767.0f)
        {
            v = 32767.0f;
        }
        if (v < -32768.0f)
        {
            v = -32768.0f;
        }

        sum_out[s] = static_cast<int16_t>(v);
        beam_acc += v * v;
    }

    write_pos_ = (write_pos_ + SAMPLES) % BUF_SIZE;

    float inv = 1.0f / SAMPLES;
    for (int ch = 0; ch < CHANNELS; ch++)
    {
        power_out[ch] = sqrtf(pwr_acc[ch] * inv);
    }
    *p_beam_out = sqrtf(beam_acc * inv);
}

BeamProcessor::BeamProcessor(int core_beam, int core_omni,
                             RawRing &beam_ring, RawRing &omni_ring,
                             UdpIO &udp)
    : core_beam_(core_beam), core_omni_(core_omni), beam_ring_(beam_ring), omni_ring_(omni_ring), udp_(udp) {}

void BeamProcessor::start()
{
    beam_thread_ = std::thread(&BeamProcessor::beam_task, this);
    omni_thread_ = std::thread(&BeamProcessor::omni_task, this);
}

void BeamProcessor::stop()
{
    running_.store(false, std::memory_order_relaxed);
    if (beam_thread_.joinable())
    {
        beam_thread_.join();
    }
    if (omni_thread_.joinable())
    {
        omni_thread_.join();
    }
}

void BeamProcessor::set_steer(float angle)
{
    steer_angle_.store(angle, std::memory_order_relaxed);
    steer_changed_.store(true, std::memory_order_release);
}

void BeamProcessor::omni_task()
{
    SpiReader::set_cpu_affinity(core_omni_);
    struct sched_param sp{};
    sp.sched_priority = 0;
    sched_setscheduler(0, SCHED_OTHER, &sp);

    uint8_t raw_buf[BURST_BYTES];
    uint32_t burst_id;

    std::cout << "Omni task on core " << core_omni_ << "\n";

    while (running_.load(std::memory_order_relaxed))
    {
        if (!omni_ring_.pop(raw_buf, burst_id))
        {
            usleep(1);
            continue;
        }
        const int16_t *in = reinterpret_cast<const int16_t *>(raw_buf);
        float total = 0.0f;
        for (int s = 0; s < SAMPLES; s++)
            for (int ch = 0; ch < CHANNELS; ch++)
            {
                float v = static_cast<float>(in[s * CHANNELS + ch]);
                total += v * v;
            }
        p_omni_.store(sqrtf(total / (SAMPLES * CHANNELS)),
                      std::memory_order_relaxed);
    }
    std::cout << "Omni task exited.\n";
}

void BeamProcessor::beam_task()
{
    SpiReader::set_cpu_affinity(core_beam_);
    struct sched_param sp{};
    sp.sched_priority = 0;
    sched_setscheduler(0, SCHED_OTHER, &sp);

    Beamformer bf;
    bf.set_angle(0.0f);

    uint8_t raw_buf[BURST_BYTES];
    int16_t beam_out[SAMPLES];
    float chan_power[CHANNELS];
    float p_beam;
    uint32_t burst_id;
    float ratio_smooth = 0.0f;
    float gain_smooth = 1.0f;

    std::cout << "Beam task on core " << core_beam_ << "\n";

    while (running_.load(std::memory_order_relaxed))
    {
        if (steer_changed_.load(std::memory_order_relaxed))
        {
            bf.set_angle(steer_angle_.load(std::memory_order_relaxed));
            steer_changed_.store(false, std::memory_order_relaxed);
        }

        if (!beam_ring_.pop(raw_buf, burst_id))
        {
            usleep(1);
            continue;
        }

        bf.process(raw_buf, beam_out, chan_power, &p_beam);

        // Smooth direction gate
        float p_omni = p_omni_.load(std::memory_order_relaxed);
        float ratio = (p_omni > 1.0f) ? (p_beam / p_omni) : 0.0f;
        ratio_smooth = GATE_SMOOTH * ratio_smooth + (1.0f - GATE_SMOOTH) * ratio;

        float gain_target;
        if (ratio_smooth >= GATE_RATIO_FULL)
        {
            gain_target = 1.0f;
        }
        else if (ratio_smooth <= GATE_RATIO_MIN)
        {
            gain_target = GATE_MIN_GAIN;
        }
        else
        {
            float t = (ratio_smooth - GATE_RATIO_MIN) / (GATE_RATIO_FULL - GATE_RATIO_MIN);
            gain_target = GATE_MIN_GAIN + t * (1.0f - GATE_MIN_GAIN);
        }

        gain_smooth = GATE_SMOOTH * gain_smooth + (1.0f - GATE_SMOOTH) * gain_target;

        if (gain_smooth < 0.999f)
        {
            for (int s = 0; s < SAMPLES; s++)
            {
                float v = static_cast<float>(beam_out[s]) * gain_smooth;
                if (v > 32767.0f)
                {
                    v = 32767.0f;
                }
                else if (v < -32768.0f)
                {
                    v = -32768.0f;
                }
                beam_out[s] = static_cast<int16_t>(v);
            }
        }

        if (!udp_.has_client())
        {
            continue;
        }
        udp_.send_power(chan_power);
        udp_.send_beam(beam_out);
        udp_.send_raw(burst_id, raw_buf);
    }

    std::cout << "Beam task exited.\n";
}