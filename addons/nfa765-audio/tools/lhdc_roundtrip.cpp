#include "LhdcEncoder.h"
#include <lhdc/decoder/v4.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <fstream>
#include <iterator>

int main(int argc,char **argv) {
    unsigned version=argc>1?unsigned(std::strtoul(argv[1],nullptr,10)):1;
    bool noise=argc>2 && !strcmp(argv[2],"noise");
    std::vector<float> music;
    if(argc>2 && !noise) {
        std::ifstream file(argv[2],std::ios::binary);
        if(!file)return 7;
        std::vector<char> raw((std::istreambuf_iterator<char>(file)),std::istreambuf_iterator<char>());
        if(raw.empty() || raw.size()%8)return 8;
        music.resize(raw.size()/4);memcpy(music.data(),raw.data(),raw.size());
    }
    nfa::LhdcEncoder encoder(version);
    uint32_t bytes=0;
    if(lhdc_util_dec_get_mem_req(uint16_t((version+1)*100),&bytes))return 2;
    void *memory=nullptr;
    if(posix_memalign(&memory,16,bytes))return 3;
    memset(memory,0,bytes);
    if(lhdc_util_init_decoder_in_memory(memory,bytes,24,44100,400000,uint16_t((version+1)*100)))return 4;
    auto *decoder=static_cast<uint32_t *>(memory);
    printf("version=%u samples=%zu decoderSamples=%u bitrate=%d memory=%u\n",version,encoder.frames(),lhdcGetSampleSize(decoder),encoder.bitrate(),bytes);
    std::vector<float> input(encoder.frames()*2);
    std::vector<int32_t> output(encoder.frames()*4);
    std::vector<float> reference,decoded;
    size_t total=0,minBytes=99999,maxBytes=0;
    uint32_t random=73651;
    unsigned blocks=music.empty()?200:unsigned(std::min(size_t(2000),music.size()/2/encoder.frames()));
    for(unsigned b=0;b<blocks;b++) {
        for(size_t i=0;i<input.size()/2;i++) {
            double t=double(b*encoder.frames()+i)/44100;
            input[2*i]=float(.2*sin(2*3.141592653589793*440*t)+.05*sin(2*3.141592653589793*3127*t));
            input[2*i+1]=float(.18*sin(2*3.141592653589793*683*t));
            if(noise)for(unsigned c=0;c<2;c++) {
                random=random*1664525u+1013904223u;
                input[2*i+c]=float((double(random)/4294967296.-.5)*.8);
            }
            if(!music.empty())for(unsigned c=0;c<2;c++)input[2*i+c]=music[(b*encoder.frames()+i)*2+c];
        }
        reference.insert(reference.end(),input.begin(),input.end());
        auto frame=encoder.encode(input.data(),encoder.frames());
        if(b<3) {printf("frame %u len=%zu header=",b,frame.size());for(size_t j=0;j<std::min(size_t(16),frame.size());j++)printf("%02x ",frame[j]);puts("");}
        uint32_t n=lhdcDecodeProcess(decoder,reinterpret_cast<uint8_t *>(output.data()),frame.data(),uint32_t(frame.size()));
        if(n!=encoder.frames()*8) {fprintf(stderr,"decoder bytes=%u expected=%zu block=%u\n",n,encoder.frames()*8,b);return 5;}
        for(size_t i=0;i<n/4;i++)decoded.push_back(float(output[i])/8388608.f);
        total+=frame.size();minBytes=std::min(minBytes,frame.size());maxBytes=std::max(maxBytes,frame.size());
    }
    double best=-1000,bestGain=0;int bestDelay=0;
    for(int delay=0;delay<2048;delay++) {
        double xx=0,yy=0,xy=0;
        for(size_t i=4096;i+size_t(delay)*2<decoded.size();i++) {
            double x=reference[i-size_t(delay)*2],y=decoded[i];xx+=x*x;yy+=y*y;xy+=x*y;
        }
        double error=xx+yy-2*xy;
        double snr=10*log10(xx/std::max(error,1e-30));
        if(snr>best){best=snr;bestDelay=delay;bestGain=xy/xx;}
    }
    printf("frames=%u bytes=%zu min=%zu max=%zu bitrate=%.1f bestSNR=%.2f dB delay=%d gain=%.7f\n",blocks,total,minBytes,maxBytes,double(total)*8*44100/(blocks*encoder.frames()),best,bestDelay,bestGain);
    lhdcDestroy(decoder);free(memory);
    return best>(noise?18:30) && fabs(bestGain-1)<.1?0:6;
}
