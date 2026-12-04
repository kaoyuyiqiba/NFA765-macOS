/*
 * Nfa765Wifi adapter: Connection, radio and scan requests translated into net80211 operations.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include "internal.h"
#include <qwzmac/sixghz_join.h>
#include <qwzmac/native_key.h>

/*
 * Management for a Wi-Fi app (HeliPort, via kext/QwzUserClient.cpp).
 * While the radio is on, a join or leave changes net80211's settings and
 * rescans, without restarting the firmware (qwzmac_apply_live()). With the
 * radio off it is done the way ifconfig(8) would: "ifconfig qwx0 nwid X
 * wpakey Y; ifconfig qwx0 up", the settings first so that qwx_ioctl()
 * loads the firmware once, not after each of the NWID/WPAPARMS/WPAPSK
 * ioctls (each returns ENETRESET).
 * Called in the app's thread, without the spl lock; they block.
 */

int
qwzmac_ioctl(struct ifnet *ifp, u_long cmd, void *data)
{
	int error = ifp->if_ioctl(ifp, cmd, (caddr_t)data);

	/* Interface still down: settings apply when it comes up. */
	return error == ENETRESET ? 0 : error;
}

/*
 * The same settings straight into net80211, past qwx_ioctl(): ENETRESET
 * does not restart the firmware here; the caller rescans instead (see
 * qwzmac_apply_live()). Called with ioctl_rwl and the spl lock held, as
 * qwx_ioctl() would hold them.
 */
static int
qwzmac_ioctl80211(struct ifnet *ifp, u_long cmd, void *data)
{
	int error = ieee80211_ioctl(ifp, cmd, (caddr_t)data);

	return error == ENETRESET ? 0 : error;
}

/*
 * "ifconfig qwx0 nwid <ssid> wpakey <passphrase>": join exactly this SSID
 * with WPA2-PSK (CCMP). Setting nwid also turns auto-join off.
 */
int
qwzmac_set_network(struct qwzmac_dev *qd, struct ifnet *ifp,
    qwzmac_ioctl_fn ioc)
{
	struct ieee80211_nwid nwid;
	struct ieee80211_wpaparams wpa;
	struct ieee80211_wpapsk psk;
	struct ifreq ifr;
	int error;

	memset(&nwid, 0, sizeof(nwid));
	nwid.i_len = qd->ssid_len;
	memcpy(nwid.i_nwid, qd->ssid, qd->ssid_len);
	memset(&ifr, 0, sizeof(ifr));
	strlcpy(ifr.ifr_name, ifp->if_xname, sizeof(ifr.ifr_name));
	ifr.ifr_data = (caddr_t)&nwid;
	if ((error = ioc(ifp, SIOCS80211NWID, &ifr)) != 0)
		return error;

	memset(&wpa, 0, sizeof(wpa));
	strlcpy(wpa.i_name, ifp->if_xname, sizeof(wpa.i_name));
	wpa.i_enabled = 1;
	wpa.i_protos = IEEE80211_WPA_PROTO_WPA2;
	wpa.i_akms = IEEE80211_WPA_AKM_PSK;
	wpa.i_ciphers = IEEE80211_WPA_CIPHER_CCMP;
	wpa.i_groupcipher = IEEE80211_WPA_CIPHER_CCMP;
	if ((error = ioc(ifp, SIOCS80211WPAPARMS, &wpa)) != 0)
		return error;

	memset(&psk, 0, sizeof(psk));
	strlcpy(psk.i_name, ifp->if_xname, sizeof(psk.i_name));
	psk.i_enabled = 1;
	memcpy(psk.i_psk, qd->psk, sizeof(psk.i_psk));
	error = ioc(ifp, SIOCS80211WPAPSK, &psk);
	explicit_bzero(&psk, sizeof(psk));
	return error;
}

static int
qwzmac_ifflags(struct ifnet *ifp, int up)
{
	struct ifreq ifr;

	qwzmac_spl_lock();
	if (up)
		if_up(ifp);
	else
		if_down(ifp);
	qwzmac_spl_unlock();
	memset(&ifr, 0, sizeof(ifr));
	strlcpy(ifr.ifr_name, ifp->if_xname, sizeof(ifr.ifr_name));
	ifr.ifr_flags = ifp->if_flags;
	return ifp->if_ioctl(ifp, SIOCSIFFLAGS, (caddr_t)&ifr);
}

/* "ifconfig qwx0 nwid <ssid>": it also turns WPA and WEP off. */
static int
qwzmac_set_nwid(struct ifnet *ifp, const uint8_t *ssid, size_t len,
    qwzmac_ioctl_fn ioc)
{
	struct ieee80211_nwid nwid;
	struct ifreq ifr;

	memset(&nwid, 0, sizeof(nwid));
	nwid.i_len = len;
	memcpy(nwid.i_nwid, ssid, len);
	memset(&ifr, 0, sizeof(ifr));
	strlcpy(ifr.ifr_name, ifp->if_xname, sizeof(ifr.ifr_name));
	ifr.ifr_data = (caddr_t)&nwid;
	return ioc(ifp, SIOCS80211NWID, &ifr);
}

/* "ifconfig qwx0 -nwid", plus the scan-only trick from qwzmac_up(). */
static int
qwzmac_scan_only(struct qwzmac_dev *qd, struct ifnet *ifp,
    qwzmac_ioctl_fn ioc)
{
	struct ieee80211com *ic = (struct ieee80211com *)ifp;
	int error;

	error = qwzmac_set_nwid(ifp, NULL, 0, ioc);
	qwzmac_spl_lock();
	memset(ic->ic_des_bssid, 0, IEEE80211_ADDR_LEN);
	ic->ic_flags |= IEEE80211_F_DESBSSID;
	qd->have_net = 0;
	qwzmac_spl_unlock();
	return error;
}

/* Join qd->ssid, WPA2-PSK with qd->psk if psk is set, else open. */
static int
qwzmac_set_join(struct qwzmac_dev *qd, struct ifnet *ifp, int psk,
    qwzmac_ioctl_fn ioc)
{
	struct ieee80211com *ic = (struct ieee80211com *)ifp;

	qwzmac_spl_lock();
	ic->ic_flags &= ~IEEE80211_F_DESBSSID;	/* undo scan-only */
	qwzmac_spl_unlock();
	if (psk)
		return qwzmac_set_network(qd, ifp, ioc);
	return qwzmac_set_nwid(ifp, qd->ssid, qd->ssid_len, ioc);
}

/*
 * Change the network while the interface is up and running, without the
 * restart qwx_ioctl() does on ENETRESET (qwx_stop() and qwx_init(): the
 * firmware is loaded again, ~2 s). The settings go to net80211 directly,
 * then it rescans as after a beacon miss: qwx_newstate_task() takes
 * RUN -> SCAN with qwx_run_stop() and qwx_deauth() (peer and keys gone
 * from the firmware), and the end of the scan joins what the new settings
 * select. From SCAN the running scan simply ends with the new settings.
 * No deauth frame goes to the old AP (same as a beacon miss); it drops us
 * after its inactivity timeout.
 * Returns EAGAIN when the radio is off: the caller goes the ifconfig way.
 */
static int
qwzmac_apply_live(struct qwzmac_dev *qd, struct ifnet *ifp, int leave,
    int psk)
{
	struct qwx_softc *sc = ifp->if_softc;
	struct ieee80211com *ic = &sc->sc_ic;
	int error;

	/* Same order as qwx_ioctl(): no qwx_init() can be running meanwhile. */
	rw_enter_write(&sc->ioctl_rwl);
	qwzmac_spl_lock();
	if ((ifp->if_flags & (IFF_UP | IFF_RUNNING)) != (IFF_UP | IFF_RUNNING) ||
	    ic->ic_state == IEEE80211_S_INIT) {
		error = EAGAIN;
		goto out;
	}
	/* Explicit legacy join/leave restores net80211 ownership. */
	ifp->if_qwzmac_scan_cache = 0;
	if (leave)
		error = qwzmac_scan_only(qd, ifp, qwzmac_ioctl80211);
	else
		error = qwzmac_set_join(qd, ifp, psk, qwzmac_ioctl80211);
	if (error == 0)
		ieee80211_new_state(ic, IEEE80211_S_SCAN, -1);
out:
	qwzmac_spl_unlock();
	rw_exit(&sc->ioctl_rwl);
	return error;
}

int
qwzmac_qwz_join(void *p, struct qwzmac_network *net)
{
	struct qwzmac_dev *qd = p;
	struct ifnet *ifp;
	uint8_t psk[32];
	size_t slen, plen;
	int error;

	slen = strnlen(net->ssid, sizeof(net->ssid));
	plen = strnlen(net->passphrase, sizeof(net->passphrase));
	if (slen == 0 || slen > IEEE80211_NWID_LEN ||
	    (plen != 0 && (plen < 8 || plen > 63))) {
		explicit_bzero(net->passphrase, sizeof(net->passphrase));
		return EINVAL;
	}
	if (plen != 0 && pkcs5_pbkdf2(net->passphrase, plen,
	    (const uint8_t *)net->ssid, slen, psk, sizeof(psk), 4096) != 0) {
		explicit_bzero(net->passphrase, sizeof(net->passphrase));
		return EINVAL;
	}
	explicit_bzero(net->passphrase, sizeof(net->passphrase));
	if (qwzmac_mgmt_busy(qd)) {
		explicit_bzero(psk, sizeof(psk));
		return EBUSY;
	}
	ifp = &((struct qwx_softc *)qd->dev)->sc_ic.ic_if;

	qwzmac_spl_lock();
	memcpy(qd->ssid, net->ssid, slen);
	qd->ssid_len = slen;
	if (plen != 0)
		memcpy(qd->psk, psk, sizeof(qd->psk));
	qwzmac_spl_unlock();
	explicit_bzero(psk, sizeof(psk));

	error = qwzmac_apply_live(qd, ifp, 0, plen != 0);
	if (error == 0) {
		printf("Nfa765Wifi: joining \"%.*s\" (%s), requested by an app, "
		    "no firmware restart\n", (int)slen, net->ssid,
		    plen ? "WPA2-PSK" : "open");
	} else if (error == EAGAIN) {
		/*
		 * Radio off (or not running): the ifconfig way, down first so
		 * that the settings do not each restart the firmware, then up
		 * (one firmware load).
		 */
		if ((error = qwzmac_ifflags(ifp, 0)) == 0)
			error = qwzmac_set_join(qd, ifp, plen != 0,
			    qwzmac_ioctl);
		if (error == 0) {
			printf("Nfa765Wifi: joining \"%.*s\" (%s), requested by an "
			    "app\n", (int)slen, net->ssid,
			    plen ? "WPA2-PSK" : "open");
			error = qwzmac_ifflags(ifp, 1);
		}
	}
	explicit_bzero(qd->psk, sizeof(qd->psk));
	if (error) {
		if (qwzmac_apply_live(qd, ifp, 1, 0) == EAGAIN)
			qwzmac_scan_only(qd, ifp, qwzmac_ioctl);
		printf("Nfa765Wifi: join failed: %d\n", error);
	} else
		qd->have_net = 1;
	return error;
}

int
qwzmac_qwz_leave(void *p)
{
	struct qwzmac_dev *qd = p;
	struct ifnet *ifp;
	int error;

	if (qwzmac_mgmt_busy(qd))
		return EBUSY;
	ifp = &((struct qwx_softc *)qd->dev)->sc_ic.ic_if;
	error = qwzmac_apply_live(qd, ifp, 1, 0);
	if (error == EAGAIN)	/* radio off: nothing to leave */
		error = qwzmac_scan_only(qd, ifp, qwzmac_ioctl);
	if (error == 0)
		printf("Nfa765Wifi: network forgotten by an app, scanning only\n");
	return error;
}

int
qwzmac_qwz_set_power(void *p, int on)
{
	struct qwzmac_dev *qd = p;
	struct ifnet *ifp;
	int error;

	if (qwzmac_mgmt_busy(qd))
		return EBUSY;
	ifp = &((struct qwx_softc *)qd->dev)->sc_ic.ic_if;
	printf("Nfa765Wifi: radio turned %s by an app\n", on ? "on" : "off");
	if (!on)
		qwzmac_radio(qd, QWZMAC_RADIO_GOING_DOWN);
	error = qwzmac_ifflags(ifp, on);
	qwzmac_radio_now(qd);
	return error;
}

void
qwzmac_qwz_scan(void *p)
{
	struct qwzmac_dev *qd = p;
	struct ieee80211com *ic;

	if (qwzmac_mgmt_busy(qd))
		return;
	ic = &((struct qwx_softc *)qd->dev)->sc_ic;
	qwzmac_spl_lock();
	if (ic->ic_state == IEEE80211_S_RUN)
		ieee80211_begin_bgscan(&ic->ic_if);
	qwzmac_spl_unlock();
}


/* Native scans run outside the front's WCL gate; all net80211 access is
 * serialized by spl. Wake the state worker even when an earlier WCL scan
 * left SCAN idle; firmware commands must stay on that worker. */
int
qwzmac_qwz_scan_start(void *p, const struct qwzmac_scan_request *request,
    uint32_t *ticket)
{
	struct qwzmac_dev *qd = p;
	struct ieee80211com *ic;
	struct ifnet *ifp;
	int error = 0, usable = 0;
	unsigned c;
	if (ticket == NULL || request == NULL || request->ssid_len > 32)
		return EINVAL;
	if (qwzmac_mgmt_busy(qd)) return EBUSY;
	qwzmac_spl_lock();
	ic = &((struct qwx_softc *)qd->dev)->sc_ic;
	ifp = &ic->ic_if;
	for (c = 1; c <= IEEE80211_CHAN_MAX && c < 256; ++c)
		if (ic->ic_channels[c].ic_flags && (!request->restricted ||
		    (request->channels[c / 8] & (1U << (c % 8))))) usable = 1;
    struct qwx_softc *sc=(struct qwx_softc *)qd->dev;
    for (unsigned i=0;i<sc->sixghz.count;++i) {
        unsigned c=sc->sixghz.channels[i].number;
        if (!request->restricted || (request->channels6[c/8]&(1U<<(c%8)))) usable=1;
    }
	if (!usable) error = EOPNOTSUPP;
	else if (ifp->if_qwzmac_scan_pending || ifp->if_qwzmac_scan_active) error = EBUSY;
	else if (!(ifp->if_flags & IFF_RUNNING)) error = ENETDOWN;
	else if (ic->ic_state != IEEE80211_S_RUN && ic->ic_state != IEEE80211_S_SCAN)
		error = EBUSY;
	else if (ic->ic_state == IEEE80211_S_RUN && (ic->ic_flags & IEEE80211_F_BGSCAN))
		error = EBUSY; /* do not commandeer a scan already owned by HeliPort */
	if (!error) {
		ifp->if_qwzmac_scan_request = *request;
		ifp->if_qwzmac_scan_pending = 1;
		if (++ifp->if_qwzmac_scan_ticket == 0) ++ifp->if_qwzmac_scan_ticket;
		*ticket = ifp->if_qwzmac_scan_ticket;
		if (ic->ic_state == IEEE80211_S_RUN) {
			ieee80211_begin_bgscan(ifp);
			if (!(ic->ic_flags & IEEE80211_F_BGSCAN)) {
				ifp->if_qwzmac_scan_pending = 0;
				error = EBUSY;
			}
		} else {
			/* A running autonomous scan consumes pending on its next cycle.
			 * An idle radio needs an explicit worker wakeup. */
			ieee80211_new_state(ic, IEEE80211_S_SCAN, -1);
		}
	}
	qwzmac_spl_unlock();
	return error;
}

int
qwzmac_qwz_active_mac(void *p, uint8_t mac[6])
{
	struct qwzmac_dev *qd = p;
	if (!mac) return EINVAL;
	if (qwzmac_mgmt_busy(qd)) return EBUSY;
	qwzmac_spl_lock();
	memcpy(mac, ((struct qwx_softc *)qd->dev)->sc_ic.ic_myaddr, 6);
	qwzmac_spl_unlock();
	return 0;
}

/* Worker context only. qwx has no live vdev-address operation; use its
 * established stop/init path so peers, keys and firmware all change identity. */
int
qwzmac_qwz_set_mac(void *p, const uint8_t mac[6])
{
	struct qwzmac_dev *qd = p;
	struct qwx_softc *sc;
	struct ieee80211com *ic;
	struct ifnet *ifp;
	struct ieee80211_pmk *pmk;
	uint8_t old[6], any = 0;
	int error = 0, running, rollback = 0;
	if (!mac || (mac[0] & 1)) return EINVAL;
	for (unsigned i = 0; i < 6; ++i) any |= mac[i];
	if (!any) return EINVAL;
	if (qwzmac_mgmt_busy(qd)) return EBUSY;
	sc = (struct qwx_softc *)qd->dev;
	ic = &sc->sc_ic; ifp = &ic->ic_if;
	rw_enter_write(&sc->ioctl_rwl);
	qwzmac_spl_lock();
	if (qwzmac_mgmt_busy(qd)) { error = EBUSY; goto done; }
	if (!memcmp(mac, ic->ic_myaddr, 6)) goto done;
	memcpy(old, ic->ic_myaddr, 6);
	running = !!(ifp->if_flags & IFF_RUNNING);
	if (running) qwx_stop(ifp);
	/* PMKSA entries include the station identity in their derivation. */
	while ((pmk = TAILQ_FIRST(&ic->ic_pmksa)) != NULL) {
		TAILQ_REMOVE(&ic->ic_pmksa, pmk, pmk_next);
		explicit_bzero(pmk, sizeof(*pmk));
		free(pmk, M_DEVBUF, sizeof(*pmk));
	}
	ieee80211_disable_rsn(ic);
	ieee80211_disable_wep(ic);
	explicit_bzero(ic->ic_psk, sizeof(ic->ic_psk));
	explicit_bzero(ic->ic_nonce, sizeof(ic->ic_nonce));
	explicit_bzero(qd->psk, sizeof(qd->psk));
	explicit_bzero(qd->ssid, sizeof(qd->ssid));
	qd->ssid_len = 0; qd->have_net = 0;
	sc->six_join_pending = 0;
	ifp->if_qwzmac_auth_generation = 0;
	ifp->if_qwzmac_beacon_length = 0;
	error = qwzmac_scan_only(qd, ifp, qwzmac_ioctl80211);
	if (!error) error = if_setlladdr(ifp, mac);
	if (!error) {
		memcpy(ic->ic_myaddr, mac, 6);
		if (running) error = qwx_init(ifp);
	}
	if (error) {
		if (running) qwx_stop(ifp);
		rollback = if_setlladdr(ifp, old);
		memcpy(ic->ic_myaddr, old, 6);
		if (running && !rollback) rollback = qwx_init(ifp);
		if (running && rollback) qwx_stop(ifp);
	}
	printf("Nfa765Wifi: MAC reconfigure running=%d errno=%d rollback=%d\n",
	    running, error, rollback);
done:
	qwzmac_spl_unlock();
	rw_exit(&sc->ioctl_rwl);
	return error;
}

int
qwzmac_qwz_native_join(void *p, struct qwzmac_native_join *request)
{
	struct qwzmac_dev *qd = p;
	struct qwx_softc *sc;
	struct ieee80211com *ic;
	struct ifnet *ifp;
	int error = EINVAL;
	if (request == NULL) return EINVAL;
	if (request->ssid_len == 0 || request->ssid_len > 32 ||
	    (request->bssid[0] & 1)) goto wipe;
	if (qwzmac_mgmt_busy(qd)) { error = EBUSY; goto wipe; }
	if (request->secured == 1 && request->password_len) {
		error = qwzmac_native_wpa2_key(request);
        printf("Nfa765Wifi: WPA2 password prepared errno=%d ssid_len=%u\n",
            error, request->ssid_len);
		if (error) goto wipe;
	}
	sc = (struct qwx_softc *)qd->dev;
	ic = &sc->sc_ic;
	ifp = &ic->ic_if;
	printf("QwzWifi: native join accepted by net80211\n");
	rw_enter_write(&sc->ioctl_rwl);
	qwzmac_spl_lock();
	if (!(ifp->if_flags & IFF_RUNNING)) { error = ENETDOWN; goto unlock; }
    if (request->secured==2) {
        const struct qwzmac_scan_bss *b=qwzmac_6_join_candidate(&sc->sixghz,
            request->frequency_mhz,request->bssid,request->ssid,request->ssid_len,
            qwzmac_nsecuptime()/1000000U);
        struct qwzmac_6_profile profile;
        if (!b || !qwzmac_6_profile(b,&profile) || profile.ap_type!=0 || profile.power20<0 ||
            !qwzmac_6_tx_allowed(&sc->sixghz,request->frequency_mhz,
                request->frequency_mhz,20,profile.ap_type) ||
            !(ic->ic_caps&IEEE80211_C_MFP) || !(ic->ic_flags&IEEE80211_F_HEON)) {
            error=EACCES;goto unlock;
        }
        sc->six_join_bss=*b;sc->six_join_pending=1;
        ifp->if_qwzmac_scan_pending=0;qd->have_net=0;
        ifp->if_qwzmac_beacon_length=0;
        ieee80211_new_state(ic,IEEE80211_S_SCAN,-1);
        error=0;goto unlock;
    }
    if (request->secured>1 || request->frequency_mhz || request->password_len) goto unlock;
    sc->six_join_pending=0;
	/* As in AirportItlwm/AirportMtkWlan startWCLJoin: install the target
	 * atomically, then use the existing scan. Do not first clear the SSID
	 * and queue a separate scan-only transition via native_leave(). */
	qd->have_net = 0;
	ieee80211_disable_rsn(ic);
	ieee80211_disable_wep(ic);
	explicit_bzero(ic->ic_psk, sizeof(ic->ic_psk));
	memcpy(qd->ssid, request->ssid, request->ssid_len);
	qd->ssid_len = request->ssid_len;
	explicit_bzero(qd->psk, sizeof(qd->psk));
	if (request->secured) memcpy(qd->psk, request->pmk, sizeof(qd->psk));
	ifp->if_qwzmac_scan_pending = 0;
	ifp->if_qwzmac_scan_cache = 0;
	ifp->if_qwzmac_beacon_length = 0;
	error = request->secured ? qwzmac_set_network(qd, ifp, qwzmac_ioctl80211) :
	    qwzmac_set_nwid(ifp, qd->ssid, qd->ssid_len, qwzmac_ioctl80211);
	if (!error) {
		memcpy(ic->ic_des_bssid, request->bssid, 6);
		ic->ic_flags |= IEEE80211_F_DESBSSID;
		/* A running discovery selects this BSSID after cache ownership is
		 * released; an idle SCAN needs its worker woken explicitly. */
		ieee80211_new_state(ic, IEEE80211_S_SCAN, -1);
	}
	/* net80211 owns the PMK now; don't retain an extra management copy. */
	explicit_bzero(qd->psk, sizeof(qd->psk));
unlock:
    if (error && request->secured!=2) {
        explicit_bzero(qd->psk,sizeof(qd->psk));
    }
	qwzmac_spl_unlock();
	rw_exit(&sc->ioctl_rwl);
wipe:
    explicit_bzero(request->password,sizeof(request->password));request->password_len=0;
	explicit_bzero(request->pmk, sizeof(request->pmk));
	return error;
}

int
qwzmac_qwz_native_leave(void *p)
{
	struct qwzmac_dev *qd = p;
	int error = qwzmac_qwz_leave(p);
	if (qd != NULL && qd->attached) {
		struct qwx_softc *sc = (struct qwx_softc *)qd->dev;
		rw_enter_write(&sc->ioctl_rwl);
		qwzmac_spl_lock();
        sc->six_join_pending=0;
        sc->sc_ic.ic_if.if_qwzmac_auth_generation=0;
		ieee80211_disable_rsn(&sc->sc_ic);
		explicit_bzero(sc->sc_ic.ic_psk, sizeof(sc->sc_ic.ic_psk));
		explicit_bzero(qd->psk, sizeof(qd->psk));
		qd->have_net = 0;
		qwzmac_spl_unlock();
		rw_exit(&sc->ioctl_rwl);
	}
	return error;
}
