CC ?= cc
BUILD_DIR ?= build
CFLAGS ?= -O2

.PHONY: all lv2 companions
all: lv2 companions

lv2: $(BUILD_DIR)/lv2/dj-master-limiter.lv2/limiter.so $(BUILD_DIR)/lv2/dj-three-beat-delay.lv2/delay.so

$(BUILD_DIR)/lv2/dj-master-limiter.lv2/limiter.so: lv2/dj-master-limiter.lv2/limiter.c lv2/dj-master-limiter.lv2/limiter.ttl lv2/dj-master-limiter.lv2/manifest.ttl
	mkdir -p $(@D)
	$(CC) $(CFLAGS) -fPIC -shared $< -o $@.new $(shell pkg-config --cflags --libs lv2) -lm
	mv $@.new $@
	cp lv2/dj-master-limiter.lv2/*.ttl $(@D)/

$(BUILD_DIR)/lv2/dj-three-beat-delay.lv2/delay.so: lv2/dj-three-beat-delay.lv2/delay.c lv2/dj-three-beat-delay.lv2/delay.ttl lv2/dj-three-beat-delay.lv2/manifest.ttl
	mkdir -p $(@D)
	$(CC) $(CFLAGS) -fPIC -shared $< -o $@ $(shell pkg-config --cflags --libs lv2) -lm -pthread
	cp lv2/dj-three-beat-delay.lv2/*.ttl lv2/dj-three-beat-delay.lv2/COPYING* $(@D)/

companions: $(BUILD_DIR)/mixxx-keyboard-discovery/virtual-midi $(BUILD_DIR)/mixxx-transition-companion/midi_bridge

$(BUILD_DIR)/mixxx-keyboard-discovery/virtual-midi: mixxx-keyboard-discovery/virtual-midi.c $(wildcard mixxx-keyboard-discovery/*.py) mixxx-keyboard-discovery/launch
	mkdir -p $(@D)
	$(CC) $(CFLAGS) $< -o $@ $(shell pkg-config --cflags --libs alsa)
	cp mixxx-keyboard-discovery/*.py mixxx-keyboard-discovery/launch $(@D)/

$(BUILD_DIR)/mixxx-transition-companion/midi_bridge: mixxx-transition-companion/midi_bridge.c $(wildcard mixxx-transition-companion/*.py) mixxx-transition-companion/launch
	mkdir -p $(@D)
	$(CC) $(CFLAGS) $< -o $@ $(shell pkg-config --cflags --libs alsa)
	cp mixxx-transition-companion/*.py mixxx-transition-companion/launch $(@D)/
