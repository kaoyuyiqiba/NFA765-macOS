/* Real scan tickets, completion/error events and channel list construction.
 * Hardware transport and net80211 end-of-scan are test boundaries.
 * SPDX-License-Identifier: GPL-2.0-only */
#include "../build/test/qwx_scan_impl.c"
static struct qwx_softc scan_sc;
static struct ifmedia_entry scan_media;
static struct wmi_scan_event next_event;
static int scan_start_error, scan_commands, scan_ended;
static unsigned submitted_flags, submitted_channels, submitted_ssids;
static uint32_t submitted_freqs[256];
static unsigned submitted_strict,submitted_dwell6;
static uint8_t submitted_ssid[32];
extern int qwx6_table_error;
extern unsigned qwx6_table_count(void);
void nfa_test_end_scan(struct ifnet *ifp) { (void)ifp; ++scan_ended; }
u_int nfa_test_chan2ieee(struct ieee80211com *ic, const struct ieee80211_channel *c)
{ return (u_int)(c - ic->ic_channels); }
int nfa_test_setmode(struct ieee80211com *ic, enum ieee80211_phymode mode)
{ (void)ic; (void)mode; return 0; }
void qwx_mac_11d_scan_start(struct qwx_softc *sc, struct qwx_vif *vif)
{ (void)sc; (void)vif; }
void qwx_wmi_start_scan_init(struct qwx_softc *sc, struct scan_req_params *arg)
{ (void)sc; memset(arg, 0, sizeof(*arg)); }
int qwx_start_scan(struct qwx_softc *sc, struct scan_req_params *arg)
{
    (void)sc; ++scan_commands;
    submitted_flags = arg->scan_flags; submitted_channels = arg->num_chan;
    submitted_strict=arg->scan_f_strict_passive_pch;submitted_dwell6=arg->dwell_time_passive_6g;
    submitted_ssids = arg->num_ssids;
    memcpy(submitted_freqs, arg->chan_list, arg->num_chan * sizeof(uint32_t));
    memcpy(submitted_ssid, arg->ssid[0].ssid, sizeof(submitted_ssid));
    return scan_start_error;
}
int qwx_pull_scan_ev(struct qwx_softc *sc, struct mbuf *m, struct wmi_scan_event *out)
{ (void)sc; (void)m; *out = next_event; return 0; }
void qwx_wmi_event_scan_bss_chan(struct qwx_softc *sc) { (void)sc; }
void qwx_wmi_event_scan_foreign_chan(struct qwx_softc *sc, uint32_t f)
{ (void)sc; (void)f; }
#define CHECK(c) do { ++*checks; if (!(c)) { ++*failures; \
    qwzmac_log("FAIL SCAN %d: %s\n", __LINE__, #c); } } while (0)
static void event(unsigned type, unsigned reason)
{ next_event.event_type=type; next_event.reason=reason; qwx_scan_event(&scan_sc,NULL); }
static struct ifnet *reset_scan(unsigned ticket)
{
    memset(&scan_sc, 0, sizeof(scan_sc));
    memset(&scan_media, 0, sizeof(scan_media));
    scan_start_error = scan_commands = scan_ended = 0;
    scan_sc.sc_ic.ic_media.ifm_cur = &scan_media;
    scan_sc.sc_ic.ic_channels[1].ic_flags = IEEE80211_CHAN_2GHZ;
    scan_sc.sc_ic.ic_channels[1].ic_freq = 2412;
    scan_sc.sc_ic.ic_channels[36].ic_flags = IEEE80211_CHAN_5GHZ;
    scan_sc.sc_ic.ic_channels[36].ic_freq = 5180;
    struct ifnet *ifp = &scan_sc.sc_ic.ic_if;
    ifp->if_qwzmac_scan_pending = 1; ifp->if_qwzmac_scan_ticket = ticket;
    return ifp;
}
static int worker_wakes, bg_wakes, mgmt_busy;
static int nfa_test_scan_busy(struct qwzmac_dev *dev)
{ (void)dev; return mgmt_busy; }
static void nfa_test_scan_bg(struct ifnet *ifp)
{ ++bg_wakes; ((struct ieee80211com *)ifp)->ic_flags |= IEEE80211_F_BGSCAN; }
static int scan_new_state(struct ieee80211com *ic, enum ieee80211_state state, int arg)
{ (void)ic; (void)arg; if (state==IEEE80211_S_SCAN) ++worker_wakes; return 0; }
static void test_scan_dispatch(int *checks,int *failures)
{
    struct ifnet *ifp=reset_scan(0);
    struct qwzmac_dev dev={.dev=(struct device *)&scan_sc,.attached=1};
    struct qwzmac_scan_request req={0};uint32_t ticket=0;
    ifp->if_qwzmac_scan_pending=0;ifp->if_flags=IFF_RUNNING;
    scan_sc.sc_ic.ic_opmode=IEEE80211_M_STA;
    scan_sc.sc_ic.ic_state=IEEE80211_S_SCAN;scan_sc.sc_ic.ic_newstate=scan_new_state;
    worker_wakes=bg_wakes=mgmt_busy=0;
    CHECK(qwzmac_qwz_scan_start(&dev,&req,&ticket)==0);
    CHECK(ticket==1 && ifp->if_qwzmac_scan_pending && worker_wakes==1);
    CHECK(qwzmac_qwz_scan_start(&dev,&req,&ticket)==EBUSY && worker_wakes==1);
    CHECK(qwx_scan(&scan_sc,0)==0);
    event(WMI_SCAN_EVENT_STARTED,0);event(WMI_SCAN_EVENT_COMPLETED,WMI_SCAN_REASON_COMPLETED);
    CHECK(!scan_ended && scan_sc.scan.state==ATH11K_SCAN_IDLE);
    CHECK(qwzmac_qwz_scan_start(&dev,&req,&ticket)==0 && ticket==2 && worker_wakes==2);
    CHECK(qwx_scan(&scan_sc,0)==0);
    event(WMI_SCAN_EVENT_STARTED,0);event(WMI_SCAN_EVENT_COMPLETED,WMI_SCAN_REASON_COMPLETED);
    CHECK(!scan_ended && ifp->if_qwzmac_scan_done==2);
    mgmt_busy=1;CHECK(qwzmac_qwz_scan_start(&dev,&req,&ticket)==EBUSY);mgmt_busy=0;
    ifp->if_flags=0;CHECK(qwzmac_qwz_scan_start(&dev,&req,&ticket)==ENETDOWN);ifp->if_flags=IFF_RUNNING;
    scan_sc.sc_ic.ic_state=IEEE80211_S_AUTH;
    CHECK(qwzmac_qwz_scan_start(&dev,&req,&ticket)==EBUSY);
    scan_sc.sc_ic.ic_state=IEEE80211_S_RUN;scan_sc.sc_ic.ic_flags|=IEEE80211_F_BGSCAN;
    CHECK(qwzmac_qwz_scan_start(&dev,&req,&ticket)==EBUSY && !bg_wakes);
    scan_sc.sc_ic.ic_flags&=~IEEE80211_F_BGSCAN;
    CHECK(qwzmac_qwz_scan_start(&dev,&req,&ticket)==0 && bg_wakes==1);
    CHECK(ifp->if_qwzmac_scan_pending && worker_wakes==2);
}
void test_qwx_scan(int *checks, int *failures)
{
    test_scan_dispatch(checks,failures);
    struct ifnet *ifp=reset_scan(101);
    qwzmac_6_add_rule(&scan_sc.sixghz,5925,7125,160,0,23,0);
    ifp->if_qwzmac_scan_request.restricted=1;
    ifp->if_qwzmac_scan_request.channels6[37/8]=1U<<(37%8);
    CHECK(qwx_scan(&scan_sc,0)==0);
    CHECK(submitted_channels==1 && submitted_freqs[0]==6135);
    CHECK(submitted_strict && submitted_dwell6==110);
    CHECK(qwx6_table_count()==62); /* newly accepted rules reach firmware before scan */
    CHECK(scan_sc.sixghz.ticket==101 && scan_sc.sixghz.scan_requests==1);
    event(WMI_SCAN_EVENT_STARTED,0);event(WMI_SCAN_EVENT_COMPLETED,WMI_SCAN_REASON_COMPLETED);
    CHECK(ifp->if_qwzmac_scan_done==101 && !ifp->if_qwzmac_scan_done_error);
    ifp=reset_scan(104);qwzmac_6_add_rule(&scan_sc.sixghz,5925,7125,160,0,23,0);
    qwx6_table_error=EIO;
    CHECK(qwx_scan(&scan_sc,0)==EIO && !scan_commands);
    CHECK(ifp->if_qwzmac_scan_done==104 && ifp->if_qwzmac_scan_done_error==EIO);
    CHECK(!ifp->if_qwzmac_scan_active && scan_sc.scan.state==ATH11K_SCAN_IDLE);
    qwx6_table_error=0;
    ifp=reset_scan(102);
    qwzmac_6_add_rule(&scan_sc.sixghz,5925,7125,160,0,23,0);
    CHECK(qwx_scan(&scan_sc,0)==0 && submitted_channels==62);
    CHECK(submitted_freqs[0]==2412 && submitted_freqs[1]==5180 && submitted_freqs[2]==5955);
    ifp=reset_scan(103);
    qwzmac_6_add_rule(&scan_sc.sixghz,5925,7125,160,0,23,0);
    ifp->if_qwzmac_scan_request.restricted=1;
    ifp->if_qwzmac_scan_request.channels[1/8]=1U<<(1%8);
    CHECK(qwx_scan(&scan_sc,0)==0 && submitted_channels==1 && submitted_freqs[0]==2412);
    ifp = reset_scan(11);
    ifp->if_qwzmac_scan_request.restricted=1;
    ifp->if_qwzmac_scan_request.channels[36/8] = 1U << (36%8);
    scan_sc.sc_vif.width_pending_count=2;
    CHECK(qwx_scan(&scan_sc,0)==0);
    CHECK(!scan_sc.sc_vif.width_pending_count);
    CHECK(ifp->if_qwzmac_scan_active==11 && !ifp->if_qwzmac_scan_pending);
    CHECK(!ifp->if_qwzmac_scan_done && submitted_channels==1 && submitted_freqs[0]==5180);
    CHECK(submitted_flags & WMI_SCAN_FLAG_PASSIVE);
    /* An existing hardware cycle cannot consume the next pending ticket. */
    ifp->if_qwzmac_scan_pending=1; ifp->if_qwzmac_scan_ticket=12;
    CHECK(qwx_scan(&scan_sc,0)==EBUSY && scan_sc.scan.state==ATH11K_SCAN_STARTING);
    CHECK(ifp->if_qwzmac_scan_active==11 && ifp->if_qwzmac_scan_pending);
    event(WMI_SCAN_EVENT_STARTED,0);
    CHECK(scan_sc.scan.state==ATH11K_SCAN_RUNNING && !ifp->if_qwzmac_scan_done);
    event(WMI_SCAN_EVENT_COMPLETED,WMI_SCAN_REASON_COMPLETED);
    CHECK(ifp->if_qwzmac_scan_done==11 && !ifp->if_qwzmac_scan_done_error);
    CHECK(!ifp->if_qwzmac_scan_active && ifp->if_qwzmac_scan_pending);
    CHECK(scan_sc.scan.state==ATH11K_SCAN_IDLE && scan_ended==1);
    CHECK(qwx_scan(&scan_sc,0)==0 && ifp->if_qwzmac_scan_active==12);
    event(WMI_SCAN_EVENT_STARTED,0);
    event(WMI_SCAN_EVENT_COMPLETED,WMI_SCAN_REASON_INTERNAL_FAILURE);
    CHECK(ifp->if_qwzmac_scan_done==12 && ifp->if_qwzmac_scan_done_error==EIO);
    /* Timeout, cancellation and failed submission never publish success. */
    ifp=reset_scan(20); CHECK(qwx_scan(&scan_sc,0)==0);
    qwx_mac_scan_finish(&scan_sc);
    CHECK(ifp->if_qwzmac_scan_done==20 && ifp->if_qwzmac_scan_done_error==ETIMEDOUT);
    ifp=reset_scan(21); CHECK(qwx_scan(&scan_sc,0)==0);
    event(WMI_SCAN_EVENT_STARTED,0); scan_sc.scan.state=ATH11K_SCAN_ABORTING;
    event(WMI_SCAN_EVENT_COMPLETED,WMI_SCAN_REASON_CANCELLED);
    CHECK(ifp->if_qwzmac_scan_done==21 && ifp->if_qwzmac_scan_done_error==ECANCELED);
    ifp=reset_scan(22); CHECK(qwx_scan(&scan_sc,0)==0);
    event(WMI_SCAN_EVENT_START_FAILED,0);
    CHECK(ifp->if_qwzmac_scan_done==22 && ifp->if_qwzmac_scan_done_error==EIO);
    ifp=reset_scan(23); scan_start_error=ENOMEM;
    CHECK(qwx_scan(&scan_sc,0)==ENOMEM && scan_sc.scan.state==ATH11K_SCAN_IDLE);
    CHECK(ifp->if_qwzmac_scan_done==23 && ifp->if_qwzmac_scan_done_error==ENOMEM);
    ifp=reset_scan(24); ifp->if_qwzmac_scan_request.restricted=1;
    CHECK(qwx_scan(&scan_sc,0)==EINVAL && scan_commands==0);
    CHECK(ifp->if_qwzmac_scan_done_error==EINVAL && scan_sc.scan.state==ATH11K_SCAN_IDLE);
    ifp=reset_scan(25); ifp->if_qwzmac_scan_request.active=1;
    ifp->if_qwzmac_scan_request.ssid_len=3;
    memcpy(ifp->if_qwzmac_scan_request.ssid,"abc",3);
    CHECK(qwx_scan(&scan_sc,0)==0 && submitted_channels==2);
    CHECK(!(submitted_flags & WMI_SCAN_FLAG_PASSIVE) && submitted_ssids==1);
    CHECK(memcmp(submitted_ssid,"abc",3)==0);
    event(WMI_SCAN_EVENT_STARTED,0); event(WMI_SCAN_EVENT_COMPLETED,WMI_SCAN_REASON_COMPLETED);

    /* Real completion must not enter net80211 BSS selection for WCL
     * discovery. No nodes/current AP in the result is deliberately valid. */
    for (unsigned reason=0; reason<3; ++reason) {
        ifp=reset_scan(30+reason);
        scan_sc.sc_ic.ic_state=IEEE80211_S_RUN;
        scan_sc.sc_ic.ic_opmode=IEEE80211_M_STA;
        scan_sc.sc_ic.ic_flags |= IEEE80211_F_BGSCAN;
        ifp->if_qwzmac_scan_request.restricted=1;
        ifp->if_qwzmac_scan_request.channels[1/8]=1U<<(1%8);
        CHECK(qwx_scan(&scan_sc,1)==0 && ifp->if_qwzmac_scan_cache);
        event(WMI_SCAN_EVENT_STARTED,0);
        if (reason==1) scan_sc.scan.state=ATH11K_SCAN_ABORTING;
        if (reason==2) qwx_mac_scan_finish(&scan_sc);
        else event(WMI_SCAN_EVENT_COMPLETED, reason==1 ?
            WMI_SCAN_REASON_CANCELLED : WMI_SCAN_REASON_COMPLETED);
        CHECK(scan_sc.sc_ic.ic_state==IEEE80211_S_RUN && scan_ended==0);
        CHECK(!(scan_sc.sc_ic.ic_flags & IEEE80211_F_BGSCAN));
        CHECK(!ifp->if_qwzmac_scan_cache && ifp->if_qwzmac_scan_done==30+reason);
        CHECK(ifp->if_qwzmac_scan_done_error==(reason==1 ? ECANCELED :
            reason==2 ? ETIMEDOUT : 0));
    }
    /* Failed hardware submission releases discovery ownership as well. */
    ifp=reset_scan(40); scan_start_error=ENOMEM;
    scan_sc.sc_ic.ic_state=IEEE80211_S_RUN;
    scan_sc.sc_ic.ic_opmode=IEEE80211_M_STA;
    scan_sc.sc_ic.ic_flags |= IEEE80211_F_BGSCAN;
    CHECK(qwx_scan(&scan_sc,1)==ENOMEM);
    CHECK(!ifp->if_qwzmac_scan_cache && !(scan_sc.sc_ic.ic_flags & IEEE80211_F_BGSCAN));
    CHECK(scan_sc.sc_ic.ic_state==IEEE80211_S_RUN && scan_ended==0);
    /* WCL disconnected discovery must not start an autonomous scan or
     * select a BSS between its limited channel batches, even after error. */
    for (unsigned reason=0; reason<4; ++reason) {
        ifp=reset_scan(50+reason);
        scan_sc.sc_ic.ic_state=IEEE80211_S_SCAN;
        scan_sc.sc_ic.ic_opmode=IEEE80211_M_STA;
        if (reason==3) scan_start_error=ENOMEM;
        CHECK(qwx_scan(&scan_sc,0)==(reason==3 ? ENOMEM : 0));
        if (reason!=3) {
            CHECK(ifp->if_qwzmac_scan_cache);
            event(WMI_SCAN_EVENT_STARTED,0);
            if (reason==1) scan_sc.scan.state=ATH11K_SCAN_ABORTING;
            if (reason==2) qwx_mac_scan_finish(&scan_sc);
            else event(WMI_SCAN_EVENT_COMPLETED,reason==1 ?
                WMI_SCAN_REASON_CANCELLED : WMI_SCAN_REASON_COMPLETED);
        }
        CHECK(scan_sc.scan.state==ATH11K_SCAN_IDLE && !scan_ended);
        CHECK(!ifp->if_qwzmac_scan_cache && !ifp->if_qwzmac_scan_active);
        CHECK(ifp->if_qwzmac_scan_done==50+reason);
        CHECK(ifp->if_qwzmac_scan_done_error==(reason==1 ? ECANCELED :
            reason==2 ? ETIMEDOUT : reason==3 ? ENOMEM : 0));
    }
    /* An explicit legacy join takes ownership before native completion. */
    ifp=reset_scan(60);scan_sc.sc_ic.ic_state=IEEE80211_S_SCAN;
    scan_sc.sc_ic.ic_opmode=IEEE80211_M_STA;
    CHECK(qwx_scan(&scan_sc,0)==0);ifp->if_qwzmac_scan_cache=0;
    event(WMI_SCAN_EVENT_STARTED,0);event(WMI_SCAN_EVENT_COMPLETED,WMI_SCAN_REASON_COMPLETED);
    CHECK(scan_ended==1 && ifp->if_qwzmac_scan_done==60);
    /* HeliPort/autonomous background scans retain the existing roaming path. */
    ifp=reset_scan(0); ifp->if_qwzmac_scan_pending=0;
    scan_sc.sc_ic.ic_state=IEEE80211_S_RUN;
    scan_sc.sc_ic.ic_opmode=IEEE80211_M_STA;
    scan_sc.sc_ic.ic_flags |= IEEE80211_F_BGSCAN;
    CHECK(qwx_scan(&scan_sc,1)==0 && !ifp->if_qwzmac_scan_cache);
    event(WMI_SCAN_EVENT_STARTED,0); event(WMI_SCAN_EVENT_COMPLETED,WMI_SCAN_REASON_COMPLETED);
    CHECK(scan_ended==1);
}
