#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname "$0")/../../.." && pwd)
test_dir=$(mktemp -d)
trap 'rm -rf "$test_dir"' EXIT
for plugin in dj-master-limiter latency-test; do
    mkdir -p "$test_dir/$plugin.lv2"
    if [ "$plugin" = dj-master-limiter ]; then
        source_dir="$root/custom/dj-tools/lv2/$plugin.lv2"
        binary=limiter
    else
        source_dir="$root/custom/dj-tools/tests/lv2/$plugin.lv2"
        binary=latency
    fi
    cp "$source_dir"/*.ttl "$test_dir/$plugin.lv2/"
    cc -O2 -fPIC -shared "$source_dir/$binary.c" -o "$test_dir/$plugin.lv2/$binary.so" -lm
 done
QT_QPA_PLATFORM=offscreen LV2_PATH="$test_dir" "$root/build/mixxx-test" \
    --gtest_filter='EngineMixerTestSuite/EngineMixerTest.MasterLimiterAndCueStayAligned/SingleChannelPFL:EngineMixerTestSuite/EngineMixerTest.CueEffectDoesNotDelaySourceTwice/SingleChannelPFL' \
    --resource-path "$root/res"
python3 "$root/custom/dj-tools/tests/master-limiter-test.py" "$test_dir/dj-master-limiter.lv2/limiter.so"
