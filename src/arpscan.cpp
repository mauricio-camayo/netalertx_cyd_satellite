#include "arpscan.h"
#include <WiFi.h>
#include <map>
#include "lwip/etharp.h"
#include "lwip/netif.h"
#include "lwip/priv/tcpip_priv.h"  // tcpip_api_call()
#include "lwip/tcpip.h"

static const int BATCH = 8;          // < ARP_TABLE_SIZE, so replies aren't evicted before we read them
static const int REPLY_WAIT_MS = 300;

// lwIP isn't thread-safe: every etharp call runs on the tcpip thread.
struct ArpCall {
  struct tcpip_api_call_data call;  // must be first
  uint32_t self;                    // our IP, to find the station netif
  uint32_t ips[BATCH];
  int n;
  // results of a table read
  uint32_t gotIp[ARP_TABLE_SIZE];
  uint8_t gotMac[ARP_TABLE_SIZE][6];
  int got;
};

static struct netif* stationNetif(uint32_t self) {
  struct netif* nif;
  NETIF_FOREACH(nif) {
    if (ip4_addr_get_u32(netif_ip4_addr(nif)) == self) return nif;
  }
  return nullptr;
}

static err_t sendRequests(struct tcpip_api_call_data* d) {
  ArpCall* c = (ArpCall*)d;
  struct netif* nif = stationNetif(c->self);
  if (!nif) return ERR_IF;
  for (int i = 0; i < c->n; i++) {
    ip4_addr_t ip;
    ip4_addr_set_u32(&ip, c->ips[i]);
    etharp_request(nif, &ip);
  }
  return ERR_OK;
}

static err_t readTable(struct tcpip_api_call_data* d) {
  ArpCall* c = (ArpCall*)d;
  c->got = 0;
  for (size_t i = 0; i < ARP_TABLE_SIZE; i++) {
    ip4_addr_t* ip;
    struct netif* nif;
    struct eth_addr* eth;
    if (etharp_get_entry(i, &ip, &nif, &eth)) {
      c->gotIp[c->got] = ip4_addr_get_u32(ip);
      memcpy(c->gotMac[c->got], eth->addr, 6);
      c->got++;
    }
  }
  return ERR_OK;
}

static String macStr(const uint8_t* m) {
  char buf[18];
  snprintf(buf, sizeof(buf), "%02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1], m[2], m[3], m[4], m[5]);
  return buf;
}

std::vector<Host> arpSweep() {
  std::map<uint32_t, String> found;  // ip (network order) -> mac
  ArpCall c = {};
  c.self = (uint32_t)WiFi.localIP();
  // A wider subnet would take minutes at this pace; sweep our own /24 only.
  uint32_t base = ntohl(c.self) & 0xFFFFFF00;

  for (uint32_t host = 1; host < 255; host += BATCH) {
    c.n = 0;
    for (uint32_t h = host; h < host + BATCH && h < 255; h++) {
      uint32_t ip = htonl(base | h);
      if (ip != c.self) c.ips[c.n++] = ip;
    }
    tcpip_api_call(sendRequests, &c.call);
    delay(REPLY_WAIT_MS);
    tcpip_api_call(readTable, &c.call);
    for (int i = 0; i < c.got; i++) found[c.gotIp[i]] = macStr(c.gotMac[i]);
  }

  std::vector<Host> hosts;
  for (auto& [ip, mac] : found) hosts.push_back({mac, IPAddress(ip).toString()});
  String self = WiFi.macAddress();
  self.toLowerCase();
  hosts.push_back({self, WiFi.localIP().toString()});
  return hosts;
}
