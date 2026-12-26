CC = oshcc
CFLAGS = -std=gnu11 -Wall -I./src/include -O2
LDFLAGS =

SRC_DIR = ./src
RS_SRC_DIR = ./rs
INCLUDE_DIR = $(SRC_DIR)/include
BENCHMARKS_DIR = $(SRC_DIR)/benchmarks
BUILD_DIR = ./build
BIN_DIR = $(BUILD_DIR)/bin

USE_SHMEM_VERSION ?= 15
DISABLE_SIGNAL_WAIT_UNTIL ?= 0
ifeq ($(DISABLE_SIGNAL_WAIT_UNTIL), 1)
    CFLAGS += -DNO_SHMEM_SIGNAL_WAIT_UNTIL
else ifneq ($(DISABLE_SIGNAL_WAIT_UNTIL), 0)
    $(error DISABLE_SIGNAL_WAIT_UNTIL must be 0 or 1)
endif
ifeq ($(USE_SHMEM_VERSION), 14)
    CFLAGS += -DUSE_14
else ifeq ($(USE_SHMEM_VERSION), 15)
    CFLAGS += -DUSE_15
else ifeq ($(USE_SHMEM_VERSION), 16)
    CFLAGS += -DUSE_15 -DUSE_16
else
    $(error USE_SHMEM_VERSION must be 14, 15, or 16)
endif

SRCS = $(wildcard $(SRC_DIR)/*.c) \
       $(wildcard $(BENCHMARKS_DIR)/atomics/*.c) \
       $(wildcard $(BENCHMARKS_DIR)/collectives/*.c) \
       $(wildcard $(BENCHMARKS_DIR)/rma/*.c)

# Create build object paths
OBJS = $(SRCS:%.c=$(BUILD_DIR)/%.o)

TARGET = $(BIN_DIR)/shmembench

.PHONY: all clean rs-bin

all: $(TARGET)

.PHONY: cuda hip
cuda: GPUCC = nvcc
cuda: DEVICE_FLAGS = -rdc=true
hip: GPUCC = hipcc
hip: DEVICE_FLAGS = -fgpu-rdc -x hip
hip: END_LANGUAGE = -x none
cuda hip: $(SRC_DIR)/gpu.cu
	@mkdir -p $(BIN_DIR)
	$(GPUCC) -std=c++17 -O2 $(DEVICE_FLAGS) $(GPUFLAGS) $< $(END_LANGUAGE) \
	    -o $(BIN_DIR)/shmembench-$@ $(LDFLAGS)

# Rule for compiling any source file
$(BUILD_DIR)/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@

$(TARGET): $(OBJS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

clean:
	rm -rf $(BUILD_DIR)
	rm -rf $(RS_SRC_DIR)/target

rs-bin:
	cd $(RS_SRC_DIR) && cargo build --release

# Print variables for debugging
debug:
	@echo "SRCS = $(SRCS)"
	@echo "OBJS = $(OBJS)"
	@echo "TARGET = $(TARGET)"

.PHONY: all clean rs-bin debug
