// Minimal Windows network adapter FFI shim for Blood System Inspector.
// Uses GetAdaptersAddresses for identity/IP and GetIfTable2 for live counters.

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "network_win.h"

#define INSPECTOR_MAX_NET 32

typedef struct {
    uint32_t if_index;
    uint32_t if_type;
    uint32_t oper_status;
    uint64_t link_speed_bps;
    uint64_t rx_bytes;
    uint64_t tx_bytes;
    char name[256];
    char mac[32];
    char ipv4[64];
} NetAdapter;

static NetAdapter g_net[INSPECTOR_MAX_NET];
static int g_net_count = 0;
static SRWLOCK g_net_lock = SRWLOCK_INIT;

static void wide_to_utf8(const WCHAR *src, char *dst, size_t cap) {
    if (!dst || cap == 0) return;
    dst[0] = '\0';
    if (!src || !src[0]) return;
    int n = WideCharToMultiByte(CP_UTF8, 0, src, -1, dst, (int)cap, NULL, NULL);
    if (n <= 0) dst[0] = '\0';
    dst[cap - 1] = '\0';
}

static int copy_text(const char *src, uint8_t *buf, uint32_t cap) {
    if (!buf || cap == 0) return -1;
    buf[0] = 0;
    if (!src) return -1;
    size_t len = strlen(src);
    if (len >= cap) len = cap - 1;
    memcpy(buf, src, len);
    buf[len] = 0;
    return (int)len;
}

static int type_relevant(uint32_t t) {
    switch (t) {
        case IF_TYPE_ETHERNET_CSMACD:
        case IF_TYPE_IEEE80211:
        case IF_TYPE_PPP:
        case IF_TYPE_TUNNEL:
        case IF_TYPE_WWANPP:
        case IF_TYPE_WWANPP2:
            return 1;
        default:
            return 0;
    }
}

int inspector_network_refresh(void) {
    AcquireSRWLockExclusive(&g_net_lock);
    g_net_count = 0;

    ULONG size = 0;
    ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    ULONG rc = GetAdaptersAddresses(AF_UNSPEC, flags, NULL, NULL, &size);
    if (rc != ERROR_BUFFER_OVERFLOW || size == 0) {
        ReleaseSRWLockExclusive(&g_net_lock);
        return (rc == ERROR_NO_DATA) ? 0 : -1;
    }
    IP_ADAPTER_ADDRESSES *addrs = (IP_ADAPTER_ADDRESSES *)malloc(size);
    if (!addrs) {
        ReleaseSRWLockExclusive(&g_net_lock);
        return -1;
    }
    rc = GetAdaptersAddresses(AF_UNSPEC, flags, NULL, addrs, &size);
    if (rc != ERROR_SUCCESS) {
        free(addrs);
        ReleaseSRWLockExclusive(&g_net_lock);
        return (rc == ERROR_NO_DATA) ? 0 : -1;
    }

    PMIB_IF_TABLE2 table = NULL;
    if (GetIfTable2(&table) != NO_ERROR) table = NULL;

    for (IP_ADAPTER_ADDRESSES *p = addrs; p && g_net_count < INSPECTOR_MAX_NET; p = p->Next) {
        if (!type_relevant((uint32_t)p->IfType)) continue;
        if (p->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;

        NetAdapter *a = &g_net[g_net_count];
        ZeroMemory(a, sizeof(*a));
        a->if_index = (uint32_t)p->IfIndex;
        a->if_type = (uint32_t)p->IfType;

        char friendly[256];
        friendly[0] = '\0';
        wide_to_utf8(p->FriendlyName, friendly, sizeof(friendly));
        if (p->Description && p->Description[0]) {
            wide_to_utf8(p->Description, a->name, sizeof(a->name));
            if (a->name[0] == '\0' && friendly[0]) {
                snprintf(a->name, sizeof(a->name), "%s", friendly);
            }
        } else if (friendly[0]) {
            snprintf(a->name, sizeof(a->name), "%s", friendly);
        } else {
            snprintf(a->name, sizeof(a->name), "%s", "Network adapter");
        }

        size_t mac_len = p->PhysicalAddressLength;
        if (mac_len > 8) mac_len = 8;
        size_t pos = 0;
        for (size_t i = 0; i < mac_len && pos + 3 < sizeof(a->mac); i++) {
            int n = snprintf(a->mac + pos, sizeof(a->mac) - pos, i == 0 ? "%02X" : ":%02X", (unsigned)p->PhysicalAddress[i]);
            if (n <= 0) break;
            pos += (size_t)n;
        }

        for (IP_ADAPTER_UNICAST_ADDRESS *u = p->FirstUnicastAddress; u; u = u->Next) {
            if (!u->Address.lpSockaddr) continue;
            if (u->Address.lpSockaddr->sa_family == AF_INET) {
                const struct sockaddr_in *sa = (const struct sockaddr_in *)u->Address.lpSockaddr;
                const unsigned char *b = (const unsigned char *)&sa->sin_addr;
                snprintf(a->ipv4, sizeof(a->ipv4), "%u.%u.%u.%u", (unsigned)b[0], (unsigned)b[1], (unsigned)b[2], (unsigned)b[3]);
                break;
            }
        }

        a->oper_status = (uint32_t)p->OperStatus;
        a->link_speed_bps = (uint64_t)p->ReceiveLinkSpeed;
        if (table) {
            for (ULONG ri = 0; ri < table->NumEntries; ri++) {
                MIB_IF_ROW2 *row = &table->Table[ri];
                if (row->InterfaceIndex == (NET_IFINDEX)p->IfIndex) {
                    a->oper_status = (uint32_t)row->OperStatus;
                    a->link_speed_bps = (uint64_t)row->ReceiveLinkSpeed;
                    a->rx_bytes = (uint64_t)row->InOctets;
                    a->tx_bytes = (uint64_t)row->OutOctets;
                    break;
                }
            }
        }
        g_net_count++;
    }

    if (table) FreeMibTable(table);
    free(addrs);
    int count = g_net_count;
    ReleaseSRWLockExclusive(&g_net_lock);
    return count;
}

int inspector_network_count(void) {
    AcquireSRWLockShared(&g_net_lock);
    int count = g_net_count;
    ReleaseSRWLockShared(&g_net_lock);
    return count;
}

static NetAdapter *net_at_locked(int index) {
    if (index < 0 || index >= g_net_count) return NULL;
    return &g_net[index];
}

int inspector_network_name(int index, uint8_t *buf, uint32_t cap) {
    AcquireSRWLockShared(&g_net_lock);
    NetAdapter *a = net_at_locked(index);
    int rc = a ? copy_text(a->name, buf, cap) : -1;
    ReleaseSRWLockShared(&g_net_lock);
    return rc;
}

int inspector_network_mac(int index, uint8_t *buf, uint32_t cap) {
    AcquireSRWLockShared(&g_net_lock);
    NetAdapter *a = net_at_locked(index);
    int rc = (a && a->mac[0]) ? copy_text(a->mac, buf, cap) : -1;
    ReleaseSRWLockShared(&g_net_lock);
    return rc;
}

int inspector_network_ipv4(int index, uint8_t *buf, uint32_t cap) {
    AcquireSRWLockShared(&g_net_lock);
    NetAdapter *a = net_at_locked(index);
    int rc = (a && a->ipv4[0]) ? copy_text(a->ipv4, buf, cap) : -1;
    ReleaseSRWLockShared(&g_net_lock);
    return rc;
}

uint32_t inspector_network_if_type(int index) {
    AcquireSRWLockShared(&g_net_lock);
    NetAdapter *a = net_at_locked(index);
    uint32_t value = a ? a->if_type : 0u;
    ReleaseSRWLockShared(&g_net_lock);
    return value;
}

uint32_t inspector_network_oper_status(int index) {
    AcquireSRWLockShared(&g_net_lock);
    NetAdapter *a = net_at_locked(index);
    uint32_t value = a ? a->oper_status : 0u;
    ReleaseSRWLockShared(&g_net_lock);
    return value;
}

uint64_t inspector_network_link_speed_bps(int index) {
    AcquireSRWLockShared(&g_net_lock);
    NetAdapter *a = net_at_locked(index);
    uint64_t value = a ? a->link_speed_bps : 0u;
    ReleaseSRWLockShared(&g_net_lock);
    return value;
}

uint64_t inspector_network_receive_bytes(int index) {
    AcquireSRWLockShared(&g_net_lock);
    NetAdapter *a = net_at_locked(index);
    uint64_t value = a ? a->rx_bytes : 0u;
    ReleaseSRWLockShared(&g_net_lock);
    return value;
}

uint64_t inspector_network_transmit_bytes(int index) {
    AcquireSRWLockShared(&g_net_lock);
    NetAdapter *a = net_at_locked(index);
    uint64_t value = a ? a->tx_bytes : 0u;
    ReleaseSRWLockShared(&g_net_lock);
    return value;
}


