#include "AudioBridge.h"
#include <cstdlib>
#include <cstdio>
#include <cerrno>
#include <new>
int main(int argc,char **argv) {
    if(getuid()!=0 || argc!=2)return 2;
    char *end=nullptr;unsigned long uid=strtoul(argv[1],&end,10);
    if(!end || *end || uid<500 || uid>UINT32_MAX)return 2;
    auto *group=getgrnam("_coreaudiod");if(!group)return 2;
    gid_t audioGID=group->gr_gid;
    // Darwin POSIX shm does not support fchown/fchmod. Set credentials and
    // permissions at creation rather than trying to repair an existing inode.
    umask(0007);
    if(setegid(audioGID) || seteuid(uid)){perror("bridge credentials");return 1;}
    int fd=shm_open(nfa::bridgeName,O_CREAT|O_EXCL|O_RDWR,0660);bool created=fd>=0;
    if(!created && errno==EEXIST)fd=shm_open(nfa::bridgeName,O_RDWR,0);
    if(fd<0){perror("shm_open");return 1;}
    struct stat status{};
    if(fstat(fd,&status) || status.st_uid!=uid || status.st_gid!=audioGID || (status.st_mode&0777)!=0660 ||
       (!created && status.st_size!=off_t(nfa::bridgeFileSize()))) {
        fputs("refusing incompatible shared memory\n",stderr);close(fd);return 1;
    }
    if(created) {
        if(ftruncate(fd,nfa::bridgeFileSize())) {perror("ftruncate");close(fd);shm_unlink(nfa::bridgeName);return 1;}
        void *p=mmap(nullptr,sizeof(nfa::SharedAudio),PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
        if(p==MAP_FAILED){perror("mmap");close(fd);shm_unlink(nfa::bridgeName);return 1;}
        auto *ring=new (p) nfa::SharedAudio;ring->magic.store(nfa::bridgeMagic,std::memory_order_release);
        munmap(p,sizeof(nfa::SharedAudio));
    }
    close(fd);puts("Audio bridge prepared: user + _coreaudiod, mode 0660");return 0;
}
