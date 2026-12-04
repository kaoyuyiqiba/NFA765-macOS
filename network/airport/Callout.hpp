/* Public IOKit callouts, separate work-loop gate per worker. GPL-2.0-only. */
#ifndef NFA_AIRPORT_CALLOUT_HPP
#define NFA_AIRPORT_CALLOUT_HPP
#include <kern/thread_call.h>
struct nfa_airport_call;
using nfa_airport_call_t = nfa_airport_call *;
nfa_airport_call_t nfa_airport_call_allocate(thread_call_func_t, void *);
bool nfa_airport_call_enter_delayed(nfa_airport_call_t, uint64_t);
bool nfa_airport_call_enter(nfa_airport_call_t);
bool nfa_airport_call_cancel(nfa_airport_call_t);
bool nfa_airport_call_cancel_wait(nfa_airport_call_t);
bool nfa_airport_call_free(nfa_airport_call_t);
#endif
