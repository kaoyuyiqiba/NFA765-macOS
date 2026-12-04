# Host compatibility checks

Run `scripts/test-compat.sh` with Command Line Tools. AddressSanitizer is enabled.
Tests compile the production timer and lock code with fake host system APIs,
plus real compat DMA/mbuf/task code and OpenBSD net80211 crypto/node cleanup.
HTC tests extract complete, unchanged function bodies from the working qwx.c;
only hardware submission/completion and shadow timer hardware are substituted.
CE routing checks compile actual qwx.c and if_qwx_pci.c functions and cover single/multi MSI delivery and masking.
Coverage includes DMA bounds, packet ownership through successful completions,
reset cleanup, submission errors and occupied maps, PBKDF2/WPA, task queues,
self-deleting callbacks, barriers and quiesce before callback wrapper entry.

These tests do not emulate an NFA765, execute kernel code, initialize firmware,
prove the revised driver unloads safely on hardware or demonstrate connectivity.

RX ring tests compile actual qwx allocator, monitor reap, regular refill and
cleanup functions with real compat DMA and mbufs. Only HAL hardware IO is
substituted. Cases cover omitted/freed/partial rings, out-of-range MAC/SRNG,
bitmap padding, missing maps, and valid RX refill/completion. The old 0.3.2
source faults at a NULL address in the same allocator as the hardware panic;
the corrected implementation passes. No NFA765 or kernel execution is involved.
