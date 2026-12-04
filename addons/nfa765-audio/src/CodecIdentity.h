#pragma once
#ifdef NFA_CODEC_LHDC
#ifndef NFA_APTX_BRIDGE_NAME
#define NFA_APTX_BRIDGE_NAME "/org.nfa765.lhdc.audio.v2"
#endif
#define NFA_DEVICE_UID "org.nfa765.lhdc.001B66AEA6FA"
#define NFA_DEVICE_NAME "IE 80S BT · LHDC"
#define NFA_MODEL_UID "org.nfa765.lhdc.v2"
#define NFA_BUNDLE_ID "org.nfa765.lhdc.audio"
#define NFA_MANUFACTURER "NFA765 LHDC"
#define NFA_AUDIO_FACTORY NfaLhdcAudioFactory
#define NFA_CODEC_LABEL "LHDC"
#else
#define NFA_DEVICE_UID "org.nfa765.aptx.001B66AEA6FA"
#define NFA_DEVICE_NAME "IE 80S BT · aptX"
#define NFA_MODEL_UID "org.nfa765.aptx.classic"
#define NFA_BUNDLE_ID "org.nfa765.aptx.audio"
#define NFA_MANUFACTURER "NFA765 aptX"
#define NFA_AUDIO_FACTORY NfaAptxAudioFactory
#define NFA_CODEC_LABEL "aptX"
#endif
