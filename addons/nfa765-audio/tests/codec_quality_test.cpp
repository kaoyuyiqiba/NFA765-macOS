extern "C" {
#include "freeaptx.h"
}
#include <vector>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <chrono>
static void require(bool ok,const char *message) {if(!ok){fprintf(stderr,"FAIL: %s\n",message);exit(1);}}
static int32_t sample(const unsigned char *p) {
    uint32_t bits=uint32_t(p[0])|uint32_t(p[1])<<8|uint32_t(p[2])<<16;
    return int32_t(bits&0x800000?bits|0xff000000:bits);
}
int main() {
    constexpr unsigned rate=48000,frames=rate*3;
    std::vector<unsigned char> pcm(frames*6),encoded(frames+128),decoded((frames+128)*6);
    for(unsigned i=0;i<frames;i++)for(unsigned channel=0;channel<2;channel++) {
        const double a=2*3.141592653589793*i/rate;
        int32_t value=int32_t((std::sin(a*(channel?997:440))*.38+std::sin(a*(channel?4391:2819))*.08)*8388607);
        for(unsigned b=0;b<3;b++)pcm[i*6+channel*3+b]=(uint32_t(value)>>(8*b))&255;
    }
    auto *encoder=aptx_init(0),*decoder=aptx_init(0);require(encoder&&decoder,"codec allocation");
    size_t written=0,tail=0;
    auto start=std::chrono::steady_clock::now();
    require(aptx_encode(encoder,pcm.data(),pcm.size(),encoded.data(),encoded.size(),&written)==pcm.size(),"all PCM encoded");
    require(aptx_encode_finish(encoder,encoded.data()+written,encoded.size()-written,&tail),"encoder flush");
    const double seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
    encoded.resize(written+tail);
    require(aptx_decode(decoder,encoded.data(),encoded.size(),decoded.data(),decoded.size(),&written)==encoded.size(),"parity-valid decode consumes stream");
    decoded.resize(written);require(decoded.size()/6>=frames,"decoded duration");
    for(unsigned channel=0;channel<2;channel++) {
        double power=0,error=0;
        // Exclude filter startup and flush padding; preserve sample alignment.
        for(unsigned i=512;i<frames-512;i++) {
            double original=sample(pcm.data()+i*6+channel*3);
            double difference=original-sample(decoded.data()+i*6+channel*3);
            power+=original*original;error+=difference*difference;
        }
        double snr=10*std::log10(power/error);
        printf("Classic aptX roundtrip channel %u: %.2f dB SNR\n",channel,snr);
        require(snr>35,"roundtrip preserves channel order, sample alignment and signal quality");
    }
    printf("PASS 48 kHz roundtrip, 3 seconds encoded in %.4f seconds (%.1fx realtime)\n",seconds,3/seconds);
    aptx_finish(encoder);aptx_finish(decoder);
}
