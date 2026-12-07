#pragma once

#include "../audio/Groove.hpp"
#include "../audio/StreamBuffer.hpp"

namespace groove {

uint32_t stemFrames(const Pattern& pattern);
enum class StemResult { Ok, Empty, Missing, Source, Write };
using StemSink = bool (*)(void*, const int16_t*, size_t);

// If streaming, the caller owns the buffer exclusively and has prepared its attack.
StemResult renderStem(Pattern pattern, unsigned track, Sample sample, StreamBuffer* stream,
                      WaveSource* file, StemSink output, void* context);

} // namespace groove
