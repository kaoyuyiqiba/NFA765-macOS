/* Bounded native data-path counters; no packet content. GPL-2.0-only. */
#ifndef NFA_DATAPATH_DEBUG_HPP
#define NFA_DATAPATH_DEBUG_HPP
#include <stdint.h>
namespace NfaDatapath {
enum Field { TxAccepted, TxRetry, TxDown, TxLength, TxAlloc, TxCopy, TxBackend,
 RxAccepted, RxDown, RxLength, RxAlloc, RxCopy, RxHandoff, Count };
struct Counters {
 uint64_t values[Count];
 void add(Field field) { __atomic_fetch_add(&values[field],1ULL,__ATOMIC_RELAXED); }
 uint64_t get(Field field) const { return __atomic_load_n(&values[field],__ATOMIC_RELAXED); }
};
inline unsigned capacity(uint64_t requested) {
 return requested>=64 && requested<=4096 ? (unsigned)requested : 256;
}
}
#endif
