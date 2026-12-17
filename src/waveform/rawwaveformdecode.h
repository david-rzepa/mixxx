#pragma once

#include <vector>

#include "sources/audiosource.h"
#include "sources/audiosourcestereoproxy.h"
#include "sources/soundsourceproxy.h"
#include "track/track_decl.h"
#include "util/samplebuffer.h"

namespace mixxx {

struct RawWaveformData {
    TrackPointer track;
    SINT start{};
    SINT sourceEnd{};
    std::vector<float> samples;
};

inline RawWaveformData decodeRawWaveform(TrackPointer track, SINT start, SINT length) {
    RawWaveformData result;
    result.track = track;
    if (!track || start < 0 || length <= 0) {
        return result;
    }
    AudioSource::OpenParams params;
    params.setChannelCount(audio::ChannelCount::stereo());
    auto source = SoundSourceProxy(track).openAudioSource(params);
    if (!source) {
        return result;
    }
    if (source->getSignalInfo().getChannelCount() != audio::ChannelCount::stereo()) {
        source = AudioSourceStereoProxy::create(source, length);
    }
    result.sourceEnd = source->frameIndexRange().end();
    const auto range = intersect(source->frameIndexRange(), IndexRange::forward(start, length));
    if (range.empty()) {
        return result;
    }
    SampleBuffer buffer(range.length() * 2);
    const auto frames = source->readSampleFrames(
            WritableSampleFrames(range, SampleBuffer::WritableSlice(buffer)));
    const auto readRange = frames.frameIndexRange();
    result.sourceEnd = source->frameIndexRange().end();
    if (!readRange.empty() && frames.readableData()) {
        result.start = readRange.start();
        const auto* samples = frames.readableData();
        result.samples.assign(samples, samples + readRange.length() * 2);
    }
    return result;
}

} // namespace mixxx
