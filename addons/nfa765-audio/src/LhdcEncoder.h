#pragma once
#include "Avdtp.h"
#include <algorithm>
#include <cmath>

// Scalar C ABI from the pinned upstream encoder/v4/lhdcBT.h. Keeping its
// private C-only structs out of the transport avoids changing their layout.
extern "C" {
void *lhdcBT_get_handle(int32_t);
int32_t lhdcBT_init_encoder(void *,int32_t,int32_t,int32_t,int32_t,int32_t,int32_t,int32_t);
void lhdcBT_free_handle(void *);
int32_t lhdcBT_get_block_Size(void *);
int32_t lhdcBT_get_bitrate(void *);
int32_t lhdcBT_encode(void *,void *,uint8_t *);
}
namespace nfa {
class LhdcEncoder {
    void *handle=nullptr;
    size_t block=0;
    Bytes pcm;
public:
    explicit LhdcEncoder(unsigned version=1,unsigned rate=44100,unsigned quality=5,size_t mtu=880) {
        if(version<1 || version>3 || (rate!=44100 && rate!=48000 && rate!=96000) || quality>7 || mtu<64 || mtu>2000)
            throw std::runtime_error("unsupported LHDC encoder parameters");
        handle=lhdcBT_get_handle(int32_t(version));
        if(!handle)throw std::runtime_error("LHDC encoder allocation failed");
        if(lhdcBT_init_encoder(handle,int32_t(rate),24,int32_t(quality),0,0,int32_t(mtu),10)) {
            lhdcBT_free_handle(handle);handle=nullptr;
            throw std::runtime_error("LHDC encoder initialization failed");
        }
        int32_t count=lhdcBT_get_block_Size(handle);
        if(count!=256 && count!=512) {
            lhdcBT_free_handle(handle);handle=nullptr;
            throw std::runtime_error("unexpected LHDC encoder block size");
        }
        block=size_t(count);pcm.resize(block*6);
    }
    ~LhdcEncoder(){if(handle)lhdcBT_free_handle(handle);}
    LhdcEncoder(const LhdcEncoder &)=delete;
    LhdcEncoder &operator=(const LhdcEncoder &)=delete;
    size_t frames()const{return block;}
    int bitrate()const{return lhdcBT_get_bitrate(handle);}
    Bytes encode(const float *input,size_t frames) {
        if(!input || frames!=block)throw std::runtime_error("LHDC requires one complete stereo PCM block");
        for(size_t i=0;i<block*2;i++) {
            double v=std::isfinite(input[i])?std::clamp(double(input[i]),-1.,1.):0.;
            int32_t sample=int32_t(std::round(v*8388607.));
            for(unsigned b=0;b<3;b++)pcm[i*3+b]=uint8_t(uint32_t(sample)>>(8*b));
        }
        // Legacy encode() has no capacity argument and uses the PCM byte count
        // as capacity. It can produce frames larger than the Bluetooth MTU.
        Bytes result(pcm.size());
        int32_t bytes=lhdcBT_encode(handle,pcm.data(),result.data());
        if(bytes<=0 || size_t(bytes)>result.size())throw std::runtime_error("LHDC encoder returned invalid frame length");
        result.resize(size_t(bytes));return result;
    }
};
}
