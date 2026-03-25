CXX      = g++
CXXFLAGS = -O3 -std=c++17 -Wall -Wextra
LDFLAGS  = -lpthread

TARGET   = mic
SRCS     = main.cpp spi_reader.cpp udp_io.cpp beamformer.cpp
OBJS     = $(SRCS:.cpp=.o)
HDRS     = config.h spi_reader.h udp_io.h beamformer.h

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(LDFLAGS)

%.o: %.cpp $(HDRS)
	$(CXX) $(CXXFLAGS) -c -o $@ $<

clean:
	rm -f $(OBJS) $(TARGET)

.PHONY: all clean
