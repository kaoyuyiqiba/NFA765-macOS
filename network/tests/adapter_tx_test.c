/* Production adapter and real compat FIFO/mbufs, including wake boundaries. */
#include "../build/test/adapter_tx_impl.c"
#undef m_devget
static struct qwx_softc tx_sc;
static unsigned allocations, notifications;
static int allocation_fails;
#define CHECK(c) do { ++*checks; if (!(c)) { ++*failures; \
 qwzmac_log("FAIL adapter TX %d: %s\n", __LINE__, #c); } } while (0)
struct mbuf *nfa_test_tx_devget(char *data, int length, int off)
{
 ++allocations;
 return allocation_fails ? NULL : m_devget(data, length, off);
}
static void ready(struct ifnet *ifp)
{
 (void)ifp; ++notifications;
}
void test_adapter_tx(int *checks, int *failures)
{
 memset(&tx_sc, 0, sizeof(tx_sc));
 struct qwzmac_dev dev = {.dev=(struct device *)&tx_sc,.attached=1};
 struct ifnet *ifp = &tx_sc.sc_ic.ic_if;
 uint8_t frame[64]={0};
 ifq_init(&ifp->if_snd, ifp, 0);
 ifp->if_flags=IFF_UP|IFF_RUNNING; ifp->if_link_state=LINK_STATE_UP;
 tx_sc.sc_ic.ic_state=IEEE80211_S_RUN;
 ifp->if_qwzmac_tx_ready=ready;
 ifp->if_snd.ifq_maxlen=4;
 allocations=notifications=0;allocation_fails=0;
 CHECK(qwzmac_qwz_output(NULL,frame,sizeof(frame))==ENXIO);
 CHECK(qwzmac_qwz_output(&dev,frame,13)==EMSGSIZE && allocations==0);
 ifp->if_flags=0;
 CHECK(qwzmac_qwz_output(&dev,frame,sizeof(frame))==ENETDOWN && allocations==0);
 ifp->if_flags=IFF_UP|IFF_RUNNING;
 for (unsigned i=0;i<4;++i) CHECK(qwzmac_qwz_output(&dev,frame,sizeof(frame))==0);
 CHECK(ifp->if_snd.ifq_len==4 && allocations==4);
 for (unsigned i=0;i<20;++i) CHECK(qwzmac_qwz_output(&dev,frame,sizeof(frame))==EAGAIN);
 CHECK(allocations==4 && ifp->if_snd.ifq_len==4 && ifp->if_qwzmac_tx_blocked);
 CHECK(tx_sc.flow_diag.tx_bridge_accepted==4 && tx_sc.flow_diag.tx_bridge_bytes==256);
 CHECK(tx_sc.flow_diag.tx_bridge_small==4 && tx_sc.flow_diag.tx_bridge_retries==20);
 CHECK(tx_sc.flow_diag.tx_bridge_errors==1);
 CHECK(ifp->if_snd.ifq_qdrops==0 && ifp->if_oerrors==0);
 m_freem(ifq_dequeue(&ifp->if_snd));
 CHECK(notifications==0 && ifp->if_qwzmac_tx_blocked);
 m_freem(ifq_dequeue(&ifp->if_snd));
 CHECK(notifications==1 && !ifp->if_qwzmac_tx_blocked);
 m_freem(ifq_dequeue(&ifp->if_snd));m_freem(ifq_dequeue(&ifp->if_snd));
 CHECK(notifications==1 && ifp->if_snd.ifq_len==0);
 for(unsigned cycle=0;cycle<8;++cycle) {
  for(unsigned i=0;i<4;++i) CHECK(qwzmac_qwz_output(&dev,frame,sizeof(frame))==0);
  CHECK(qwzmac_qwz_output(&dev,frame,sizeof(frame))==EAGAIN);
  CHECK(ifp->if_qwzmac_tx_blocked);
  CHECK(ifq_purge(&ifp->if_snd)==4 && !ifp->if_qwzmac_tx_blocked);
 }
 CHECK(notifications==1); /* down/purge must not wake an old connection */
 allocation_fails=1;
 CHECK(qwzmac_qwz_output(&dev,frame,sizeof(frame))==ENOBUFS);
 CHECK(ifp->if_oerrors==1 && !ifp->if_qwzmac_tx_blocked && !ifp->if_snd.ifq_len);
 CHECK(tx_sc.flow_diag.tx_bridge_errors==2);
 allocation_fails=0;
 /* Odd and single-slot FIFO low-water thresholds must also recover. */
 for(unsigned capacity=1;capacity<=7;capacity+=2) {
  ifp->if_snd.ifq_maxlen=capacity;
  for(unsigned i=0;i<capacity;++i) CHECK(!qwzmac_qwz_output(&dev,frame,sizeof(frame)));
  CHECK(qwzmac_qwz_output(&dev,frame,sizeof(frame))==EAGAIN);
  unsigned before=notifications;
  while(ifp->if_snd.ifq_len) m_freem(ifq_dequeue(&ifp->if_snd));
  CHECK(notifications==before+1 && !ifp->if_qwzmac_tx_blocked);
 }
 ifq_purge(&ifp->if_snd);
}
