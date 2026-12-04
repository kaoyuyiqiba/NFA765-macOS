/*
 * QwzWifi tests: the WPA2 4-way handshake crypto of upstream net80211
 * (ieee80211_derive_ptk, ieee80211_eapol_key_mic), built with our compat
 * headers. Expected values come from an independent Python implementation
 * (hashlib/hmac) of IEEE 802.11i PRF-384 and the HMAC-SHA1 EAPOL MIC.
 * Run: scripts/test-compat.sh
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/malloc.h>
#include <sys/mbuf.h>
#include <sys/socket.h>
#include <net/if.h>
#include <net/if_media.h>
#include <netinet/in.h>
#include <netinet/if_ether.h>
#include <net80211/ieee80211_var.h>
#include <net80211/ieee80211_crypto.h>
#include <qwzmac/pbkdf2.h>
#include <qwzmac/native_key.h>

static int
hexeq(const uint8_t *b, const char *hex)
{
	static const char digits[] = "0123456789abcdef";
	size_t i;

	for (i = 0; hex[2 * i] != '\0'; i++)
		if (hex[2 * i] != digits[b[i] >> 4] ||
		    hex[2 * i + 1] != digits[b[i] & 0xf])
			return 0;
	return 1;
}

int
test_wpa(int *checks, int *failures)
{
	uint8_t pmk[32], an[32], sn[32], frame[121];
	const uint8_t aa[6] = { 0x50, 0xeb, 0xf6, 0x87, 0x1e, 0xac };
	const uint8_t spa[6] = { 0xac, 0xf2, 0x3c, 0x16, 0x94, 0x65 };
	struct ieee80211_eapol_key *key = (void *)frame;
	struct ieee80211_ptk ptk;
	int i, ok[4];

	pkcs5_pbkdf2("password", 8, (const uint8_t *)"IEEE", 4, pmk, 32, 4096);
	for (i = 0; i < 32; i++) {
		an[i] = i;
		sn[i] = 0xff - i;
	}
	ieee80211_derive_ptk(IEEE80211_AKM_PSK, pmk, aa, spa, an, sn, &ptk);
	ok[0] = hexeq(ptk.kck, "faf276859c9c10cde3981b3a7c58298f");
	ok[1] = hexeq(ptk.kek, "4b355b0122a9d448fd48fff2ad636922");
	ok[2] = hexeq(ptk.tk, "2c093c0b799cebc07f751bfd232b12b6");

	for (i = 0; i < (int)sizeof(frame); i++)
		frame[i] = (uint8_t)(i * 7);
	key->version = 1;
	key->type = EAPOL_KEY;
	key->len[0] = 0;
	key->len[1] = sizeof(frame) - 4;
	key->info[0] = 0x01;	/* MIC */
	key->info[1] = 0x0a;	/* pairwise, descriptor v2 (HMAC-SHA1) */
	memset(key->mic, 0, sizeof(key->mic));
	ieee80211_eapol_key_mic(key, ptk.kck, IEEE80211_AKM_PSK);
	ok[3] = hexeq(key->mic, "015df162e86af1864fdc2988d1e409f0");

	for (i = 0; i < 4; i++) {
		(*checks)++;
		if (!ok[i]) {
			(*failures)++;
			qwzmac_log("FAIL wpa_test check %d\n", i);
		}
	}
	/* Synthetic SAE vectors from unmodified hostap 2.11 wpa_common.c.
	 * tests/sae_wpa_reference.c regenerates the independent expected values.
	 * These are the production net80211 functions, not copies. */
#define CHECK(c) do { (*checks)++; if (!(c)) { (*failures)++; \
	qwzmac_log("FAIL SAE WPA test:%d: %s\n", __LINE__, #c); } } while (0)
    struct qwzmac_native_join request = {0};
    request.secured=1;request.ssid_len=4;memcpy(request.ssid,"IEEE",4);
    request.password_len=8;memcpy(request.password,"password",8);
    CHECK(qwzmac_native_wpa2_key(&request)==0);
    CHECK(hexeq(request.pmk,"f42c6fc52df0ebef9ebb4b90b38a5f902e83fe1b135a70e23aed762e9710a12e"));
    CHECK(request.password_len==0);
    for (unsigned n=0;n<sizeof(request.password);++n) CHECK(request.password[n]==0);
    for (unsigned which=0;which<5;++which) {
        request.secured=1;request.frequency_mhz=0;request.ssid_len=4;
        request.password_len=8;memcpy(request.password,"password",8);
        if(which==0) request.password_len=7;
        if(which==1) request.password_len=64;
        if(which==2) request.secured=2;
        if(which==3) request.frequency_mhz=6135;
        if(which==4) request.password[1]=0;
        CHECK(qwzmac_native_wpa2_key(&request)==EINVAL);
        CHECK(request.password_len==0);
        for(unsigned n=0;n<sizeof(request.pmk);++n) CHECK(request.pmk[n]==0);
        for(unsigned n=0;n<sizeof(request.password);++n) CHECK(request.password[n]==0);
    }
	for (i = 0; i < 32; ++i) pmk[i] = (uint8_t)i;
	memset(&ptk, 0, sizeof(ptk));
	ieee80211_derive_ptk(IEEE80211_AKM_SAE, pmk, aa, spa, an, sn, &ptk);
	CHECK(hexeq(ptk.kck, "52a6a28278e88667524b0d848ccecf10"));
	CHECK(hexeq(ptk.kek, "2dc3d2d92f29703a936464a718e5c0ce"));
	CHECK(hexeq(ptk.tk, "f8ef7de7bbd35d8f0fbde7c22dcdb1ac"));
	key->info[1] = 8; /* SAE's AKM-defined version 0, pairwise */
	memset(key->mic, 0, sizeof(key->mic));
	CHECK(!ieee80211_eapol_key_mic(key, ptk.kck, IEEE80211_AKM_SAE));
	CHECK(hexeq(key->mic, "0673e93fc9e9096d92347b51c99e75e7"));
	CHECK(!ieee80211_eapol_key_check_mic(key, ptk.kck, IEEE80211_AKM_SAE));
	key->mic[0] ^= 1;
	CHECK(ieee80211_eapol_key_check_mic(key, ptk.kck, IEEE80211_AKM_SAE));
	memset(key->mic, 0, sizeof(key->mic));
	CHECK(ieee80211_eapol_key_check_mic(key, ptk.kck, IEEE80211_AKM_PSK));
	for (unsigned version = 1; version < 8; ++version) {
		key->info[1] = (uint8_t)(8 | version);
		CHECK(ieee80211_eapol_key_mic(key, ptk.kck, IEEE80211_AKM_SAE));
	}
	key->info[1] = 8 | 7;
	CHECK(ieee80211_eapol_key_check_mic(key, ptk.kck, IEEE80211_AKM_PSK));

	/* RFC 3394 section 4.1: real AES unwrap, including corruption rejection. */
	const uint8_t kek[16] = {0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15};
	const uint8_t ciphertext[24] = {0x1f,0xa6,0x8b,0x0a,0x81,0x12,0xb4,0x47,
	    0xae,0xf3,0x4b,0xd8,0xfb,0x5a,0x7b,0x82,0x9d,0x3e,0x86,0x23,0x71,0xd2,0xcf,0xe5};
	uint8_t wrapped[sizeof(*key) + 24] = {0};
	struct ieee80211_eapol_key *wk = (void *)wrapped;
	wk->paylen[1] = 24;
	memcpy(wk + 1, ciphertext, 24);
	CHECK(ieee80211_eapol_key_decrypt(wk,kek,IEEE80211_AKM_PSK));
	CHECK(!ieee80211_eapol_key_decrypt(wk,kek,IEEE80211_AKM_SAE));
	CHECK(hexeq((const uint8_t *)(wk+1),"00112233445566778899aabbccddeeff"));
	memcpy(wk+1,ciphertext,24);wrapped[sizeof(*key)+8]^=1;
	CHECK(ieee80211_eapol_key_decrypt(wk,kek,IEEE80211_AKM_SAE));
	wk->paylen[1]=23;
	CHECK(ieee80211_eapol_key_decrypt(wk,kek,IEEE80211_AKM_SAE));
	wk->paylen[1]=24;wk->info[1]=2;
	CHECK(ieee80211_eapol_key_decrypt(wk,kek,IEEE80211_AKM_SAE));

	/* SAE's scalar-derived PMKID must survive caching unchanged; generic
	 * PMK-MAC hashing cannot substitute for it or for verified SAE keys. */
	struct ieee80211com *ic = malloc(sizeof(*ic),M_DEVBUF,M_WAITOK|M_ZERO);
	CHECK(ic != NULL);
	if (ic) {
		TAILQ_INIT(&ic->ic_pmksa);
		uint8_t id[16], wrong[16] = {0};
		for(i=0;i<16;++i) id[i]=(uint8_t)(i+1);
		CHECK(ieee80211_pmksa_add(ic,IEEE80211_AKM_SAE,aa,pmk,0)==NULL);
		CHECK(ieee80211_pmksa_add_sae(ic,aa,pmk,NULL,0)==NULL);
		struct ieee80211_pmk *cached = ieee80211_pmksa_add_sae(ic,aa,pmk,id,0);
		CHECK(cached && !memcmp(cached->pmk_pmkid,id,16) && !memcmp(cached->pmk_key,pmk,32));
		struct ieee80211_node node = {0};
		node.ni_rsnakms=IEEE80211_AKM_SAE;memcpy(node.ni_macaddr,aa,6);
		CHECK(ieee80211_pmksa_find(ic,&node,id)==cached);
		CHECK(ieee80211_pmksa_find(ic,&node,wrong)==NULL);
		node.ni_macaddr[5]^=1;
		CHECK(ieee80211_pmksa_find(ic,&node,id)==NULL);
		node.ni_macaddr[5]^=1;
		node.ni_rsnakms=IEEE80211_AKM_PSK;
		CHECK(ieee80211_pmksa_find(ic,&node,id)==NULL);
		while ((cached=TAILQ_FIRST(&ic->ic_pmksa))!=NULL) {
			TAILQ_REMOVE(&ic->ic_pmksa,cached,pmk_next);
			explicit_bzero(cached,sizeof(*cached));free(cached,M_DEVBUF,sizeof(*cached));
		}
		free(ic,M_DEVBUF,sizeof(*ic));
	}
#undef CHECK
	return 0;
}
