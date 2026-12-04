#include "AptxComponent.h"
extern "C" {
#include "freeaptx.h"
}
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

static void require(bool ok, const char *message) {
    if (!ok) { std::fprintf(stderr,"FAIL: %s\n",message); std::exit(1); }
}
static void check(OSStatus status, const char *message) {
    if (status) { std::fprintf(stderr,"FAIL: %s: %d / 0x%x\n",message,int(status),unsigned(status)); std::exit(1); }
}
static std::vector<unsigned char> signal(unsigned rate, unsigned seconds) {
    std::vector<unsigned char> pcm(size_t(rate)*seconds*6);
    for (size_t i=0;i<pcm.size()/6;i++) for (unsigned c=0;c<2;c++) {
        // Independent channels detect swaps and sample byte-order errors.
        int32_t value = int32_t(std::sin(double(i)*2*3.141592653589793*(c?997:440)/rate)*0x3fffff);
        uint32_t bits = uint32_t(value);
        for (unsigned b=0;b<3;b++) pcm[i*6+c*3+b] = (bits>>(b*8))&255;
    }
    return pcm;
}
static std::vector<unsigned char> reference(const std::vector<unsigned char> &pcm) {
    auto *ctx = aptx_init(0); require(ctx,"reference allocation");
    std::vector<unsigned char> result(pcm.size()/6+128);
    size_t written=0,tail=0;
    require(aptx_encode(ctx,pcm.data(),pcm.size(),result.data(),result.size(),&written)==pcm.size(),"reference consumes all input");
    require(aptx_encode_finish(ctx,result.data()+written,result.size()-written,&tail),"reference EOF flush");
    aptx_finish(ctx);result.resize(written+tail);return result;
}
static void direct(AudioComponent component,unsigned rate) {
    AudioComponentInstance instance=nullptr;
    check(AudioComponentInstanceNew(component,&instance),"create component");
    auto in=NfaPcmFormat(rate),out=NfaAptxFormat(rate);
    check(AudioCodecInitialize(instance,&in,&out,nullptr,0),"initialize component");
    std::array<unsigned char,512> encoded{};
    UInt32 bytes=4,packets=1,status=0;
    check(AudioCodecProduceOutputPackets(instance,encoded.data(),&bytes,&packets,nullptr,&status),"empty input");
    require(bytes==0 && packets==0 && status==kAudioCodecProduceOutputPacketNeedsMoreInputData,"empty encoder reports input needed");
    auto pcm=signal(rate,1),expected=reference(pcm);
    std::vector<unsigned char> result;
    size_t position=0;
    // Deliberately split packed PCM across sample and four-frame boundaries.
    const size_t chunks[]={1,5,17,4093,6144,127};
    unsigned index=0;
    while(position<pcm.size()) {
        bytes=UInt32(std::min(chunks[index++%6],pcm.size()-position));packets=bytes/6;
        UInt32 requested=bytes;
        check(AudioCodecAppendInputData(instance,pcm.data()+position,&bytes,&packets,nullptr),"append fragmented PCM");
        require(bytes==requested,"input accepted");position+=bytes;
        do {
            bytes=UInt32(encoded.size());packets=UInt32(encoded.size()/4);
            check(AudioCodecProduceOutputPackets(instance,encoded.data(),&bytes,&packets,nullptr,&status),"produce fragmented stream");
            require(bytes==packets*4,"fixed 4-byte aptX packets");
            result.insert(result.end(),encoded.begin(),encoded.begin()+bytes);
        } while(status==kAudioCodecProduceOutputPacketSuccessHasMore);
    }
    bytes=packets=0;
    check(AudioCodecAppendInputData(instance,pcm.data(),&bytes,&packets,nullptr),"signal EOF");
    for(unsigned guard=0;guard<100;guard++) {
        bytes=4;packets=1; // Exercise multi-call latency drain.
        check(AudioCodecProduceOutputPackets(instance,encoded.data(),&bytes,&packets,nullptr,&status),"drain EOF");
        result.insert(result.end(),encoded.begin(),encoded.begin()+bytes);
        if(status==kAudioCodecProduceOutputPacketAtEOF) break;
        require(guard<99,"EOF drain terminates");
    }
    require(result==expected,"fragmented component output matches backend bit-for-bit including EOF");
    check(AudioCodecReset(instance),"reset");
    bytes=24;packets=4;
    check(AudioCodecAppendInputData(instance,pcm.data(),&bytes,&packets,nullptr),"append after reset");
    bytes=4;packets=1;
    check(AudioCodecProduceOutputPackets(instance,encoded.data(),&bytes,&packets,nullptr,&status),"produce after reset");
    require(std::equal(encoded.begin(),encoded.begin()+4,expected.begin()),"reset restores predictor state");
    check(AudioCodecUninitialize(instance),"uninitialize");
    in=NfaPcmFormat(96000);out=NfaAptxFormat(96000);
    require(AudioCodecInitialize(instance,&in,&out,nullptr,0)==kAudioCodecUnsupportedFormatError,"reject unsupported sample rate");
    check(AudioComponentInstanceDispose(instance),"dispose component");
    std::printf("PASS AudioCodec fragmented input/reset/EOF at %u Hz: %zu bytes\n",rate,result.size());
}
struct Input { const std::vector<unsigned char> &pcm; size_t offset=0; };
static OSStatus provide(AudioConverterRef,UInt32 *packets,AudioBufferList *data,
                        AudioStreamPacketDescription **,void *context) {
    auto &input=*static_cast<Input *>(context);
    size_t count=std::min(size_t(*packets),(input.pcm.size()-input.offset)/6);
    data->mNumberBuffers=1;
    data->mBuffers[0]={2,UInt32(count*6),const_cast<unsigned char *>(input.pcm.data()+input.offset)};
    input.offset+=count*6;*packets=UInt32(count);return noErr;
}
static void converter(unsigned rate) {
    auto in=NfaPcmFormat(rate),out=NfaAptxFormat(rate);
    AudioConverterRef converter=nullptr;
    // Same system entry point used by BTAudioHALPlugin, confined to this process.
    check(AudioConverterNew(&in,&out,&converter),"AudioConverterNew for aptx");
    auto pcm=signal(rate,1),expected=reference(pcm);Input input{pcm};
    std::vector<unsigned char> result;
    for(unsigned guard=0;guard<10000;guard++) {
        std::array<unsigned char,1024> bytes{};
        AudioBufferList data={1,{{2,UInt32(bytes.size()),bytes.data()}}};
        UInt32 packets=UInt32(bytes.size()/4);
        check(AudioConverterFillComplexBuffer(converter,provide,&input,&packets,&data,nullptr),"AudioConverterFillComplexBuffer");
        result.insert(result.end(),bytes.begin(),bytes.begin()+data.mBuffers[0].mDataByteSize);
        if(!packets) break;
        require(guard<9999,"converter drain terminates");
    }
    require(result==expected,"AudioConverter output matches aptX reference including EOF");
    check(AudioConverterDispose(converter),"dispose converter");
    std::printf("PASS AudioConverterNew/FillComplexBuffer at %u Hz: %zu bytes\n",rate,result.size());
}
static void boundaries(AudioComponent component) {
    AudioComponentInstance instance=nullptr;
    check(AudioComponentInstanceNew(component,&instance),"create boundary encoder");
    auto in=NfaPcmFormat(44100),out=NfaAptxFormat(44100);
    check(AudioCodecInitialize(instance,&in,&out,nullptr,0),"initialize boundary encoder");
    for(unsigned frames=0;frames<12;frames++) {
        check(AudioCodecReset(instance),"reset short stream");
        auto pcm=signal(44100,1);pcm.resize(frames*6);
        UInt32 bytes=UInt32(pcm.size()),packets=frames,status=0;
        if(bytes)check(AudioCodecAppendInputData(instance,pcm.data(),&bytes,&packets,nullptr),"short input");
        bytes=packets=0;
        const unsigned char eofSentinel=0;
        check(AudioCodecAppendInputData(instance,&eofSentinel,&bytes,&packets,nullptr),"short EOF");
        std::vector<unsigned char> actual;
        for(unsigned guard=0;guard<40;guard++) {
            std::array<unsigned char,4> buffer{};bytes=4;packets=1;
            check(AudioCodecProduceOutputPackets(instance,buffer.data(),&bytes,&packets,nullptr,&status),"short drain");
            actual.insert(actual.end(),buffer.begin(),buffer.begin()+bytes);
            if(status==kAudioCodecProduceOutputPacketAtEOF)break;
            require(guard<39,"short drain terminates");
        }
        pcm.resize(((frames+3)/4)*24,0);
        require(actual==reference(pcm),"short stream pads complete PCM frames only");
    }
    check(AudioCodecReset(instance),"reset saturation");
    std::vector<unsigned char> pcm(300000,0);
    AudioBufferList data={1,{{2,UInt32(pcm.size()),pcm.data()}}};
    UInt32 packets=50000,consumed=0;
    check(AudioCodecAppendInputBufferList(instance,&data,&packets,nullptr,&consumed),"fill queue");
    require(packets==43690 && consumed==262140,"BufferList accepts only whole frames at capacity");
    packets=1;data.mBuffers[0].mDataByteSize=6;
    check(AudioCodecAppendInputBufferList(instance,&data,&packets,nullptr,&consumed),"queue backpressure");
    require(!packets && !consumed,"full queue reports backpressure");
    unsigned char encoded[4]{};UInt32 bytes=4,status=0;packets=1;
    check(AudioCodecProduceOutputPackets(instance,encoded,&bytes,&packets,nullptr,&status),"drain saturated queue");
    packets=1;
    check(AudioCodecAppendInputBufferList(instance,&data,&packets,nullptr,&consumed),"resume after backpressure");
    require(packets==1 && consumed==6,"backpressure does not accidentally mark EOF");
    check(AudioCodecReset(instance),"reset malformed PCM");
    bytes=1;packets=0;
    check(AudioCodecAppendInputData(instance,pcm.data(),&bytes,&packets,nullptr),"append incomplete PCM sample");
    bytes=packets=0;
    check(AudioCodecAppendInputData(instance,pcm.data(),&bytes,&packets,nullptr),"incomplete sample EOF");
    bytes=4;packets=1;
    require(AudioCodecProduceOutputPackets(instance,encoded,&bytes,&packets,nullptr,&status)==kAudioCodecBadDataError,
            "reject truncated PCM sample at EOF");
    check(AudioComponentInstanceDispose(instance),"dispose boundary encoder");
    puts("PASS short PCM tails, bounded queue and BufferList backpressure");
}
int main() {
    AudioComponent component=NfaRegisterAptxEncoder();require(component,"register encoder");
    direct(component,44100);direct(component,48000);
    converter(44100);converter(48000);
    boundaries(component);
    return 0;
}
