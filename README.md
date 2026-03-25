# Audio Spatial Filter

An 8-microphone circular beamformer that isolates sound from a chosen direction and suppresses everything else.

![System Overview](system.png)

## How It Works

Eight INMP441 MEMS microphones are arranged in a circle (4 cm radius). An FPGA samples all eight via I2S in parallel, buffers 128 samples, and transfers 2048 bytes to an ARM SBC over SPI every 2.9 ms.

The SBC runs a three-core pipeline:

- **Core 0 — Sampling:** Reads SPI on each FPGA interrupt, pushes raw data to two ring buffers.
- **Core 1 — Beamforming:** Phase-aligns all microphones to the steered direction, applies a split-array delay-and-sum (front half weighted, back half subtracted), then applies a smooth direction gate. Streams results over UDP.
- **Core 2 — Omni Power:** Computes omnidirectional RMS power for the direction gate on Core 1.

A Python visualizer connects over UDP and displays the beamformed waveform, frequency spectrum, per-channel power on a polar plot, and all eight raw channels.

## Project Structure

```
app/            C++ SBC application (SPI reader, beamformer, UDP streaming)
hardware/       FPGA Verilog (I2S master, sample synchronizer, SPI slave, data buffer)
visualizer/     Python matplotlib real-time visualizer
INMP441.pdf     Microphone datasheet
```

## Building

### SBC Application

```
cd app
make
sudo ./mic
```

### Visualizer

```
cd visualizer
python3 visualizer.py
```
