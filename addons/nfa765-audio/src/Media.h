#pragma once
#include "Avdtp.h"
#include <chrono>

namespace nfa {
// Four seconds: left 440 Hz, right 660 Hz, both, then silence.
// -30 dBFS with fades. Intended only for explicitly requested live tests.
Bytes diagnosticTone(unsigned rate);
Bytes encodeClassic(const Bytes &pcm24);
size_t mediaPayloadSize(unsigned rate,size_t mtu);
std::chrono::nanoseconds mediaTime(size_t encodedBytes,unsigned rate);
}
