#include "spi_reader.h"
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/epoll.h>
#include <sys/mman.h>
#include <sched.h>
#include <linux/spi/spidev.h>

SpiReader::SpiReader(int core, int gpio_trigger, int gpio_cs,
                     const char *spi_dev, uint32_t spi_speed)
    : core_(core),
      gpio_trigger_(gpio_trigger),
      gpio_cs_(gpio_cs),
      spi_dev_(spi_dev),
      spi_speed_(spi_speed)
{
}

bool SpiReader::init()
{
    trigger_fd_ = gpio_export_irq(gpio_trigger_, "both"); // FPGA just toggles the pin, so capture both
    if (trigger_fd_ < 0)
    {
        return false;
    }

    cs_fd_ = gpio_export_out(gpio_cs_, 1);
    if (cs_fd_ < 0)
    {
        gpio_unexport(gpio_trigger_);
        return false;
    }

    spi_fd_ = spi_init();
    if (spi_fd_ < 0)
    {
        gpio_unexport(gpio_trigger_);
        gpio_unexport(gpio_cs_);
        return false;
    }

    return true;
}

void SpiReader::run(RawRing *rings[], int n_rings, std::function<void()> per_iter)
{
    set_realtime_priority(0);
    set_cpu_affinity(core_);

    int ep = epoll_create1(0);
    epoll_event ev{};
    ev.events = EPOLLPRI | EPOLLET;
    ev.data.fd = trigger_fd_;
    epoll_ctl(ep, EPOLL_CTL_ADD, trigger_fd_, &ev);

    static uint8_t tx[BURST_BYTES] = {};
    spi_ioc_transfer tr{};
    tr.tx_buf = reinterpret_cast<unsigned long>(tx);
    tr.rx_buf = reinterpret_cast<unsigned long>(rx_buf_);
    tr.len = BURST_BYTES;
    tr.speed_hz = spi_speed_;
    tr.bits_per_word = 8;
    tr.cs_change = 0;

    char dummy[8];
    epoll_event fired{};
    pread(trigger_fd_, dummy, sizeof(dummy), 0);

    while (true)
    {
        epoll_wait(ep, &fired, 1, -1);
        pread(trigger_fd_, dummy, sizeof(dummy), 0);

        per_iter();

        gpio_write(cs_fd_, 0);
        if (ioctl(spi_fd_, SPI_IOC_MESSAGE(1), &tr) < 0)
        {
            perror("SPI burst");
            gpio_write(cs_fd_, 1);
            break;
        }
        gpio_write(cs_fd_, 1);

        burst_id_++;
        for (int i = 0; i < n_rings; i++)
        {
            rings[i]->push(rx_buf_, burst_id_);
        }
    }

    close(ep);
}

void SpiReader::cleanup()
{
    if (spi_fd_ >= 0)
    {
        close(spi_fd_);
    }
    if (trigger_fd_ >= 0)
    {
        close(trigger_fd_);
    }
    if (cs_fd_ >= 0)
    {
        close(cs_fd_);
    }

    gpio_unexport(gpio_trigger_);
    gpio_unexport(gpio_cs_);
}

int SpiReader::spi_init()
{
    int fd = open(spi_dev_, O_RDWR);
    if (fd < 0)
    {
        perror("spi open");
        return -1;
    }

    uint8_t mode = SPI_MODE_0;
    uint8_t bits = 8;

    if (ioctl(fd, SPI_IOC_WR_MODE, &mode) < 0)
    {
        perror("SPI mode");
        close(fd);
        return -1;
    }
    if (ioctl(fd, SPI_IOC_WR_BITS_PER_WORD, &bits) < 0)
    {
        perror("SPI bits");
        close(fd);
        return -1;
    }
    if (ioctl(fd, SPI_IOC_WR_MAX_SPEED_HZ, &spi_speed_) < 0)
    {
        perror("SPI speed");
        close(fd);
        return -1;
    }

    uint32_t mode32;
    ioctl(fd, SPI_IOC_RD_MODE32, &mode32);
    mode32 |= SPI_NO_CS;
    ioctl(fd, SPI_IOC_WR_MODE32, &mode32);

    return fd;
}

int SpiReader::gpio_export_out(int gpio, int initial_value)
{
    char path[64];

    int fd = open("/sys/class/gpio/export", O_WRONLY);
    if (fd >= 0)
    {
        dprintf(fd, "%d", gpio);
        close(fd);
    }
    usleep(10000);

    snprintf(path, sizeof(path), "/sys/class/gpio/gpio%d/direction", gpio);
    fd = open(path, O_WRONLY);
    if (fd < 0)
    {
        perror("gpio direction");
        return -1;
    }
    write(fd, "out", 3);
    close(fd);

    snprintf(path, sizeof(path), "/sys/class/gpio/gpio%d/value", gpio);
    fd = open(path, O_WRONLY);
    if (fd < 0)
    {
        perror("gpio value");
        return -1;
    }

    if (initial_value)
    {
        write(fd, "1", 1);
    }
    else
    {
        write(fd, "0", 1);
    }

    return fd;
}

int SpiReader::gpio_export_irq(int gpio, const char *edge)
{
    char path[64];

    int fd = open("/sys/class/gpio/export", O_WRONLY);
    if (fd >= 0)
    {
        dprintf(fd, "%d", gpio);
        close(fd);
    }
    usleep(10000);

    snprintf(path, sizeof(path), "/sys/class/gpio/gpio%d/direction", gpio);
    fd = open(path, O_WRONLY);
    if (fd < 0)
    {
        perror("gpio direction");
        return -1;
    }
    write(fd, "in", 2);
    close(fd);

    snprintf(path, sizeof(path), "/sys/class/gpio/gpio%d/edge", gpio);
    fd = open(path, O_WRONLY);
    if (fd < 0)
    {
        perror("gpio edge");
        return -1;
    }
    write(fd, edge, strlen(edge));
    close(fd);

    snprintf(path, sizeof(path), "/sys/class/gpio/gpio%d/value", gpio);
    fd = open(path, O_RDONLY | O_NONBLOCK);
    if (fd < 0)
    {
        perror("gpio value");
        return -1;
    }

    return fd;
}

void SpiReader::gpio_write(int gpio_fd, int val)
{
    lseek(gpio_fd, 0, SEEK_SET);

    if (val)
    {
        write(gpio_fd, "1", 1);
    }
    else
    {
        write(gpio_fd, "0", 1);
    }
}

void SpiReader::gpio_unexport(int gpio)
{
    int fd = open("/sys/class/gpio/unexport", O_WRONLY);
    if (fd >= 0)
    {
        dprintf(fd, "%d", gpio);
        close(fd);
    }
}

void SpiReader::set_realtime_priority(int offset)
{
    struct sched_param sp{};
    sp.sched_priority = sched_get_priority_max(SCHED_FIFO) - offset;

    if (sched_setscheduler(0, SCHED_FIFO, &sp) < 0)
    {
        perror("sched_setscheduler (run as root)");
    }
    if (mlockall(MCL_CURRENT | MCL_FUTURE) < 0)
    {
        perror("mlockall");
    }
}

void SpiReader::set_cpu_affinity(int core)
{
    cpu_set_t cs;
    CPU_ZERO(&cs);
    CPU_SET(core, &cs);
    sched_setaffinity(0, sizeof(cs), &cs);
}