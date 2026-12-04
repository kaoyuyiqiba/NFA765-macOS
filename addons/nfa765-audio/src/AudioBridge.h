#pragma once
#include "CodecIdentity.h"
#include <atomic>
#include <algorithm>
#include <cstdint>
#include <cmath>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <mach/mach_time.h>
#include <grp.h>

namespace nfa {
#ifndef NFA_APTX_BRIDGE_NAME
#define NFA_APTX_BRIDGE_NAME "/org.nfa765.aptx.audio.v2"
#endif
constexpr const char *bridgeName=NFA_APTX_BRIDGE_NAME;
constexpr const char *deviceUID=NFA_DEVICE_UID;
constexpr uint32_t bridgeMagic=0x4e464131,bridgeVersion=2,bridgeFrames=16384;
struct SharedAudio {
    std::atomic<uint32_t> magic{0};
    uint32_t version=bridgeVersion,rate=44100,capacity=bridgeFrames;
    alignas(64) std::atomic<uint64_t> written{0};
    alignas(64) std::atomic<uint64_t> consumed{0};
    alignas(64) std::atomic<uint64_t> heartbeat{0};
    std::atomic<uint32_t> ready{0},ioRunning{0};
    // 0 suspended, 1 streaming, 2 changing state. StartIO waits outside
    // the real-time mix callback until the remote accepts Start.
    std::atomic<uint32_t> streamState{0};
    std::atomic<uint64_t> overruns{0},underruns{0};
    float samples[bridgeFrames*2]{};
};
static_assert(std::atomic<uint64_t>::is_always_lock_free && std::atomic<uint32_t>::is_always_lock_free,"audio atomics must be lock-free");
inline size_t bridgeFileSize() {
    size_t page=size_t(getpagesize());return (sizeof(SharedAudio)+page-1)/page*page;
}
inline double ticksPerSecond() {
    mach_timebase_info_data_t scale{};mach_timebase_info(&scale);
    return 1e9*double(scale.denom)/scale.numer;
}
inline bool bridgeAlive(const SharedAudio *ring,uint64_t now,double ticks) {
    if(!ring || !ring->ready.load(std::memory_order_acquire))return false;
    uint64_t last=ring->heartbeat.load(std::memory_order_acquire);
    return now>=last && now-last<uint64_t(ticks*2);
}
// One CoreAudio mix producer, one Bluetooth sender consumer. No allocation,
// locks, file access, or waiting inside either ring operation.
inline size_t pushAudio(SharedAudio &ring,const float *input,size_t frames,float gain) {
    if(frames>bridgeFrames)return 0;
    uint64_t w=ring.written.load(std::memory_order_relaxed),r=ring.consumed.load(std::memory_order_acquire);
    if(w<r || w-r>bridgeFrames || frames>bridgeFrames-(w-r)) {
        ring.overruns.fetch_add(1,std::memory_order_relaxed);return 0;
    }
    for(size_t i=0;i<frames;i++)for(unsigned c=0;c<2;c++) {
        float v=input[i*2+c];
        ring.samples[((w+i)%bridgeFrames)*2+c]=std::isfinite(v)?std::clamp(v*gain,-1.f,1.f):0.f;
    }
    ring.written.store(w+frames,std::memory_order_release);return frames;
}
inline size_t popAudio(SharedAudio &ring,float *output,size_t frames) {
    uint64_t r=ring.consumed.load(std::memory_order_relaxed),w=ring.written.load(std::memory_order_acquire);
    if(w<r || w-r>bridgeFrames)return 0;
    size_t count=std::min(frames,size_t(w-r));
    for(size_t i=0;i<count;i++)for(unsigned c=0;c<2;c++)output[i*2+c]=ring.samples[((r+i)%bridgeFrames)*2+c];
    ring.consumed.store(r+count,std::memory_order_release);
    if(count<frames)ring.underruns.fetch_add(1,std::memory_order_relaxed);
    return count;
}
inline SharedAudio *mapBridge() {
    int fd=shm_open(bridgeName,O_RDWR,0);
    if(fd<0)return nullptr;
    struct stat status{};
    struct group *audioGroup=getgrnam("_coreaudiod");
    bool metadata=!fstat(fd,&status) && status.st_size==off_t(bridgeFileSize());
    bool privateMode=metadata && !(status.st_mode&077);
    bool audioMode=metadata && audioGroup && status.st_gid==audioGroup->gr_gid && (status.st_mode&0777)==0660;
    if(!metadata || !(privateMode || audioMode)) {close(fd);return nullptr;}
    void *p=mmap(nullptr,sizeof(SharedAudio),PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);close(fd);
    if(p==MAP_FAILED)return nullptr;
    auto *ring=static_cast<SharedAudio *>(p);
    if(ring->magic.load(std::memory_order_acquire)!=bridgeMagic || ring->version!=bridgeVersion || ring->rate!=44100 || ring->capacity!=bridgeFrames) {
        munmap(p,sizeof(SharedAudio));return nullptr;
    }
    return ring;
}
}
