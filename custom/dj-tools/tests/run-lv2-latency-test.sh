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
    --gtest_filter='RouteDelayTest.*:MixerLatencyTest.*:EngineMixerTestSuite/EngineMixerTest.MasterLimiterAndCueStayAligned/SingleChannelPFL:EngineMixerTestSuite/EngineMixerTest.CueEffectDoesNotDelaySourceTwice/SingleChannelPFL' \
    --gtest_output="xml:$test_dir/results.xml" --resource-path "$root/res"
python3 - "$test_dir/results.xml" <<'PYTHON'
import sys
from xml.etree import ElementTree

tests = ElementTree.parse(sys.argv[1]).findall(".//testcase")
if not tests or any(test.get("result") != "completed" for test in tests):
    sys.exit("Latency tests were missing or skipped")
PYTHON
python3 "$root/custom/dj-tools/tests/master-limiter-test.py" "$test_dir/dj-master-limiter.lv2/limiter.so"
