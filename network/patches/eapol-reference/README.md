The complete pinned hostap 2.11 sources are in auth/vendor/wpa_supplicant-2.11.
Linux userspace reference: src/rsn_supp/wpa.c adds assoc_rsnxe in M2; src/ap/wpa_auth.c rejects a mismatched or absent M2 RSNXE with WLAN_REASON_PREV_AUTH_NOT_VALID (2). Sources are validated by auth/vendor/sources-lock.json.
Real 0.7.2 trace: association accepted, then deauth2 or timeout15. Added production M1/PMKSA/M2 regression and EAPOL stage diagnostics; no kernel hot-loading.
