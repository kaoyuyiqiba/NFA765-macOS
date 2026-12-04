// SPDX-License-Identifier: GPL-2.0-only
// Qualcomm WCN6855 USB firmware loader. The Apple Bluetooth stack owns HCI after this exits.

#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/usb/IOUSBHostDevice.h>
#include <IOKit/usb/IOUSBHostInterface.h>
#include <IOKit/usb/IOUSBHostPipe.h>
#include <IOKit/usb/USB.h>
#include <libkern/OSByteOrder.h>
#include <pexpert/pexpert.h>

#include "EmbeddedFirmware.h"

#define NFA_BT_VERSION "0.1.0"

class Nfa765Bluetooth : public IOService {
    OSDeclareDefaultStructors(Nfa765Bluetooth)

    IOUSBHostDevice *device_ {nullptr};
    IOUSBHostInterface *interface_ {nullptr};
    IOUSBHostPipe *bulkOut_ {nullptr};
    bool debug_ {false};

    void publishStage(const char *stage);
    bool configureDevice();
    bool readVendor(uint8_t request, void *data, uint16_t size);
    bool readVersion(nfa765bt::QcaVersion &version);
    bool readStatus(uint8_t &status);
    bool sendHeader(const uint8_t *data, uint16_t size);
    bool sendBulk(const uint8_t *data, size_t size);
    bool download(const nfa765bt::FirmwareView &firmware, uint8_t headerSize);
    bool initializeController();
    void releaseUsb();

public:
    IOService *probe(IOService *provider, SInt32 *score) override;
    bool start(IOService *provider) override;
    void stop(IOService *provider) override;
};

OSDefineMetaClassAndStructors(Nfa765Bluetooth, IOService)

#define BTLOG(fmt, ...) IOLog("Nfa765Bluetooth " NFA_BT_VERSION ": " fmt "\n", ##__VA_ARGS__)
#define BTDEBUG(fmt, ...) do { if (debug_) BTLOG(fmt, ##__VA_ARGS__); } while (0)

void Nfa765Bluetooth::publishStage(const char *stage) {
    setProperty("Nfa765BluetoothStage", stage);
    BTDEBUG("stage=%s", stage);
}

IOService *Nfa765Bluetooth::probe(IOService *provider, SInt32 *score) {
    auto device = OSDynamicCast(IOUSBHostDevice, provider);
    if (!device || !device->getDeviceDescriptor())
        return nullptr;
    const auto *descriptor = device->getDeviceDescriptor();
    if (USBToHost16(descriptor->idVendor) != nfa765bt::kUsbVendor ||
        USBToHost16(descriptor->idProduct) != nfa765bt::kUsbProduct)
        return nullptr;
    if (score)
        *score = 5000;
    return IOService::probe(provider, score);
}

bool Nfa765Bluetooth::configureDevice() {
    const auto *descriptor = device_->getDeviceDescriptor();
    if (!descriptor || descriptor->bNumConfigurations == 0)
        return false;

    const auto *configuration = device_->getConfigurationDescriptor(0);
    if (!configuration)
        return false;

    uint8_t current = 0;
    uint32_t transferred = 0;
    StandardUSB::DeviceRequest request {};
    request.bmRequestType = makeDeviceRequestbmRequestType(
        kRequestDirectionIn, kRequestTypeStandard, kRequestRecipientDevice);
    request.bRequest = kDeviceRequestGetConfiguration;
    request.wLength = sizeof(current);
    IOReturn result = device_->deviceRequest(this, request, &current, transferred,
                                               kUSBHostStandardRequestCompletionTimeout);
    if (result != kIOReturnSuccess)
        return false;
    if (current == 0) {
        result = device_->setConfiguration(configuration->bConfigurationValue, true);
        if (result != kIOReturnSuccess)
            return false;
    }

    OSIterator *iterator = device_->getChildIterator(gIOServicePlane);
    if (!iterator)
        return false;
    while (OSObject *candidate = iterator->getNextObject()) {
        auto usbInterface = OSDynamicCast(IOUSBHostInterface, candidate);
        if (!usbInterface || !usbInterface->getInterfaceDescriptor())
            continue;
        const auto *id = usbInterface->getInterfaceDescriptor();
        if (id->bInterfaceClass == 0xe0 && id->bInterfaceSubClass == 0x01 &&
            id->bInterfaceProtocol == 0x01) {
            interface_ = usbInterface;
            interface_->retain();
            break;
        }
    }
    iterator->release();
    if (!interface_ || !interface_->open(this))
        return false;

    bulkOut_ = interface_->copyPipe(0x02);
    return bulkOut_ != nullptr;
}

bool Nfa765Bluetooth::readVendor(uint8_t vendorRequest, void *data, uint16_t size) {
    StandardUSB::DeviceRequest request {};
    request.bmRequestType = makeDeviceRequestbmRequestType(
        kRequestDirectionIn, kRequestTypeVendor, kRequestRecipientDevice);
    request.bRequest = vendorRequest;
    request.wLength = size;
    uint32_t transferred = 0;
    const IOReturn result = device_->deviceRequest(this, request, data, transferred,
                                                     kUSBHostStandardRequestCompletionTimeout);
    return result == kIOReturnSuccess && transferred == size;
}

bool Nfa765Bluetooth::readVersion(nfa765bt::QcaVersion &version) {
    nfa765bt::QcaVersion wire {};
    if (!readVendor(nfa765bt::kRequestTargetVersion, &wire, sizeof(wire)))
        return false;
    version = wire;
    version.romVersion = OSSwapLittleToHostInt32(wire.romVersion);
    version.patchVersion = OSSwapLittleToHostInt32(wire.patchVersion);
    version.ramVersion = OSSwapLittleToHostInt32(wire.ramVersion);
    version.flag = OSSwapLittleToHostInt16(wire.flag);
    return true;
}

bool Nfa765Bluetooth::readStatus(uint8_t &status) {
    status = 0;
    return readVendor(nfa765bt::kRequestStatus, &status, sizeof(status));
}

bool Nfa765Bluetooth::sendHeader(const uint8_t *data, uint16_t size) {
    StandardUSB::DeviceRequest request {};
    request.bmRequestType = makeDeviceRequestbmRequestType(
        kRequestDirectionOut, kRequestTypeVendor, kRequestRecipientDevice);
    request.bRequest = nfa765bt::kRequestDownload;
    request.wLength = size;
    uint32_t transferred = 0;
    const IOReturn result = device_->deviceRequest(this, request,
        const_cast<uint8_t *>(data), transferred, kUSBHostStandardRequestCompletionTimeout);
    return result == kIOReturnSuccess && transferred == size;
}

bool Nfa765Bluetooth::sendBulk(const uint8_t *data, size_t size) {
    size_t offset = 0;
    while (offset < size) {
        const size_t amount = (size - offset > nfa765bt::kDfuPacketLength)
                                ? nfa765bt::kDfuPacketLength : size - offset;
        auto memory = IOMemoryDescriptor::withAddress(
            const_cast<uint8_t *>(data + offset), amount, kIODirectionOut);
        if (!memory)
            return false;
        IOReturn result = memory->prepare(kIODirectionOut);
        uint32_t transferred = 0;
        if (result == kIOReturnSuccess)
            result = bulkOut_->io(memory, static_cast<uint32_t>(amount), transferred, 3000);
        const IOReturn completeResult = memory->complete(kIODirectionOut);
        memory->release();
        if (result != kIOReturnSuccess || completeResult != kIOReturnSuccess ||
            transferred != amount)
            return false;
        offset += amount;
    }
    return true;
}

bool Nfa765Bluetooth::download(const nfa765bt::FirmwareView &firmware,
                               uint8_t headerSize) {
    if (!nfa765bt::validTlv(firmware) || firmware.size < headerSize)
        return false;
    BTLOG("upload %s (%llu bytes, header %u)", firmware.name,
          static_cast<unsigned long long>(firmware.size), headerSize);
    if (!sendHeader(firmware.data, headerSize))
        return false;
    IOSleep(20); // Linux: endpoint 2 needs time to switch from ACL to DFU.
    return sendBulk(firmware.data + headerSize, firmware.size - headerSize);
}

bool Nfa765Bluetooth::initializeController() {
    nfa765bt::QcaVersion version {};
    uint8_t status = 0;
    if (!readVersion(version) || !readStatus(status)) {
        publishStage("target-query-failed");
        return false;
    }

    setProperty("QcaRomVersion", version.romVersion, 32);
    setProperty("QcaPatchVersion", version.patchVersion, 32);
    setProperty("QcaRamVersion", version.ramVersion, 32);
    setProperty("QcaBoardId", nfa765bt::boardId(version), 16);
    setProperty("QcaFirmwareStatusBefore", status, 8);
    BTLOG("target rom=%08x patch=%08x ram=%08x board=%04x status=%02x",
          version.romVersion, version.patchVersion, version.ramVersion,
          nfa765bt::boardId(version), status);

    const nfa765bt::DeviceInfo *info = nfa765bt::deviceInfo(version.romVersion);
    if (!info) {
        publishStage("unsupported-rom");
        return false;
    }

    if (!(status & nfa765bt::kStatusPatchUpdated)) {
        const auto *patch = nfa765bt::selectRampatch(
            nfa765bt::gFirmware, nfa765bt::gFirmwareCount, version);
        if (!patch || !download(*patch, info->rampatchHeader)) {
            publishStage("rampatch-failed");
            return false;
        }
    }

    if (!readVersion(version)) {
        publishStage("post-patch-query-failed");
        return false;
    }

    int useLehp = 0;
    const bool preferLehp = PE_parse_boot_argn("-nfa765btlehp", &useLehp,
                                                sizeof(useLehp));
    if (!(status & nfa765bt::kStatusSyscfgUpdated)) {
        const auto *nvm = nfa765bt::selectNvm(
            nfa765bt::gFirmware, nfa765bt::gFirmwareCount, version, preferLehp);
        if (!nvm || !download(*nvm, info->nvmHeader)) {
            publishStage("nvm-failed");
            return false;
        }
        setProperty("QcaSelectedNvm", nvm->name);
        if (version.romVersion >= 0x00130201)
            IOSleep(100);
    }

    // Re-query is diagnostic only because WCN6855 2.1 may reset after NVM.
    nfa765bt::QcaVersion finalVersion {};
    uint8_t finalStatus = 0;
    if (readVersion(finalVersion)) {
        setProperty("QcaPatchVersionAfter", finalVersion.patchVersion, 32);
        setProperty("QcaRamVersionAfter", finalVersion.ramVersion, 32);
    }
    if (readStatus(finalStatus))
        setProperty("QcaFirmwareStatusAfter", finalStatus, 8);
    publishStage("native-handoff-ready");
    return true;
}

void Nfa765Bluetooth::releaseUsb() {
    if (bulkOut_) {
        bulkOut_->abort();
        bulkOut_->release();
        bulkOut_ = nullptr;
    }
    if (interface_) {
        if (interface_->isOpen(this))
            interface_->close(this);
        interface_->release();
        interface_ = nullptr;
    }
    if (device_) {
        if (device_->isOpen(this))
            device_->close(this);
        device_->release();
        device_ = nullptr;
    }
}

bool Nfa765Bluetooth::start(IOService *provider) {
    if (!IOService::start(provider))
        return false;
    int debug = 0;
    debug_ = PE_parse_boot_argn("-nfa765btdebug", &debug, sizeof(debug));
    setProperty("Nfa765BluetoothVersion", NFA_BT_VERSION);
    setProperty("Nfa765NativeBluetoothUI", true);
    publishStage("usb-open");

    device_ = OSDynamicCast(IOUSBHostDevice, provider);
    if (!device_) {
        publishStage("invalid-provider");
        return false;
    }
    device_->retain();
    if (!device_->open(this) || !configureDevice()) {
        publishStage("usb-configuration-failed");
        provider->setProperty("Nfa765FirmwareLoaded", false);
        releaseUsb();
        registerService();
        return true;
    }

    const bool success = initializeController();
    // Publish readiness while our interface open still serializes native transport startup.
    provider->setProperty("FirmwareLoaded", success);
    provider->setProperty("Nfa765FirmwareLoaded", success);
    setProperty("Nfa765FirmwareLoaded", success);
    releaseUsb(); // Required before Apple native USB HCI transport can own the interface.
    registerService();
    BTLOG("firmware initialization %s; USB interface released for native stack",
          success ? "complete" : "failed");
    return true;
}

void Nfa765Bluetooth::stop(IOService *provider) {
    releaseUsb();
    IOService::stop(provider);
}
