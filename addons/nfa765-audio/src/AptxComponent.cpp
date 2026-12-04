#include "AptxComponent.h"
#include <CoreServices/CoreServices.h>
extern "C" {
#include "freeaptx.h"
}
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

AudioStreamBasicDescription NfaPcmFormat(double rate) {
    return {rate, kAudioFormatLinearPCM, kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked,
            6, 1, 6, 2, 24, 0};
}
AudioStreamBasicDescription NfaAptxFormat(double rate) {
    return {rate, kNfaAptxFormat, 0, 4, 4, 0, 2, 0, 0};
}
namespace {
constexpr UInt32 capacity = 262144;
struct Encoder {
    AudioComponentPlugInInterface api;
    AudioStreamBasicDescription input = NfaPcmFormat(44100);
    AudioStreamBasicDescription output = NfaAptxFormat(44100);
    aptx_context *context = nullptr;
    std::array<unsigned char, capacity> queue{};
    UInt32 used = 0;
    bool eof = false;
    bool flushed = false;
    ~Encoder() { if (context) aptx_finish(context); }
};
bool validRate(double rate) { return rate == 44100 || rate == 48000; }
bool equalFormat(const AudioStreamBasicDescription &a, const AudioStreamBasicDescription &b) {
    return a.mSampleRate == b.mSampleRate && a.mFormatID == b.mFormatID &&
           a.mFormatFlags == b.mFormatFlags && a.mBytesPerPacket == b.mBytesPerPacket &&
           a.mFramesPerPacket == b.mFramesPerPacket && a.mBytesPerFrame == b.mBytesPerFrame &&
           a.mChannelsPerFrame == b.mChannelsPerFrame && a.mBitsPerChannel == b.mBitsPerChannel;
}
OSStatus open(void *, AudioComponentInstance) { return noErr; }
OSStatus close(void *self) { delete static_cast<Encoder *>(self); return noErr; }
void trace(AudioCodecPropertyID id, const char *operation) {
    if (std::getenv("NFA_APTX_TRACE"))
        std::fprintf(stderr, "%s property '%c%c%c%c'\n", operation,
                     int(id >> 24), int((id >> 16) & 255), int((id >> 8) & 255), int(id & 255));
}
OSStatus get(void *self, AudioCodecPropertyID id, UInt32 *size, void *data) {
    trace(id,"get");
    if (!size) return paramErr;
    auto &e = *static_cast<Encoder *>(self);
    auto copy = [&](const void *value, UInt32 bytes) -> OSStatus {
        if (*size < bytes || (bytes && !data)) { *size = bytes; return kAudioCodecBadPropertySizeError; }
        if (bytes) std::memcpy(data, value, bytes);
        *size = bytes; return noErr;
    };
    auto integer = [&](UInt32 value) { return copy(&value, sizeof(value)); };
    const AudioValueRange rates[] = {{44100,44100},{48000,48000}};
    const AudioValueRange bits[] = {{352800,352800},{384000,384000}};
    const AudioChannelLayoutTag layout = kAudioChannelLayoutTag_Stereo;
    switch (id) {
        case kAudioCodecPropertySupportedInputFormats:
        case kAudioCodecPropertyInputFormatsForOutputFormat: {
            const AudioStreamBasicDescription v[] = {NfaPcmFormat(44100),NfaPcmFormat(48000)};
            return copy(v,sizeof(v));
        }
        case kAudioCodecPropertySupportedOutputFormats:
        case kAudioCodecPropertyOutputFormatsForInputFormat: {
            const AudioStreamBasicDescription v[] = {NfaAptxFormat(44100),NfaAptxFormat(48000)};
            return copy(v,sizeof(v));
        }
        case kAudioCodecPropertyCurrentInputFormat: return copy(&e.input,sizeof(e.input));
        case kAudioCodecPropertyCurrentOutputFormat: return copy(&e.output,sizeof(e.output));
        case kAudioCodecPropertyAvailableInputSampleRates:
        case kAudioCodecPropertyApplicableInputSampleRates:
        case kAudioCodecPropertyAvailableOutputSampleRates:
        case kAudioCodecPropertyApplicableOutputSampleRates: return copy(rates,sizeof(rates));
        case kAudioCodecPropertyCurrentInputSampleRate: return copy(&e.input.mSampleRate,sizeof(double));
        case kAudioCodecPropertyCurrentOutputSampleRate: return copy(&e.output.mSampleRate,sizeof(double));
        case kAudioCodecPropertyAvailableBitRateRange: return copy(bits,sizeof(bits));
        case kAudioCodecPropertyApplicableBitRateRange:
        case kAudioCodecPropertyRecommendedBitRateRange: {
            const AudioValueRange b = {e.output.mSampleRate*8,e.output.mSampleRate*8};
            return copy(&b,sizeof(b));
        }
        case kAudioCodecPropertyAvailableInputChannelLayoutTags:
        case kAudioCodecPropertyAvailableOutputChannelLayoutTags: return copy(&layout,sizeof(layout));
        case kAudioCodecPropertyCurrentInputChannelLayout:
        case kAudioCodecPropertyCurrentOutputChannelLayout: {
            const AudioChannelLayout channelLayout = {kAudioChannelLayoutTag_Stereo,0,0,{}};
            return copy(&channelLayout,offsetof(AudioChannelLayout,mChannelDescriptions));
        }
        case kAudioCodecPropertyAvailableNumberChannels: return integer(2);
        case kAudioCodecPropertyInputBufferSize: return integer(capacity);
        case kAudioCodecPropertyUsedInputBufferSize: return integer(e.used);
        case kAudioCodecPropertyIsInitialized: return integer(e.context != nullptr);
        case kAudioCodecPropertyPacketFrameSize: return integer(4);
        case kAudioCodecPropertyMinimumNumberInputPackets: return integer(4);
        case kAudioCodecPropertyMinimumNumberOutputPackets: return integer(1);
        case kAudioCodecPropertyMaximumPacketByteSize: return integer(4);
        case kAudioCodecPropertyHasVariablePacketByteSizes:
        case kAudioCodecPropertyDoesSampleRateConversion:
        // This property requests packet-dependency side metadata from CoreAudio;
        // it does not describe the codec's predictor history. aptX has no such metadata.
        case kAudioCodecPropertyEmploysDependentPackets: return integer(0);
        case kAudioCodecPropertyCurrentTargetBitRate: return integer(UInt32(e.output.mSampleRate)*8);
        case kAudioCodecPropertyBitRateControlMode: return integer(kAudioCodecBitRateControlMode_Constant);
        case kAudioCodecPropertyQualitySetting: return integer(kAudioCodecQuality_High);
        case kAudioCodecPropertyMagicCookie: *size = 0; return noErr;
        case kAudioCodecPropertyPrimeInfo: {
            const AudioCodecPrimeInfo prime = {90, 2}; return copy(&prime,sizeof(prime));
        }
        default: trace(id,"unknown get"); return kAudioCodecUnknownPropertyError;
    }
}
OSStatus info(void *self, AudioCodecPropertyID id, UInt32 *size, Boolean *writable) {
    std::array<unsigned char,512> dummy{};
    UInt32 n = UInt32(dummy.size());
    OSStatus status = get(self,id,&n,dummy.data());
    if (status) return status;
    if (size) *size = n;
    if (writable) *writable = id == kAudioCodecPropertyCurrentInputFormat || id == kAudioCodecPropertyCurrentOutputFormat;
    return noErr;
}
OSStatus set(void *self, AudioCodecPropertyID id, UInt32 size, const void *data) {
    trace(id,"set");
    auto &e = *static_cast<Encoder *>(self);
    if (e.context) return kAudioCodecStateError;
    if (id != kAudioCodecPropertyCurrentInputFormat && id != kAudioCodecPropertyCurrentOutputFormat) {
        trace(id,"unknown set"); return kAudioCodecUnknownPropertyError;
    }
    if (size != sizeof(AudioStreamBasicDescription) || !data) return kAudioCodecBadPropertySizeError;
    const auto &f = *static_cast<const AudioStreamBasicDescription *>(data);
    if (!validRate(f.mSampleRate) || !equalFormat(f,id == kAudioCodecPropertyCurrentInputFormat ? NfaPcmFormat(f.mSampleRate) : NfaAptxFormat(f.mSampleRate)))
        return kAudioCodecUnsupportedFormatError;
    (id == kAudioCodecPropertyCurrentInputFormat ? e.input : e.output) = f;
    return noErr;
}
OSStatus initialize(void *self, const AudioStreamBasicDescription *input,
                    const AudioStreamBasicDescription *output, const void *, UInt32 cookieSize) {
    if (std::getenv("NFA_APTX_TRACE")) std::fprintf(stderr,"initialize\n");
    auto &e = *static_cast<Encoder *>(self);
    if (e.context) return kAudioCodecStateError;
    if (cookieSize) return kAudioCodecUnsupportedFormatError;
    auto in = input ? *input : e.input;
    auto out = output ? *output : e.output;
    if (!validRate(in.mSampleRate) || !equalFormat(in,NfaPcmFormat(in.mSampleRate)) ||
        !equalFormat(out,NfaAptxFormat(in.mSampleRate))) return kAudioCodecUnsupportedFormatError;
    e.context = aptx_init(0);
    if (!e.context) return memFullErr;
    e.input = in; e.output = out; e.used = 0; e.eof = false; e.flushed = false;
    return noErr;
}
OSStatus uninitialize(void *self) {
    auto &e = *static_cast<Encoder *>(self);
    if (e.context) aptx_finish(e.context);
    e.context = nullptr; e.used = 0; e.eof = false; e.flushed = false;
    return noErr;
}
OSStatus reset(void *self) {
    auto &e = *static_cast<Encoder *>(self);
    if (!e.context) return kAudioCodecStateError;
    aptx_reset(e.context); e.used = 0; e.eof = false; e.flushed = false;
    return noErr;
}
OSStatus append(void *self, const void *input, UInt32 *bytes, UInt32 *packets,
                const AudioStreamPacketDescription *) {
    auto &e = *static_cast<Encoder *>(self);
    if (!bytes || !packets) return paramErr;
    if (!e.context) return kAudioCodecStateError;
    if (*bytes == 0) { e.eof = true; *packets = 0; return noErr; }
    if (e.eof || !input) return kAudioCodecStateError;
    const UInt32 count = std::min(*bytes,capacity-e.used);
    std::memcpy(e.queue.data()+e.used,input,count);
    e.used += count; *bytes = count; *packets = count/6;
    return noErr;
}
OSStatus produce(void *self, void *output, UInt32 *bytes, UInt32 *packets,
                 AudioStreamPacketDescription *descriptions, UInt32 *status) {
    auto &e = *static_cast<Encoder *>(self);
    if (!bytes || !packets || !status || (!output && *bytes)) return paramErr;
    if (!e.context) return kAudioCodecStateError;
    const UInt32 wanted = std::min(*packets,*bytes/4);
    size_t written = 0;
    const size_t consumed = aptx_encode(e.context,e.queue.data(),e.used,
                             static_cast<unsigned char *>(output),size_t(wanted)*4,&written);
    e.used -= UInt32(consumed);
    std::memmove(e.queue.data(),e.queue.data()+consumed,e.used);
    if (e.eof && e.used && e.used < 24 && written < size_t(wanted)*4) {
        // Only pad complete stereo sample frames; reject a truncated PCM sample.
        if (e.used % 6) return kAudioCodecBadDataError;
        std::fill(e.queue.begin()+e.used,e.queue.begin()+24,0);
        size_t tail = 0;
        aptx_encode(e.context,e.queue.data(),24,static_cast<unsigned char *>(output)+written,
                    size_t(wanted)*4-written,&tail);
        written += tail; e.used = 0;
    }
    if (e.eof && !e.used && !e.flushed && written < size_t(wanted)*4) {
        size_t tail = 0;
        e.flushed = aptx_encode_finish(e.context,static_cast<unsigned char *>(output)+written,
                                     size_t(wanted)*4-written,&tail) != 0;
        written += tail;
    }
    *bytes = UInt32(written); *packets = UInt32(written/4);
    for (UInt32 i=0;descriptions && i<*packets;++i) descriptions[i] = {SInt64(i)*4,4,4};
    *status = e.eof && e.flushed ? kAudioCodecProduceOutputPacketAtEOF :
              (e.used >= 24 ? kAudioCodecProduceOutputPacketSuccessHasMore :
              (*packets == wanted && wanted ? kAudioCodecProduceOutputPacketSuccess : kAudioCodecProduceOutputPacketNeedsMoreInputData));
    return noErr;
}
OSStatus appendList(void *self,const AudioBufferList *data,UInt32 *packets,
                     const AudioStreamPacketDescription *description,UInt32 *consumed) {
    if (std::getenv("NFA_APTX_TRACE")) std::fprintf(stderr,"appendList\n");
    if (!data || !packets || !consumed || data->mNumberBuffers != 1 || data->mBuffers[0].mNumberChannels != 2)
        return kAudioCodecUnsupportedFormatError;
    const UInt32 requested = std::min(*packets,data->mBuffers[0].mDataByteSize/6);
    auto &e = *static_cast<Encoder *>(self);
    // BufferList consumption is measured in whole PCM frames. Leave the final
    // partial frame's capacity unused rather than reporting a truncated frame.
    const UInt32 frames = std::min(requested,(capacity-e.used)/6);
    if(requested && !frames) { *packets = 0; *consumed = 0; return e.context ? noErr : kAudioCodecStateError; }
    UInt32 bytes = frames*6;
    const OSStatus status = append(self,data->mBuffers[0].mData,&bytes,packets,description);
    *consumed = bytes; return status;
}
OSStatus produceList(void *self,AudioBufferList *data,UInt32 *packets,
                      AudioStreamPacketDescription *description,UInt32 *status) {
    if (std::getenv("NFA_APTX_TRACE")) std::fprintf(stderr,"produceList\n");
    if (!data || data->mNumberBuffers != 1 || data->mBuffers[0].mNumberChannels != 2)
        return kAudioCodecUnsupportedFormatError;
    return produce(self,data->mBuffers[0].mData,&data->mBuffers[0].mDataByteSize,packets,description,status);
}
AudioComponentMethod lookup(SInt16 selector) {
    if (std::getenv("NFA_APTX_TRACE")) std::fprintf(stderr,"lookup selector 0x%x\n",unsigned(selector));
    switch (selector) {
        case kAudioCodecGetPropertyInfoSelect: return reinterpret_cast<AudioComponentMethod>(info);
        case kAudioCodecGetPropertySelect: return reinterpret_cast<AudioComponentMethod>(get);
        case kAudioCodecSetPropertySelect: return reinterpret_cast<AudioComponentMethod>(set);
        case kAudioCodecInitializeSelect: return reinterpret_cast<AudioComponentMethod>(initialize);
        case kAudioCodecUninitializeSelect: return reinterpret_cast<AudioComponentMethod>(uninitialize);
        case kAudioCodecAppendInputDataSelect: return reinterpret_cast<AudioComponentMethod>(append);
        case kAudioCodecProduceOutputDataSelect: return reinterpret_cast<AudioComponentMethod>(produce);
        case kAudioCodecResetSelect: return reinterpret_cast<AudioComponentMethod>(reset);
        case kAudioCodecAppendInputBufferListSelect: return reinterpret_cast<AudioComponentMethod>(appendList);
        case kAudioCodecProduceOutputBufferListSelect: return reinterpret_cast<AudioComponentMethod>(produceList);
        default: return nullptr;
    }
}
}
extern "C" AudioComponentPlugInInterface *NfaAptxEncoderFactory(const AudioComponentDescription *description) {
    if (!description || description->componentType != kAudioEncoderComponentType ||
        description->componentSubType != kNfaAptxFormat || description->componentManufacturer != kNfaAptxManufacturer) return nullptr;
    auto *e = new(std::nothrow) Encoder;
    if (!e) return nullptr;
    e->api = {open,close,lookup,nullptr};
    return &e->api;
}
extern "C" AudioComponent NfaRegisterAptxEncoder() {
    const AudioComponentDescription description = {kAudioEncoderComponentType,kNfaAptxFormat,kNfaAptxManufacturer,0,0};
    return AudioComponentRegister(&description,CFSTR("NFA765: Experimental aptX Classic Encoder"),0x00010000,NfaAptxEncoderFactory);
}
