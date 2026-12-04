#include "Media.h"
extern "C" {
#include "freeaptx.h"
}
#include <algorithm>
#include <cmath>
#include <memory>

namespace nfa {
static void validRate(unsigned rate) {
    if(rate!=44100 && rate!=48000)throw std::runtime_error("invalid aptX media rate");
}
Bytes diagnosticTone(unsigned rate) {
    validRate(rate);
    Bytes pcm(size_t(rate)*4*6,0);
    for(unsigned frame=0;frame<rate*3;frame++) {
        unsigned section=frame/rate,offset=frame%rate;
        double fade=std::min({1.0,double(offset)/(rate*.02),double(rate-1-offset)/(rate*.02)});
        for(unsigned channel=0;channel<2;channel++) {
            if(section<2 && channel!=section)continue;
            double frequency=channel?660:440;
            int32_t value=int32_t(std::sin(2*3.141592653589793*frequency*offset/rate)*.0316227766*fade*8388607);
            for(unsigned b=0;b<3;b++)pcm[size_t(frame)*6+channel*3+b]=uint8_t(uint32_t(value)>>(b*8));
        }
    }
    return pcm;
}
Bytes encodeClassic(const Bytes &pcm) {
    if(pcm.empty() || pcm.size()%24)throw std::runtime_error("aptX media requires whole groups of four stereo PCM frames");
    std::unique_ptr<aptx_context,decltype(&aptx_finish)> encoder(aptx_init(0),aptx_finish);
    if(!encoder)throw std::runtime_error("aptX encoder allocation failed");
    Bytes encoded(pcm.size()/6+128);
    size_t written=0,tail=0;
    if(aptx_encode(encoder.get(),pcm.data(),pcm.size(),encoded.data(),encoded.size(),&written)!=pcm.size())
        throw std::runtime_error("aptX encoder did not consume PCM");
    if(!aptx_encode_finish(encoder.get(),encoded.data()+written,encoded.size()-written,&tail))
        throw std::runtime_error("aptX encoder flush failed");
    encoded.resize(written+tail);
    return encoded;
}
size_t mediaPayloadSize(unsigned rate,size_t mtu) {
    validRate(rate);
    size_t size=std::min(mtu/4*4,size_t(rate/100/4*4));
    if(size<4)throw std::runtime_error("aptX media MTU is too small");
    return size;
}
std::chrono::nanoseconds mediaTime(size_t bytes,unsigned rate) {
    validRate(rate);
    // One encoded byte per PCM stereo frame; do not accumulate rounded periods.
    return std::chrono::seconds(bytes/rate)+std::chrono::nanoseconds((bytes%rate)*1000000000ull/rate);
}
}
