#!/bin/zsh
# User-space unit tests for compat/ (no kernel needed).
set -e
cd "${0:A:h}/.."
RD=$(clang -print-resource-dir)
OUT=build/test; mkdir -p $OUT
SANITIZERS=${SANITIZERS:-address,undefined}
# The compat side gets the same freestanding view as in the kext; libc's
# malloc/free names are moved out of the way so both can coexist.
CF=(-std=gnu11 -O1 -g -fsanitize=$SANITIZERS -ffunction-sections -fdata-sections -ffreestanding -nostdinc -isystem $RD/include
    -D_KERNEL -DQWZMAC -I compat/include -I openbsd/sys
    -Dmalloc=qwzmac_test_malloc -Dfree=qwzmac_test_free
    -Wall -Wno-unused-function -Wno-sign-conversion)

python3 tests/extract_qwx_htc.py openbsd/sys/dev/ic/qwx.c > $OUT/qwx_htc_impl.c
python3 tests/extract_qwx_poll.py ${RX_POLL_SOURCE:-openbsd/sys/dev/ic/qwx.c} > $OUT/qwx_poll_impl.c
python3 tests/extract_qwx_rx.py ${RX_REFILL_SOURCE:-openbsd/sys/dev/ic/qwx.c} > $OUT/qwx_rx_impl.c
python3 tests/extract_qwx6.py > $OUT/qwx6_impl.c
python3 tests/extract_qwx_scan.py openbsd/sys/dev/ic/qwx.c > $OUT/qwx_scan_impl.c
python3 tests/extract_qwx_peer.py openbsd/sys/dev/ic/qwx.c > $OUT/qwx_peer_impl.c
python3 tests/extract_rx_seq.py ${RX_SEQ_SOURCE:-openbsd/sys/net80211/ieee80211_input.c} > $OUT/rx_seq_impl.c
python3 tests/extract_qwx_tx.py openbsd/sys/dev/ic/qwx.c > $OUT/qwx_data_tx_impl.c
python3 tests/extract_qwx_diag.py openbsd/sys/dev/ic/qwx.c > $OUT/qwx_diag_impl.c
python3 tests/extract_qwx_queue.py openbsd/sys/dev/ic/qwx.c > $OUT/qwx_queue_impl.c
python3 tests/extract_adapter_tx.py ${ADAPTER_TX_SOURCE:-adapter/device.c} > $OUT/adapter_tx_impl.c
python3 - <<'EXTRACT_WMM_DEFAULTS' > $OUT/wmm_defaults_impl.c
from pathlib import Path
s=Path('openbsd/sys/net80211/ieee80211_output.c').read_text()
a=s.index('const struct ieee80211_edca_ac_params\n    ieee80211_edca_table')
print(s[a:s.index('\n};',a)+3])
EXTRACT_WMM_DEFAULTS
python3 - <<'EXTRACT_WMM_AUTH' > $OUT/wmm_auth_impl.c
import os
from pathlib import Path
s=Path(os.environ.get('WMM_AUTH_SOURCE','openbsd/sys/dev/ic/qwx.c')).read_text()
a=s.index('\nqwx_auth(');a=s.rfind('\n',0,a)+1
print(s[a:s.index('\n}\n',a)+3])
EXTRACT_WMM_AUTH
python3 tests/extract_input6.py > $OUT/input6_impl.c
python3 tests/extract_assoc6.py > $OUT/assoc6_impl.c
python3 tests/extract_eapol.py > $OUT/eapol_impl.c
python3 tests/extract_mac.py > $OUT/mac_impl.c
python3 tests/extract_he_ba.py > $OUT/he_ba_impl.c
OBJS=()
for src in compat/systm.c compat/sync.c compat/task.c compat/uipc_mbuf.c \
    compat/bus_dma.c openbsd/sys/kern/subr_tree.c compat/qwzmac_debug.c compat/if.c compat/if_ether.c \
    compat/pbkdf2.c openbsd/sys/crypto/{hmac,sha1,sha2,md5,aes,cmac,key_wrap}.c openbsd/sys/net80211/ieee80211_crypto.c tests/wpa_test.c \
    openbsd/sys/net80211/ieee80211_node.c tests/node_test.c \
    tests/wpa_stubs.c tests/qwx_poll_test.c tests/qwx_rx_ring_test.c tests/qwx_htc_test.c tests/qwx_scan_test.c tests/qwx6_test.c \
    adapter/phy.c adapter/tx_trace.c tests/qwx_diag_test.c tests/tx_trace_test.c tests/qwx_tx_submit_test.c tests/qwx_wmm_test.c tests/qwx_phy_test.c tests/qwx_rx_seq_test.c tests/qwx_queue_test.c tests/adapter_tx_test.c tests/adapter_mac_test.c tests/input6_test.c tests/assoc6_test.c tests/eapol_sae_test.c tests/he_ba_test.c tests/compat_test.c; do
  o=$OUT/${src:t:r}.o; clang "${CF[@]}" -c $src -o $o; OBJS+=$o
done
clang -std=gnu11 -O1 -g -fsanitize=$SANITIZERS -Wall -c tests/os_user.c -o $OUT/os_user.o
# Compile the SAME timer/lock implementation as the kext. Only system headers
# and APIs are substituted; no test copy of qwzmac_timer_* or qwzmac_spl_*.
for src in kext/os_timer.cpp kext/os_call.cpp kext/os_lock.cpp tests/kernel_api.cpp; do
  o=$OUT/${src:t:r}.o
  clang++ -std=c++17 -O1 -g -fsanitize=$SANITIZERS -Wall -I tests/kernel -c $src -o $o
  OBJS+=$o
done
clang++ -fsanitize=$SANITIZERS -Wl,-dead_strip "${OBJS[@]}" $OUT/os_user.o -o $OUT/compat_test
$OUT/compat_test
