BUILD = build
TARGET = $(BUILD)/llorch
CC = clang
CFLAGS = -Wall -Wextra -g -std=c17 -D_XOPEN_SOURCE=700 -Isrc -MMD -MP
LDFLAGS = -lcurl -ljson-c

UI ?= cli

ifeq ($(UI), cli)
  LDFLAGS += -lreadline
  SRCS = $(wildcard src/main.c) \
	       $(wildcard src/core/*.c) \
           $(wildcard src/core/state/*.c) \
           $(wildcard src/core/agent/*.c) \
           $(wildcard src/ui/*.c) \
           $(wildcard src/ui/mdflow/*.c)
  CFLAGS += -Isrc/ui/mdflow -DMD4C_STREAMING
else
  SRCS = $(wildcard src/main.c) \
           $(wildcard src/core/*.c) \
           $(wildcard src/core/state/*.c) \
           $(wildcard src/core/agent/*.c) \
           $(wildcard src/ui/*.c)
endif

OBJS = $(patsubst src/%.c,$(BUILD)/%.o,$(SRCS))
DEPS = $(OBJS:.o=.d)

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

$(BUILD)/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -rf $(BUILD)

.PHONY: all clean test

-include $(DEPS)
