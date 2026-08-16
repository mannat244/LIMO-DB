CXX = g++
CXXFLAGS = -std=c++17 -O2 -Wall -Wextra -Iexternal -Isrc
LDFLAGS = -lws2_32 -lcrypt32 -lpthread

SRCS = src/table.cpp src/database.cpp src/query_engine.cpp src/cache.cpp src/persistence.cpp src/server.cpp src/main.cpp
OBJS = $(SRCS:.cpp=.o)
TARGET = limodb.exe

BENCH_SRCS = benchmark.cpp src/table.cpp src/database.cpp src/query_engine.cpp src/cache.cpp src/persistence.cpp
BENCH_TARGET = run_bench.exe

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(LDFLAGS)

bench: $(BENCH_TARGET)
	./$(BENCH_TARGET)

$(BENCH_TARGET): $(BENCH_SRCS)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(LDFLAGS)

%.o: %.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

clean:
	del /Q /F src\*.o $(TARGET) $(BENCH_TARGET) 2>nul || rm -f src/*.o $(TARGET) $(BENCH_TARGET)

.PHONY: all clean bench
