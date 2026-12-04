"""Use the production sequence check; old source extraction reproduces the bug."""
import pathlib, sys
source = pathlib.Path(sys.argv[1]).read_text()
name = '\nieee80211_rx_check_seq('
if name in source:
    start = source.rfind('\n', 0, source.index(name)) + 1
    end = source.index('\n}\n', start) + 3
    print(source[start:end])
else:
    start = source.index('\t/* duplicate detection (see 9.2.9) */')
    end = source.index('\n\tif (ic->ic_state > IEEE80211_S_SCAN)', start)
    body = source[start:end].replace('goto out;', 'return 1;')
    print('''static int ieee80211_rx_check_seq(struct ieee80211com *ic,
        struct ieee80211_node *ni, const struct ieee80211_frame *wh,
        struct ieee80211_rxinfo *rxi) {
        u_int16_t *orxseq, nrxseq;
        int hasqos=ieee80211_has_qos(wh);
        u_int8_t tid=hasqos ? ieee80211_get_qos(wh)&IEEE80211_QOS_TID : 0;
    ''' + body + '\n return 0;\n}')
