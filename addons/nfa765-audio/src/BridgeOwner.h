#pragma once
#include "AudioBridge.h"
#include <sys/file.h>
#include <stdexcept>
#include <string>
#include <new>
#include <cerrno>

namespace nfa {
// The inode persists between connections: a loaded HAL may still map it.
// Never unlink a live bridge. An exclusive private lock limits the consumer
// to one process; only the HAL writes the producer cursor.
class BridgeOwner {
    int lockFD=-1;
    SharedAudio *ring=nullptr;
public:
    explicit BridgeOwner(const std::string &lockPath) {
        lockFD=open(lockPath.c_str(),O_CREAT|O_RDWR|O_NOFOLLOW|O_CLOEXEC,0600);
        struct stat lockStatus{};
        if(lockFD<0 || fstat(lockFD,&lockStatus) || !S_ISREG(lockStatus.st_mode) ||
           lockStatus.st_uid!=getuid() || (lockStatus.st_mode&077) || lockStatus.st_nlink!=1 || flock(lockFD,LOCK_EX|LOCK_NB)) {
            if(lockFD>=0)close(lockFD);
            throw std::runtime_error("audio bridge lock unavailable (another sender may be running)");
        }
        try {
            int fd=shm_open(bridgeName,O_CREAT|O_EXCL|O_RDWR,0600);
            bool created=fd>=0;
            if(!created && errno==EEXIST)fd=shm_open(bridgeName,O_RDWR,0);
            if(fd<0)throw std::runtime_error("cannot open audio shared memory");
            struct stat status{};
            struct group *audioGroup=getgrnam("_coreaudiod");
            bool safe=!fstat(fd,&status) && status.st_uid==getuid() &&
                (!(status.st_mode&077) || (audioGroup && status.st_gid==audioGroup->gr_gid && (status.st_mode&0777)==0660));
            if(!safe || (created ? ftruncate(fd,bridgeFileSize())!=0 : status.st_size!=off_t(bridgeFileSize()))) {
                close(fd);if(created)shm_unlink(bridgeName);
                throw std::runtime_error("audio shared memory owner, mode or size mismatch");
            }
            void *memory=mmap(nullptr,sizeof(SharedAudio),PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);close(fd);
            if(memory==MAP_FAILED)throw std::runtime_error("audio shared memory mapping failed");
            ring=static_cast<SharedAudio *>(memory);
            if(created) {new (ring) SharedAudio;ring->magic.store(bridgeMagic,std::memory_order_release);}
            if(ring->magic.load(std::memory_order_acquire)!=bridgeMagic || ring->version!=bridgeVersion || ring->rate!=44100 || ring->capacity!=bridgeFrames)
                throw std::runtime_error("incompatible audio shared memory version");
            ring->ready.store(0,std::memory_order_release);
            ring->consumed.store(ring->written.load(std::memory_order_acquire),std::memory_order_release);
            ring->overruns.store(0);ring->underruns.store(0);
        } catch(...) {if(ring)munmap(ring,sizeof(SharedAudio));close(lockFD);throw;}
    }
    ~BridgeOwner() {
        if(ring) {ring->ready.store(0,std::memory_order_release);munmap(ring,sizeof(SharedAudio));}
        if(lockFD>=0)close(lockFD);
    }
    BridgeOwner(const BridgeOwner &)=delete;
    BridgeOwner &operator=(const BridgeOwner &)=delete;
    SharedAudio &get(){return *ring;}
};
}
