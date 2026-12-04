#pragma once
#include "AudioBridge.h"
#include "Avdtp.h"
#include <memory>
extern "C" {
#include "freeaptx.h"
}
namespace nfa {
class StreamingEncoder {
    std::unique_ptr<aptx_context,decltype(&aptx_finish)> encoder{aptx_init(0),aptx_finish};
    Bytes pcm;
public:
    StreamingEncoder() {if(!encoder)throw std::runtime_error("aptX encoder allocation failed");}
    // One output byte per stereo frame, preserving predictor state across calls.
    Bytes encode(const float *samples,size_t frames) {
        if(!samples || !frames || frames%4 || frames>bridgeFrames)throw std::runtime_error("invalid streaming PCM block");
        pcm.resize(frames*6);
        for(size_t i=0;i<frames*2;i++) {
            double v=std::isfinite(samples[i])?std::clamp(double(samples[i]),-1.,1.):0.;
            int32_t quantized=int32_t(std::round(v*8388607.));
            for(unsigned b=0;b<3;b++)pcm[i*3+b]=uint8_t(uint32_t(quantized)>>(8*b));
        }
        Bytes output(frames);size_t written=0;
        if(aptx_encode(encoder.get(),pcm.data(),pcm.size(),output.data(),output.size(),&written)!=pcm.size() || written!=frames)
            throw std::runtime_error("streaming aptX encoder short output");
        return output;
    }
};
}
