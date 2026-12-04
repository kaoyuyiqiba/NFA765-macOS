#pragma once
#include <AudioToolbox/AudioToolbox.h>
#include <AudioToolbox/AudioCodec.h>

// Process-local experimental component; does not replace an Apple component.
constexpr AudioFormatID kNfaAptxFormat = 'aptx';
constexpr OSType kNfaAptxManufacturer = 'NFA7';
extern "C" AudioComponentPlugInInterface *NfaAptxEncoderFactory(const AudioComponentDescription *);
extern "C" AudioComponent NfaRegisterAptxEncoder();
AudioStreamBasicDescription NfaPcmFormat(double rate);
AudioStreamBasicDescription NfaAptxFormat(double rate);
