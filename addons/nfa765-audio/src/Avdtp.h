#pragma once
#include <array>
#include <cstdint>
#include <cstddef>
#include <stdexcept>
#include <vector>

namespace nfa {
using Bytes = std::vector<uint8_t>;
struct Endpoint { uint8_t seid; bool inUse; bool sink; uint8_t mediaType; };
struct AptxCaps { uint8_t rates; uint8_t modes; bool delayReporting; };
struct AptxConfiguration { unsigned rate; uint8_t value; bool delayReporting; };

// Payloads are AVDTP service capabilities, excluding the signaling header.
std::vector<Endpoint> parseEndpoints(const Bytes &payload);
bool parseAptxCaps(const Bytes &payload,AptxCaps &caps);
AptxConfiguration chooseAptx(const AptxCaps &caps,unsigned preferredRate=44100);
Bytes configurationPayload(uint8_t remoteSeid,uint8_t localSeid,const AptxConfiguration &config);
Bytes signal(uint8_t label,uint8_t messageType,uint8_t id,const Bytes &payload={});
Bytes acceptedPayload(const Bytes &packet,uint8_t label,uint8_t id);
enum class SourceAction { None, Start, Suspend, Close };
struct SourceReply { Bytes packet; SourceAction action=SourceAction::None; };
// Local source is SEID 1; remote sink SEIDs must never be accepted here.
SourceReply sourceCommand(const Bytes &packet,bool configured,bool active,
                          const Bytes &sourceCaps={},const Bytes &sourceConfig={});
// Classic aptX uses raw, whole four-byte codec frames; no AAC LATM/SBC/RTP header.
std::vector<Bytes> packetizeClassic(const Bytes &encoded,size_t mtu);
}
