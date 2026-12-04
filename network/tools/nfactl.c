/*
 * nfactl: talk to Nfa765Wifi the way HeliPort does (kext/heliport.h), for
 * testing and for use without HeliPort.
 *
 *   nfactl info             driver, firmware, interface
 *   nfactl status           state and the current network
 *   nfactl scan             networks seen (and start a background scan)
 *   nfactl join SSID        join; asks for the passphrase (empty = open)
 *   nfactl leave            forget the network, scan only
 *   nfactl power on|off     radio on/off
 *
 * The passphrase is read from the terminal, never from the command line
 * (other users can see command lines in ps).
 *
 * Build: clang -Wall -O2 -framework IOKit -framework CoreFoundation \
 *            tools/nfactl.c -o build/nfactl
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <IOKit/IOKitLib.h>
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/network/IONetworkLib.h>
#include <IOKit/network/IONetworkStats.h>
#include <readpassphrase.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <inttypes.h>
#include <time.h>
#include <errno.h>
#include "txtrace_json.h"

#include "../kext/heliport.h"
#include "../compat/include/qwzmac/phy_diag.h"
#include "../compat/include/qwzmac/flow_diag.h"


static int trace_get(io_connect_t con,uint64_t after,struct qwzmac_tx_trace_page *p)
{
 size_t n=sizeof(*p);kern_return_t err=IOConnectCallMethod(con,QWZ_IOCTL_TX_TRACE,&after,1,NULL,0,NULL,NULL,p,&n);
 if(err){fprintf(stderr,"txtrace request failed 0x%x (requires 0.6.1 and NfaTxTrace)\n",err);return 1;}
 if(n!=sizeof(*p) || p->version!=QWZMAC_TX_TRACE_VERSION || p->size!=sizeof(*p) || p->count>QWZMAC_TX_TRACE_PAGE){fprintf(stderr,"txtrace ABI rejected\n");return 1;}
 return 0;
}
static double trace_now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec/1e9;}
static int cmd_txtrace(io_connect_t con,int follow,uint64_t value)
{
 struct qwzmac_tx_trace_page *p=calloc(1,sizeof(*p));if(!p)return 1;
 int rc=trace_get(con,follow?0:value,p);if(rc){free(p);return rc;}
 if(!follow){rc=txtrace_print(p,sizeof(*p));free(p);return rc;}
 if(!p->enabled){fprintf(stderr,"NfaTxTrace is disabled\n");free(p);return 1;}
 uint64_t after=p->newest_event,output_budget=1024;double end=trace_now()+value;
 p->count=0;p->next_event=after;p->missed_events=0;txtrace_print(p,sizeof(*p));
 do {
  for(unsigned batch=0;batch<64;++batch){
   if((rc=trace_get(con,after,p)))goto done;
   if(p->newest_event<after){fprintf(stderr,"TX trace counter reset; end capture\n");rc=1;goto done;}
   if(!p->count)break;
   output_budget+=1024+(uint64_t)p->count*1600;
   if(output_budget>64*1024*1024){fprintf(stderr,"TX trace reached bounded 64 MiB output estimate; capture incomplete\n");rc=3;goto done;}
   if((rc=txtrace_print(p,sizeof(*p))))goto done;
   if(p->next_event<=after){fprintf(stderr,"TX trace cursor did not advance\n");rc=1;goto done;}
   after=p->next_event;if(after>=p->newest_event)break;
  }
  usleep(50000);
 }while(trace_now()<end);
 done:free(p);return rc;
}
static int trace_uint(const char *s,uint64_t *n)
{char *end=NULL;errno=0;if(!s || !*s || *s=='-')return 1;*n=strtoull(s,&end,10);return errno || !end || *end;}
static int trace_file(const char *path)
{
 FILE *f=fopen(path,"rb");if(!f){perror(path);return 1;}
 struct qwzmac_tx_trace_page *p=calloc(1,sizeof(*p));if(!p){fclose(f);return 1;}
 size_t n=fread(p,1,sizeof(*p),f);int extra=fgetc(f),err=ferror(f);fclose(f);
 int rc=(extra!=EOF || err)?1:txtrace_print(p,n);free(p);return rc;
}

static const char *states[] = { "INIT", "SCAN", "AUTH", "ASSOC", "RUN" };
static const char *phys[] = { "11a", "11b", "11g", "11n", "11ac", "11ax" };

/* Match the actual backend class. Native mode keeps IOClass=Nfa765Wifi;
 * only the optional HeliPort fallback publishes IOClass=itlwm. */
static io_connect_t
open_driver(void)
{
	io_iterator_t it;
	io_service_t s;
	io_connect_t con = 0;

	if (IOServiceGetMatchingServices(kIOMainPortDefault,
	    IOServiceMatching("Nfa765Wifi"), &it) != KERN_SUCCESS)
		return 0;
	while (con == 0 && (s = IOIteratorNext(it)) != 0) {
		if (IOServiceOpen(s, mach_task_self(), 0, &con) != KERN_SUCCESS)
			con = 0;
		IOObjectRelease(s);
	}
	IOObjectRelease(it);
	return con;
}

static kern_return_t
get(io_connect_t con, uint32_t id, void *buf, size_t len)
{
	kern_return_t result = IOConnectCallStructMethod(con, id, NULL, 0, buf, &len);
	if (result == kIOReturnExclusiveAccess)
		fprintf(stderr, "Native Wi-Fi owns the interface. Use the macOS Wi-Fi menu, wdutil info or system_profiler SPAirPortDataType.\n");
	else if (result != KERN_SUCCESS)
		fprintf(stderr, "Driver request %u failed: 0x%x\n", id, result);
	return result;
}

static kern_return_t
set(io_connect_t con, uint32_t id, void *buf, size_t len)
{
	return IOConnectCallStructMethod(con, id | HP_IOCTL_MASK, buf, len,
	    NULL, NULL);
}

static void
print_mac(const uint8_t *m)
{
	printf("%02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1], m[2], m[3], m[4],
	    m[5]);
}

static const char *
security(const struct hp_network_info *n)
{
	/* net80211 values: PROTO_RSN 1, PROTO_WPA 2; AKM_8021X 1, AKM_PSK 2 */
	if (n->supported_rsnprotos == 0)
		return "open/WEP";
	if (n->rsn_akms & 1)
		return "802.1X";
	if (n->rsn_akms & (2 | 8))
		return (n->supported_rsnprotos & 1) ? "WPA2-PSK" : "WPA-PSK";
	return "WPA3/other";
}

static int
cmd_info(io_connect_t con)
{
	struct hp_driver_info di;

	if (get(con, HP_IOCTL_DRIVER_INFO, &di, sizeof(di)) != KERN_SUCCESS)
		return 1;
	printf("driver:    %.32s (API %u)\nfirmware:  %.32s\ninterface: %.32s\n",
	    di.driver_version, di.version, di.fw_version,
	    di.bsd_name[0] ? di.bsd_name : "(not published yet)");
	return 0;
}

static int
cmd_phy(io_connect_t con)
{
    struct qwzmac_phy_diagnostics d={0};
    size_t size=sizeof(d);
    kern_return_t error=IOConnectCallStructMethod(con,QWZ_IOCTL_PHY_DIAGNOSTICS,NULL,0,&d,&size);
    if (error || size!=sizeof(d) || d.version!=QWZMAC_PHY_DIAG_VERSION || d.size!=sizeof(d)) {
        fprintf(stderr,"Read-only PHY snapshot requires Nfa765Wifi 0.5.2 or newer (error 0x%x). Interface ownership was not changed.\n",error);
        return 1;
    }
    printf("{\n");
#define P(field) printf("  \"" #field "\": %" PRIu64 ",\n",(uint64_t)d.field)
    P(version); P(size); P(ppdu_messages); P(ppdu_not_run); P(ppdu_malformed); P(ppdu_wrong_pdev);
    P(user_rates); P(wrong_peer); P(unsupported_rate); P(accepted_rates);
    P(recoveries); P(width_recoveries); P(width_upgrades_held); P(beacon_misses);
    P(run_exits); P(run_entries); P(last_run_exit_ns); P(sample_age_ns); P(rate_bps);
    P(last_payload_size); P(last_packet_size); P(last_tag); P(last_tlv_size);
    P(last_rate_flags); P(last_rate_info1); P(last_peer); P(expected_peer);
    P(state); P(pending_state); P(last_exit_state); P(last_exit_arg);
    P(channel); P(planned_width); P(advertised_width); P(active_width); P(started_mode); P(started_center_mhz);
    P(local_he_width); P(ap_he_width); P(local_vht_caps); P(ap_vht_caps);
    P(local_rx80); P(local_tx80); P(local_rx160); P(local_tx160);
    P(ap_rx80); P(ap_tx80); P(ap_rx160); P(ap_tx160);
    P(ap_vht_width); P(ap_vht_center0); P(ap_vht_center1);
    P(tx_phy); P(tx_width); P(tx_mcs); P(tx_nss); P(tx_gi_ns); P(tx_ru_tones);
    P(allowed80_mask); P(allowed160_mask); P(max_bw_5ghz); P(reg_rule_count);
    P(rx_deauth); P(rx_disassoc); P(scan_state); P(scan_active);
    P(state_failures); P(peer_assoc_sent); P(peer_assoc_confirmed); P(last_state_failure_ns);
    P(last_failed_state); P(last_state_errno); P(last_node_flags);
    P(last_peer_mode); P(last_peer_nss); P(last_peer_flags); P(last_peer_he_mcs_count);
    P(assoc_fallbacks); P(assoc_fallback_width);
#undef P
    printf("  \"rules\": [");
    for (unsigned i=0;i<d.reg_rule_count && i<QWZMAC_PHY_DIAG_RULES;++i) {
        const struct qwzmac_phy_reg_rule *r=&d.rules[i];
        printf("%s{\"start_mhz\":%u,\"end_mhz\":%u,\"max_bw\":%u,\"flags\":%u}",
            i ? "," : "",r->start_mhz,r->end_mhz,r->max_bw,r->flags);
    }
    printf("]\n}\n");
    return 0;
}

static int
cmd_flow(io_connect_t con)
{
    struct qwzmac_flow_diagnostics d={0};
    size_t size=sizeof(d);
    kern_return_t error=IOConnectCallStructMethod(con,QWZ_IOCTL_FLOW_DIAGNOSTICS,NULL,0,&d,&size);
    if (error || size!=sizeof(d) || d.version!=QWZMAC_FLOW_DIAG_VERSION || d.size!=sizeof(d)) {
        fprintf(stderr,"Read-only flow snapshot requires Nfa765Wifi 0.6.1 (error 0x%x).\n",error);
        return 1;
    }
    printf("{\n");
#define P(field) printf("  \"" #field "\": %" PRIu64 ",\n",(uint64_t)d.field)
    P(version); P(size); P(state); P(qfull_mask); P(fifo_len); P(fifo_maxlen); P(output_active);
    P(fifo_drops); P(output_errors); P(input_errors); P(rx_hw_dup_validated);
    P(rx_same_seq_drops); P(rx_sw_duplicates); P(rx_bad_cookie); P(rx_bad_route);
    P(rx_process_errors); P(rx_to_net80211); P(tx_ring_size); P(rx_budget_yields);
    P(rx_poll_budget); P(tx_tqm_bytes); P(tx_acked_bytes); P(tx_retry_msdu); P(tx_retry_attempts);
    P(tx_rate_valid); P(tx_rate_invalid); P(tx_latency_max_ns); P(tx_unknown_completion);
    P(last_tx_rate_raw); P(last_tx_try); P(last_tx_peer); P(last_tx_tid);
    P(init_stage); P(init_error); P(init_fail_stage); P(init_attempts); P(init_failures);
    P(dma_alloc_count); P(dma_alloc_bytes); P(dma_failures); P(dma_last_failed_size);
    P(dma_last_failed_alignment); P(dma_last_error);
    P(tx_bridge_accepted); P(tx_bridge_retries); P(tx_bridge_errors); P(tx_bridge_bytes); P(tx_bridge_small);
    P(rx_bridge_packets); P(rx_bridge_bytes); P(rx_bridge_small); P(rx_bridge_errors);
    P(rx_refill_requested); P(rx_refill_posted); P(rx_refill_shortfalls);
    P(tx_dma_checks); P(tx_dma_mismatches); P(tx_dma_unchecked);
    P(wmm_updates); P(wmm_commands); P(wmm_failures); P(wmm_last_error); P(wmm_source);
#undef P
#define A(field) do { printf("  \"" #field "\": ["); \
    for (unsigned i=0;i<sizeof(d.field)/sizeof(d.field[0]);++i) \
        printf("%s%" PRIu64,i ? "," : "",(uint64_t)d.field[i]); \
    printf("]"); } while (0)
    A(rx_reaped); printf(",\n"); A(tx_submitted); printf(",\n");
    A(tx_released); printf(",\n"); A(tx_queued); printf(",\n");
    A(rx_reo_errors); printf(",\n"); A(tx_tqm_status); printf(",\n");
    A(tx_htt_status); printf(",\n"); A(tx_try_hist); printf(",\n");
    A(tx_latency_hist); printf(",\n"); A(tx_pkt_type); printf(",\n");
    A(tx_bw); printf(",\n"); A(tx_mcs); printf(",\n"); A(tx_gi); printf(",\n");
    A(tx_tid); printf(",\n"); A(wmm_cwmin); printf(",\n"); A(wmm_cwmax); printf(",\n");
    A(wmm_aifs); printf(",\n"); A(wmm_txop); printf(",\n"); A(wmm_acm); printf(",\n");
    A(wmm_no_ack); printf(",\n");
    A(tx_class_packets); printf(",\n"); A(tx_class_bytes); printf(",\n"); A(tx_class_retries); printf(",\n");
    A(tx_class_latency_max_ns); printf(",\n"); A(tx_class_latency_hist); printf(",\n"); A(tx_class_status); printf("\n}\n");
#undef A
    return 0;
}

static int
cmd_status(io_connect_t con)
{
	struct hp_state st;
	struct hp_power pw;
	struct hp_sta_info si;

	if (get(con, HP_IOCTL_POWER, &pw, sizeof(pw)) != KERN_SUCCESS ||
	    get(con, HP_IOCTL_STATE, &st, sizeof(st)) != KERN_SUCCESS)
		return 1;
	printf("radio:     %s\nstate:     %s\n", pw.enabled ? "on" : "off",
	    st.state >= 0 && st.state <= 4 ? states[st.state] : "?");
	if (get(con, HP_IOCTL_STA_INFO, &si, sizeof(si)) != KERN_SUCCESS)
		return 0;
	printf("network:   \"%.32s\" bssid ", si.ssid);
	print_mac(si.bssid);
	printf("\nchannel:   %u, %u MHz, %s, MCS %d, %u Mbit/s\n", si.channel,
	    si.band_width, si.op_mode >= 0 && si.op_mode <= 5 ?
	    phys[si.op_mode] : "?", si.cur_mcs, si.rate);
	printf("signal:    %d dBm, noise %d dBm\n", si.rssi, si.noise);
	return 0;
}

static int
cmd_scan(io_connect_t con)
{
	struct hp_version_only v = { HP_IOCTL_VERSION };
	struct hp_network_info n;
	int count = 0;

	while (get(con, HP_IOCTL_SCAN_RESULT, &n, sizeof(n)) == KERN_SUCCESS) {
		printf("%4d dBm  ch %3u  ", n.rssi, n.channel);
		print_mac(n.bssid);
		printf("  %-10s \"%.32s\"\n", security(&n), n.ssid);
		count++;
	}
	printf("%d networks\n", count);
	set(con, HP_IOCTL_SCAN, &v, sizeof(v));
	return 0;
}

static int
cmd_join(io_connect_t con, const char *ssid)
{
	struct hp_associate as;
	kern_return_t kr;

	if (strlen(ssid) == 0 || strlen(ssid) > HP_NWID_LEN) {
		fprintf(stderr, "SSID must be 1..32 bytes\n");
		return 1;
	}
	memset(&as, 0, sizeof(as));
	as.version = HP_IOCTL_VERSION;
	memcpy(as.nwid.nwid, ssid, strlen(ssid));
	as.nwid.len = (unsigned)strlen(ssid);
	if (readpassphrase("Passphrase (empty for an open network): ",
	    as.wpa_key.key, sizeof(as.wpa_key.key), RPP_REQUIRE_TTY) == NULL) {
		fprintf(stderr, "cannot read the passphrase\n");
		return 1;
	}
	as.wpa_key.len = (unsigned)strlen(as.wpa_key.key);
	printf("joining \"%s\"...\n", ssid);
	kr = set(con, HP_IOCTL_ASSOCIATE, &as, sizeof(as));
	memset_s(&as, sizeof(as), 0, sizeof(as));
	if (kr != KERN_SUCCESS) {
		fprintf(stderr, "join failed: 0x%x\n", kr);
		return 1;
	}
	for (int i = 0; i < 20; i++) {
		struct hp_state st;

		sleep(1);
		if (get(con, HP_IOCTL_STATE, &st, sizeof(st)) == KERN_SUCCESS &&
		    st.state == 4) {
			printf("associated after %d s\n", i + 1);
			return cmd_status(con);
		}
	}
	fprintf(stderr, "not associated after 20 s (wrong passphrase?)\n");
	return 1;
}

/* Public, read-only IONetworkData: includes drops before backend submission. */
static int
cmd_queue(void)
{
    io_iterator_t iterator = IO_OBJECT_NULL;
    io_service_t service;
    int found = 0;
    if (IOServiceGetMatchingServices(kIOMainPortDefault,
        IOServiceMatching("QwzAirportEthernet"), &iterator) != KERN_SUCCESS)
        return 1;
    while ((service = IOIteratorNext(iterator))) {
        io_connect_t connection = IO_OBJECT_NULL;
        IOReturn error = IONetworkOpen(service, &connection);
        if (error == kIOReturnSuccess) {
            IONDHandle handle;
            IOOutputQueueStats stats = {0};
            UInt32 size = sizeof(stats);
            error = IONetworkGetDataHandle(connection, kIOOutputQueueStatsKey, &handle);
            if (error == kIOReturnSuccess)
                error = IONetworkReadData(connection, handle, (UInt8 *)&stats, &size);
            if (error == kIOReturnSuccess && size != sizeof(stats))
                error = kIOReturnBadArgument;
            if (error == kIOReturnSuccess) {
                printf("{\"capacity\":%u,\"size\":%u,\"peak\":%u,"
                    "\"drops\":%u,\"output\":%u,\"retry\":%u,\"stall\":%u}\n",
                    stats.capacity, stats.size, stats.peakSize, stats.dropCount,
                    stats.outputCount, stats.retryCount, stats.stallCount);
                found = 1;
            }
            IONetworkClose(connection);
        }
        if (error != kIOReturnSuccess)
            fprintf(stderr, "Read native output queue: 0x%x\n", error);
        IOObjectRelease(service);
        if (found) break;
    }
    IOObjectRelease(iterator);
    return !found;
}

/* No user client or work-loop call: read last bounded front snapshot. */
static int cmd_native(void)
{
 io_service_t service=IOServiceGetMatchingService(kIOMainPortDefault,IOServiceMatching("QwzAirport"));
 if (!service) { fprintf(stderr,"Native Wi-Fi service absent.\n"); return 1; }
 CFTypeRef obj=IORegistryEntryCreateCFProperty(service,CFSTR("NfaNativeDebug"),kCFAllocatorDefault,0);
 IOObjectRelease(service);
 if (!obj || CFGetTypeID(obj)!=CFDictionaryGetTypeID()) {
  if(obj)CFRelease(obj); fprintf(stderr,"Native Debug snapshot not published yet (needs associated beacons).\n");return 1;
 }
 const char *names[]={"sample_uptime_ns","tx_accepted","tx_retry","tx_down","tx_length","tx_alloc","tx_copy","tx_backend",
  "rx_accepted","rx_down","rx_length","rx_alloc","rx_copy","rx_handoff"};
 printf("{");
 for (unsigned i=0;i<sizeof(names)/sizeof(names[0]);++i) {
  CFStringRef key=CFStringCreateWithCString(NULL,names[i],kCFStringEncodingUTF8);
  CFTypeRef value=CFDictionaryGetValue((CFDictionaryRef)obj,key); int64_t n=0;
  if(value && CFGetTypeID(value)==CFNumberGetTypeID()) CFNumberGetValue((CFNumberRef)value,kCFNumberSInt64Type,&n);
  printf("%s\"%s\":%" PRId64,i ? "," : "",names[i],n);CFRelease(key);
 }
 printf("}\n");CFRelease(obj);return 0;
}

/* Read the bounded passive-discovery snapshot without starting a scan. */
static int cmd_sixghz(void)
{
 io_service_t service=IOServiceGetMatchingService(kIOMainPortDefault,IOServiceMatching("Nfa765Wifi"));
 if(!service)return 1;
 CFTypeRef value=IORegistryEntryCreateCFProperty(service,CFSTR("Nfa6GHzDebug"),NULL,0);
 IOObjectRelease(service);
 if(!value || CFGetTypeID(value)!=CFStringGetTypeID()) {if(value)CFRelease(value);fprintf(stderr,"6GHz snapshot not available (requires 0.6.5 DEBUG).\n");return 1;}
 char buffer[1024];int ok=CFStringGetCString(value,buffer,sizeof(buffer),kCFStringEncodingUTF8);
 CFRelease(value);if(!ok)return 1;puts(buffer);return 0;
}

int
main(int argc, char **argv)
{
	io_connect_t con;
	int rc = 2;

	if (argc < 2)
		goto usage;
	if (strcmp(argv[1], "txtrace-snapshot") == 0 && argc==3) return trace_file(argv[2]);
	if (strcmp(argv[1], "queue") == 0) return cmd_queue();
    if (strcmp(argv[1], "native") == 0) return cmd_native();
    if (strcmp(argv[1], "sixghz") == 0 && argc==2) return cmd_sixghz();
	if ((con = open_driver()) == 0) {
		fprintf(stderr, "Nfa765Wifi service not found or not "
		    "opened\n");
		return 1;
	}
    if ((!strcmp(argv[1],"txtrace") || !strcmp(argv[1],"txtrace-follow")) && argc<=3) {
        int follow=!strcmp(argv[1],"txtrace-follow");uint64_t value=follow?75:0;
        if((argc==3 && trace_uint(argv[2],&value)) || (follow && (!value || value>3600))) {fprintf(stderr,"Invalid TX trace cursor/duration\n");rc=1;}
        else rc=cmd_txtrace(con,follow,value);
    } else if (strcmp(argv[1], "rx-budget") == 0 && argc == 3) {
        char *end = NULL;
        unsigned long value = strtoul(argv[2], &end, 10);
        if (!*argv[2] || !end || *end || value > 1024) {
            fprintf(stderr, "rx-budget must be 0..1024; 0 = full drain, default 64.\n");
            rc = 1;
        } else {
            uint64_t budget = value;
            kern_return_t error = IOConnectCallScalarMethod(con, QWZ_IOCTL_RX_POLL_BUDGET,
                &budget, 1, NULL, NULL);
            if (error) fprintf(stderr, "rx-budget: 0x%x (0.6.1 and administrator access required)\n", error);
            rc = error != KERN_SUCCESS;
            if (!rc) printf("RX budget = %lu (until reboot; no firmware restart).\n", value);
        }
    } else if (strcmp(argv[1], "mode") == 0 && argc == 3 && strcmp(argv[2], "heliport") == 0) {
		kern_return_t error = IOConnectCallMethod(con, QWZ_IOCTL_HELIPORT_MODE,
		    NULL, 0, NULL, 0, NULL, NULL, NULL, NULL);
		if (error == kIOReturnUnsupported)
			fprintf(stderr, "This loaded driver does not support safe parked handover; reboot into Ethernet mode.\n");
		else if (error) fprintf(stderr, "mode switch: 0x%x (administrator access required)\n", error);
		else {
			io_service_t service = IO_OBJECT_NULL;
			error = IOConnectGetService(con, &service);
			int ready = 0;
			for (unsigned poll = 0; !error && poll < 300; ++poll) {
				CFTypeRef value = IORegistryEntryCreateCFProperty(service,
				    CFSTR("QwzModeSwitch"), kCFAllocatorDefault, 0);
				if (value && CFGetTypeID(value) == CFStringGetTypeID()) {
					ready = CFEqual(value, CFSTR("HeliPort"));
					if (!ready && !CFEqual(value, CFSTR("requested"))) {
						char text[160];
						if (CFStringGetCString(value, text, sizeof(text), kCFStringEncodingUTF8))
							fprintf(stderr, "mode switch: %s\n", text);
						error = kIOReturnError;
					}
				}
				if (value) CFRelease(value);
				if (ready || error) break;
				usleep(200000);
			}
			if (service) IOObjectRelease(service);
			if (!ready && !error) { fprintf(stderr, "mode switch timed out\n"); error = kIOReturnTimeout; }
			if (ready) printf("HeliPort mode ready. Native mode returns after reboot.\n");
		}
		rc = error != KERN_SUCCESS;
	} else if (strcmp(argv[1], "info") == 0)
		rc = cmd_info(con);
	else if (strcmp(argv[1], "phy") == 0)
		rc = cmd_phy(con);
	else if (strcmp(argv[1], "flow") == 0)
		rc = cmd_flow(con);
	else if (strcmp(argv[1], "status") == 0)
		rc = cmd_status(con);
	else if (strcmp(argv[1], "scan") == 0)
		rc = cmd_scan(con);
	else if (strcmp(argv[1], "join") == 0 && argc == 3)
		rc = cmd_join(con, argv[2]);
	else if (strcmp(argv[1], "leave") == 0) {
		struct hp_disassociate d;

		memset(&d, 0, sizeof(d));
		d.version = HP_IOCTL_VERSION;
		rc = set(con, HP_IOCTL_DISASSOCIATE, &d, sizeof(d)) != KERN_SUCCESS;
	} else if (strcmp(argv[1], "power") == 0 && argc == 3) {
		struct hp_power p = { HP_IOCTL_VERSION,
		    strcmp(argv[2], "on") == 0, 0 };
		rc = set(con, HP_IOCTL_POWER, &p, sizeof(p)) != KERN_SUCCESS;
	}
	IOServiceClose(con);
	if (rc != 2)
		return rc;
usage:
	fprintf(stderr, "usage: nfactl txtrace [after_event] | txtrace-follow [seconds] | txtrace-snapshot FILE | rx-budget 0..1024 | sixghz | native | queue | flow | phy | info | status | scan | join SSID | "
	    "leave | power on|off | mode heliport\n");
	return 2;
}
