BUILD = build
TARGET = $(BUILD)/llorch
CC = clang
CFLAGS = -Wall -Wextra -g -std=c17 -D_XOPEN_SOURCE=700 -Isrc -MMD -MP
LDFLAGS = -lcurl -ljson-c

UI ?= cli

ifeq ($(UI), cli)
    LDFLAGS += -lreadline
	SRCS = $(wildcard src/*.c) $(wildcard src/ui/$(UI)/*.c) $(wildcard src/ui/$(UI)/mdflow/*.c)
	CFLAGS += -Isrc/ui/$(UI)/mdflow -DMD4C_STREAMING
else
	SRCS = $(wildcard src/*.c) $(wildcard src/ui/$(UI)/*.c)
endif
OBJS = $(SRCS:src/%.c=$(BUILD)/%.o)
DEPS = $(OBJS:.o=.d)

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

$(BUILD)/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/test_tools: tests/test_tools.c $(BUILD)/tools.o $(BUILD)/config.o
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -o $@ tests/test_tools.c $(BUILD)/tools.o $(BUILD)/config.o $(LDFLAGS)

test: $(BUILD)/test_tools
	./$(BUILD)/test_tools

clean:
	rm -rf $(BUILD) $(TARGET)

-include $(DEPS)

.PHONY: all clean test $(TARGET)
