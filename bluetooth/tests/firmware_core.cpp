#include "QcaFirmware.h"

#include <cassert>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace nfa765bt;

static std::vector<uint8_t> load(const std::string &path) {
    std::ifstream stream(path, std::ios::binary);
    assert(stream.good());
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

static FirmwareView view(const std::vector<uint8_t> &bytes, const char *name,
                         FirmwareKind kind, uint32_t rom, uint16_t board = 0,
                         bool gf = false, bool lehp = false) {
    return {bytes.data(), bytes.size(), name, kind, rom, board, gf, lehp};
}

int main(int argc, char **argv) {
    assert(argc == 2);
    const std::string root = argv[1];
    auto patch20 = load(root + "/AthrBT_0x00130200.dfu");
    auto patch21 = load(root + "/AthrBT_0x00130201.dfu");
    auto nvm21 = load(root + "/ramps_0x00130201.dfu");
    auto nvm21Board = load(root + "/ramps_0x00130201_010a.dfu");
    auto nvm21Gf = load(root + "/ramps_0x00130201_gf.dfu");
    auto nvm21GfBoard = load(root + "/ramps_0x00130201_gf_010a.dfu");
    auto nvm21GfLehp = load(root + "/ramps_0x00130201_gf_010a_LEHP.dfu");

    FirmwareView patchItems[] = {
        view(patch20, "patch20", FirmwareKind::Rampatch, 0x00130200),
        view(patch21, "patch21", FirmwareKind::Rampatch, 0x00130201),
    };
    QcaVersion controller {0x00130201, 0, kRamVersion21Gf, 1, 0x0a, 0x8000, {}};
    const DeviceInfo *info = deviceInfo(controller.romVersion);
    assert(info && info->rampatchHeader == 40 && info->nvmHeader == 4);
    assert(validTlv(patchItems[1]));
    uint16_t patchVersion = 0;
    assert(validRampatch(patchItems[1], controller, *info, &patchVersion));
    assert(patchVersion != 0);
    assert(selectRampatch(patchItems, 2, controller) == &patchItems[1]);
    controller.patchVersion = patchVersion;
    assert(selectRampatch(patchItems, 2, controller) == nullptr); // Never downgrade/reflash equal.

    FirmwareView nvmItems[] = {
        view(nvm21, "base", FirmwareKind::Nvm, 0x00130201),
        view(nvm21Board, "board", FirmwareKind::Nvm, 0x00130201, 0x010a),
        view(nvm21Gf, "gf", FirmwareKind::Nvm, 0x00130201, 0, true),
        view(nvm21GfBoard, "gf-board", FirmwareKind::Nvm, 0x00130201, 0x010a, true),
        view(nvm21GfLehp, "gf-board-lehp", FirmwareKind::Nvm, 0x00130201,
             0x010a, true, true),
    };
    controller.patchVersion = 0;
    assert(boardId(controller) == 0x010a);
    assert(selectNvm(nvmItems, 5, controller, false) == &nvmItems[3]);
    assert(selectNvm(nvmItems, 5, controller, true) == &nvmItems[4]);
    controller.flag = 0;
    assert(boardId(controller) == 0);
    assert(selectNvm(nvmItems, 5, controller, false) == &nvmItems[2]);

    auto broken = patchItems[1];
    broken.size--;
    assert(!validTlv(broken));
    return 0;
}
