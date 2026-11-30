ARDUINO_CLI := arduino-cli

# Board profile from sketch.yaml: classic or v3s
PROFILE	?= classic
ifeq ($(PROFILE),v3s)
FQBN	= esp32.esp32.esp32s3
PORT	?= /dev/ttyACM0
# The V3S has its own 16 MB partition table with two app slots (updates over Wi-Fi). The core
# copies partitions.csv for every board, so a later prebuild step (the core uses 1-8) replaces
# the copy. The size limit is one app slot.
PARTITIONS = --build-property 'recipe.hooks.prebuild.9.pattern=cp "{build.source.path}/partitions_v3s.csv" "{build.path}/partitions.csv"' \
	--build-property upload.maximum_size=3080192
else
FQBN	= esp32.esp32.esp32
PORT	?= /dev/ttyUSB0
endif
INO	= ats-mini.ino
ELF	= ./build/$(FQBN)/$(INO).elf

DEBUG_LEVEL ?= 0

#
# HALF_STEP       : Enable encoder half-steps
#
DEFINES = -DDEBUG=$(DEBUG_LEVEL)

ifdef HALF_STEP
        DEFINES += -DHALF_STEP
endif

# Build identifier for the About screen and web page ("+" marks uncommitted changes)
GIT_HASH := $(shell git rev-parse --short=7 HEAD 2>/dev/null)
ifneq ($(GIT_HASH),)
ifneq ($(shell git status --porcelain --untracked-files=no 2>/dev/null),)
GIT_HASH := $(GIT_HASH)+
endif
DEFINES += -DGIT_HASH=$(GIT_HASH)
endif

# Published images must not name the build machine's directories (they hold the user name)
PREFIX_MAP = -ffile-prefix-map=/$(HOME)/= -ffile-prefix-map=$(HOME)/=

# Extra arduino-cli options, e.g. --clean (the cached core keeps the flags it was built with)
CLI_FLAGS ?=

OPTIONS = \
	--build-property "compiler.cpp.extra_flags=$(DEFINES) $(PREFIX_MAP)" \
	--build-property "compiler.c.extra_flags=$(PREFIX_MAP)" \
	--warnings all \
	$(PARTITIONS)

HEADERS = $(wildcard *.h)
SRC = $(INO) $(wildcard *.cpp)

all: build

help:
	@echo 'Run this command to upload the firmware to your radio:'
	@echo
	@echo '  make upload PROFILE=classic PORT=/dev/ttyUSB0'
	@echo '  make upload PROFILE=v3s PORT=/dev/ttyACM0'
	@echo

build: $(ELF)

$(ELF): $(INO) $(SRC) $(HEADERS)
	$(ARDUINO_CLI) compile -e -m $(PROFILE) $(CLI_FLAGS) $(OPTIONS)

upload: build
	$(ARDUINO_CLI) upload -m $(PROFILE) -p $(PORT)

clean:
	$(ARDUINO_CLI) cache clean
	rm -Rf ./build/


.PHONY: all help build upload clean
