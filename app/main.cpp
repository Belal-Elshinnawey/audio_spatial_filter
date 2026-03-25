#include <iostream>
#include "spi_reader.h"
#include "udp_io.h"
#include "beamformer.h"

int main()
{
    RawRing beam_ring;
    RawRing omni_ring;
    // core= 0
    // data ready interrupt= 8
    // gpio_cs= 4
    SpiReader spi(0, 8, 4,
                  "/dev/spidev0.0", 10000000);
    if (!spi.init())
    {
        return 1;
    }
    // command port= 5005
    // power measuring port= 5006
    // beam formed port= 5007
    // raw audio port 5008
    UdpIO udp(5005, 5006, 5007, 5008);
    if (!udp.init())
    {
        spi.cleanup();
        return 1;
    }

    BeamProcessor beam(1, 2, beam_ring, omni_ring, udp);

    std::cout << "gate     : smooth, ratio " << GATE_RATIO_MIN
              << " : " << GATE_RATIO_FULL
              << ", gain " << GATE_MIN_GAIN << " : 1.0\n";

    beam.start();

    RawRing *rings[] = {&beam_ring, &omni_ring};

    std::cout << "SPI task on core 0. Waiting for trigger on GPIO8...\n";

    spi.run(
        rings, 2,
        [&]()
        {
            udp.poll();
            if (udp.angle_changed())
            {
                beam.set_steer(udp.steer_angle());
            }
        });
    beam.stop();
    udp.close_all();
    spi.cleanup();
    return 0;
}
