Linux v6.6 net/mac80211/mlme.c reference
https://github.com/torvalds/linux/blob/v6.6/net/mac80211/mlme.c

The association link builder calls ieee80211_assoc_add_rates for every band except S1GHz. On 6GHz it omits HT/VHT IEs but retains Supported Rates. The previous local HE-only path incorrectly omitted Rates. Restore the eight OFDM rates already initialized by qwx_6_join_start. Keep strict HE/HE6/PMF response validation; log TX submission/completion, RX status and parser rejection source lines. Successful SAE on running 0.7.1 was captured; association and networking on 0.7.2 still require reboot validation.
