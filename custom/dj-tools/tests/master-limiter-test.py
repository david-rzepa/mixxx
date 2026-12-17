import ctypes as c
import math
import sys

import numpy as np


class Descriptor(c.Structure):
    pass


Instantiate = c.CFUNCTYPE(c.c_void_p, c.POINTER(Descriptor), c.c_double, c.c_char_p, c.c_void_p)
Connect = c.CFUNCTYPE(None, c.c_void_p, c.c_uint32, c.c_void_p)
Activate = c.CFUNCTYPE(None, c.c_void_p)
Run = c.CFUNCTYPE(None, c.c_void_p, c.c_uint32)
Descriptor._fields_ = [('uri', c.c_char_p), ('instantiate', Instantiate), ('connect', Connect),
                       ('activate', Activate), ('run', Run), ('deactivate', c.c_void_p),
                       ('cleanup', Activate), ('extension', c.c_void_p)]
lib = c.CDLL(sys.argv[1])
lib.lv2_descriptor.restype = c.POINTER(Descriptor)
desc = lib.lv2_descriptor(0).contents


def process(left, right, ceiling=0.891250938, sample_rate=48000):
    left = np.array(left, dtype='f')
    right = np.array(right, dtype='f')
    out_l, out_r = np.zeros_like(left), np.zeros_like(right)
    level = c.c_float(ceiling)
    latency = c.c_float(-1)
    instance = desc.instantiate(c.pointer(desc), sample_rate, None, None)
    assert instance
    for port, data in enumerate((left, right, out_l, out_r)):
        desc.connect(instance, port, data.ctypes.data)
    desc.connect(instance, 4, c.addressof(level))
    desc.connect(instance, 5, c.addressof(latency))
    desc.activate(instance)
    desc.run(instance, len(left))
    assert latency.value == 240
    desc.cleanup(instance)
    return out_l, out_r


def peak(signal):
    x = np.arange(-48, 49)
    result = 0.0
    for phase in range(16):
        h = np.sinc(x - phase / 16) * np.blackman(len(x))
        h /= h.sum()
        result = max(result, float(np.max(np.abs(np.convolve(signal, h, 'valid')))))
    return result


n = 16000
t = np.arange(n)
intersample = 1.2 * np.sin(2 * math.pi * 12000 * t / 48000 + math.pi / 4)
assert np.max(np.abs(intersample)) < 0.891250938
out_l, out_r = process(intersample, intersample * 0.5)
assert peak(out_l[500:-500]) <= 0.891250938, peak(out_l[500:-500])
assert np.max(np.abs(out_l - 2 * out_r)) < 1e-6
for rate in (44100, 96000):
    signal = 1.2 * np.sin(2 * math.pi * (rate / 4) * t / rate + math.pi / 4)
    out_l, _ = process(signal, signal, sample_rate=rate)
    assert peak(out_l[500:-500]) <= 0.891250938
quiet = 0.1 * np.sin(2 * math.pi * 1000 * t / 48000)
out_l, _ = process(quiet, quiet)
assert np.max(np.abs(out_l[240:] - quiet[:-240])) < 1e-6
rng = np.random.default_rng(42)
for _ in range(128):
    burst = rng.normal(0, 0.15, 1800)
    start = int(rng.integers(200, 1400))
    length = int(rng.integers(1, 45))
    burst[start:start + length] += rng.normal(0, rng.uniform(0.1, 3), length)
    out_l, _ = process(burst, burst)
    assert peak(out_l) <= 0.891250938
print('Limiter: intersample peaks, transient bursts, stereo link, clean signal and delay passed')
