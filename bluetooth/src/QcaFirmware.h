// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace nfa765bt {

constexpr uint16_t kUsbVendor = 0x0489;
constexpr uint16_t kUsbProduct = 0xe0e1;
constexpr uint8_t kRequestDownload = 0x01;
constexpr uint8_t kRequestStatus = 0x05;
constexpr uint8_t kRequestTargetVersion = 0x09;
constexpr uint8_t kStatusSyscfgUpdated = 0x40;
constexpr uint8_t kStatusPatchUpdated = 0x80;
constexpr size_t kDfuPacketLength = 4096;
constexpr uint32_t kRamVersion20Gf = 0x400c1200;
constexpr uint32_t kRamVersion21Gf = 0x400c1211;

struct __attribute__((packed)) QcaVersion {
    uint32_t romVersion;
    uint32_t patchVersion;
    uint32_t ramVersion;
    uint8_t chipId;
    uint8_t platformId;
    uint16_t flag;
    uint8_t reserved[4];
};

static_assert(sizeof(QcaVersion) == 20, "Linux qca_version ABI");

struct DeviceInfo {
    uint32_t romVersion;
    uint8_t rampatchHeader;
    uint8_t nvmHeader;
    uint8_t versionOffset;
};

constexpr DeviceInfo kDevices[] = {
    {0x00130100, 40, 4, 16},
    {0x00130200, 40, 4, 16},
    {0x00130201, 40, 4, 16},
};

inline const DeviceInfo *deviceInfo(uint32_t romVersion) {
    for (size_t i = 0; i < sizeof(kDevices) / sizeof(kDevices[0]); ++i)
        if (kDevices[i].romVersion == romVersion)
            return &kDevices[i];
    return nullptr;
}

inline uint16_t readLe16(const uint8_t *p) {
    return static_cast<uint16_t>(p[0]) |
           static_cast<uint16_t>(static_cast<uint16_t>(p[1]) << 8);
}

inline uint32_t readLe32(const uint8_t *p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

inline uint16_t boardId(const QcaVersion &version) {
    // Linux only treats chip/platform as a board id when the high flag byte is 0x80.
    if (((version.flag >> 8) & 0xff) != 0x80)
        return 0;
    const uint16_t id = static_cast<uint16_t>(version.chipId << 8) |
                        version.platformId;
    return id == 0xffff ? 0 : id;
}

inline bool isGfRam(uint32_t ramVersion) {
    return ramVersion == kRamVersion20Gf || ramVersion == kRamVersion21Gf;
}

enum class FirmwareKind : uint8_t { Rampatch = 1, Nvm = 2 };

struct FirmwareView {
    const uint8_t *data;
    size_t size;
    const char *name;
    FirmwareKind kind;
    uint32_t romVersion;
    uint16_t board;
    bool gf;
    bool lehp;
};

inline bool validTlv(const FirmwareView &fw) {
    if (!fw.data || fw.size < 4)
        return false;
    const uint32_t typeLength = readLe32(fw.data);
    const uint8_t type = static_cast<uint8_t>(typeLength & 0xff);
    const uint32_t length = typeLength >> 8;
    return type == static_cast<uint8_t>(fw.kind) &&
           static_cast<size_t>(length) == fw.size - 4;
}

inline bool validRampatch(const FirmwareView &fw, const QcaVersion &controller,
                          const DeviceInfo &info, uint16_t *patchVersion = nullptr) {
    if (fw.kind != FirmwareKind::Rampatch || !validTlv(fw) ||
        fw.size < static_cast<size_t>(info.versionOffset) + 6)
        return false;
    const uint8_t *v = fw.data + info.versionOffset;
    const uint32_t rom = (static_cast<uint32_t>(readLe16(v)) << 16) |
                         readLe16(v + 2);
    const uint16_t patch = readLe16(v + 4);
    if (patchVersion)
        *patchVersion = patch;
    return rom == controller.romVersion && patch > controller.patchVersion;
}

inline const FirmwareView *selectRampatch(const FirmwareView *items, size_t count,
                                           const QcaVersion &version) {
    const DeviceInfo *info = deviceInfo(version.romVersion);
    if (!info)
        return nullptr;
    for (size_t i = 0; i < count; ++i)
        if (items[i].kind == FirmwareKind::Rampatch &&
            items[i].romVersion == version.romVersion &&
            validRampatch(items[i], version, *info))
            return &items[i];
    return nullptr;
}

inline const FirmwareView *selectNvm(const FirmwareView *items, size_t count,
                                      const QcaVersion &version, bool preferLehp) {
    const bool gf = isGfRam(version.ramVersion);
    const uint16_t wantedBoard = boardId(version);
    const FirmwareView *generic = nullptr;
    for (size_t i = 0; i < count; ++i) {
        const FirmwareView &fw = items[i];
        if (fw.kind != FirmwareKind::Nvm || fw.romVersion != version.romVersion ||
            fw.gf != gf || fw.lehp != preferLehp || !validTlv(fw))
            continue;
        if (wantedBoard && fw.board == wantedBoard)
            return &fw;
        if (fw.board == 0)
            generic = &fw;
    }
    return generic;
}

} // namespace nfa765bt
