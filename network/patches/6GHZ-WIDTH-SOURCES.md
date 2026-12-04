# 6 GHz 80/160 MHz, 0.7.4

Linux v6.6 `net/mac80211/util.c`, `ieee80211_chandef_he_6ghz_oper`, lines 3832–3965:
https://github.com/torvalds/linux/blob/v6.6/net/mac80211/util.c#L3832

HE width code 3 with CCFS1 zero selects 80; CCFS1/CCFS0 difference 8 selects contiguous 160. HE160 uses CCFS1; HE80 uses primary segment CCFS0. A valid 80+80 AP can be used on its primary 80; STA never advertises 80+80. An EHT320 AP is read through its HE-compatible operation, with no EHT capability fabricated.

The shared sixghz_channel.h checks the 6 GHz center grid, primary membership, 5935 MHz exception and bounds. PHY selection intersects local/peer width and both TX/RX MCS maps, current VDEV ceiling, retry ceiling, client regulatory rules and available TPE bandwidth indices. A failed 160 MHz association retries 80. On a wider AP, a regulatory limit below 80 falls back to 20; no 40-only operating-mode notification is implemented. Native 40 MHz APs remain supported.

VDEV start, AssocReq and peer WMI agree: a local node field records the receive width successfully started. The AssocReq HE width bits, optional 160 MCS pair and buffer budget move together. HE6 peer 40/80/160 flags are serialized without fake HT/VHT IEs. Auth readiness validates the actual VDEV center/width.

Whole-segment regulatory coverage is required; overlapping prohibitions and absent subchannels reject wide TX. Power is capped conservatively at the 20 MHz EIRP ceiling and additionally at the chosen bandwidth TPE index and all overlapping client-rule power/PSD limits. Uniform PSD uses the conservative 20 MHz integral even for wide channels; this may sacrifice power but never increases it on widening. Missing per-width EIRP limits force narrowing; negative EIRP encoding remains unsupported.

The SAE helper/firmware are unchanged from 0.7.3. The common SAE RSNXE fix in AssocReq/M2 is retained. Hardware validation of 0.7.4 requires a user-initiated reboot; offline tests cannot establish throughput or stability.
