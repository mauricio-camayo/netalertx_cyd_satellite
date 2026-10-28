#include "canary.h"
#include <WiFi.h>
#include <algorithm>
#include <map>
#include <set>

static const char* PWNAGOTCHI_BSSID = "de:ad:be:ef:de:ad";

static int securityRank(const String& s) {
  if (s == "wep") return 1;
  if (s == "wpa") return 2;
  if (s == "wpa2") return 3;
  if (s == "wpa3") return 4;
  return 0;  // open / unknown
}

// The plugin classifies from iw's IEs: RSN -> wpa2, SAE among the RSN
// authentication suites -> wpa3, WPA IE only -> wpa, Privacy bit only -> wep.
// Mapped the same way, so a transition-mode AP is wpa3 and an enterprise or
// OWE one (RSN without SAE) is wpa2.
static const char* securityName(wifi_auth_mode_t m) {
  switch (m) {
    case WIFI_AUTH_OPEN: return "open";
    case WIFI_AUTH_WEP: return "wep";
    case WIFI_AUTH_WPA_PSK: return "wpa";
    case WIFI_AUTH_WPA3_PSK:
    case WIFI_AUTH_WPA2_WPA3_PSK: return "wpa3";
    default: return "wpa2";
  }
}

static String ouiOf(const String& bssid) { return bssid.substring(0, 8); }

std::vector<Ap> canaryScan() {
  std::vector<Ap> aps;
  int n = WiFi.scanNetworks(false, false);  // active scan, hidden SSIDs skipped below
  for (int i = 0; i < n; i++) {
    Ap ap;
    ap.ssid = WiFi.SSID(i);
    if (ap.ssid.isEmpty()) continue;  // like parse_iw_scan(): no SSID, not an AP to judge
    ap.bssid = WiFi.BSSIDstr(i);
    ap.bssid.toLowerCase();
    ap.security = securityName(WiFi.encryptionType(i));
    ap.rssi = WiFi.RSSI(i);
    ap.oui = ouiOf(ap.bssid);
    aps.push_back(ap);
  }
  WiFi.scanDelete();
  return aps;
}

static Detection make(const Ap& ap, const char* motor, const String& reason) {
  return {ap.bssid, ap.ssid.isEmpty() ? "null" : ap.ssid, motor, reason, ap.security,
          String(ap.rssi), ap.oui.isEmpty() ? "null" : ap.oui};
}

static bool contains(const std::vector<String>& v, const String& s) {
  return std::find(v.begin(), v.end(), s) != v.end();
}

static bool isDowngrade(const String& observed, const std::vector<String>& accepted) {
  if (contains(accepted, observed)) return false;
  int strongest = 0;
  for (const auto& s : accepted) strongest = std::max(strongest, securityRank(s));
  return securityRank(observed) < strongest;
}

static String joinSorted(std::vector<String> v, const char* sep) {
  std::sort(v.begin(), v.end());
  String out;
  for (size_t i = 0; i < v.size(); i++) {
    if (i) out += sep;
    out += v[i];
  }
  return out;
}

// Motors 1-2: pwnagotchi BSSID and the WiFi Pineapple's xx:13:37 OUI pattern
static void checkGlobal(const std::vector<Ap>& aps, std::vector<Detection>& out) {
  for (const auto& ap : aps) {
    if (ap.bssid == PWNAGOTCHI_BSSID)
      out.push_back(make(ap, "pwnagotchi_nearby", "Pwnagotchi signature BSSID seen (" + ap.bssid + ")"));
    if (ap.bssid.substring(3, 8) == "13:37")
      out.push_back(make(ap, "pineapple_oui", "WiFi Pineapple default OUI pattern on BSSID " + ap.bssid));
  }
}

// Motors 3-5: security downgrade, evil twin, clone while the baseline is absent
static void checkTrusted(const std::vector<Ap>& aps, const std::vector<TrustedAp>& trusted,
                         std::vector<Detection>& out) {
  std::map<String, std::set<String>> trustedBssids;
  for (const auto& t : trusted)
    if (!t.bssid.isEmpty()) trustedBssids[t.ssid].insert(t.bssid);

  for (const auto& trust : trusted) {
    std::vector<const Ap*> matches;
    for (const auto& ap : aps)
      if (ap.ssid == trust.ssid) matches.push_back(&ap);
    const std::set<String>& ssidTrusted = trustedBssids[trust.ssid];

    bool baselineSeen = true;
    if (!trust.bssid.isEmpty()) {
      baselineSeen = false;
      for (const Ap* ap : matches)
        if (ssidTrusted.count(ap->bssid)) baselineSeen = true;
    }
    String expected = joinSorted(trust.security, " or ");

    for (const Ap* ap : matches) {
      if (ap->bssid != trust.bssid && ssidTrusted.count(ap->bssid)) continue;  // judged by its own entry
      if (!isDowngrade(ap->security, trust.security)) continue;
      if (trust.bssid.isEmpty() || ap->bssid == trust.bssid) {
        out.push_back(make(*ap, "security_downgrade",
                           "'" + trust.ssid + "' now broadcasting " + ap->security + ", expected " + expected));
      } else if (!baselineSeen) {
        out.push_back(make(*ap, "absent_baseline_clone",
                           "'" + trust.ssid + "' baseline AP (" + trust.bssid + ") missing, weaker clone (" +
                               ap->security + ") seen on " + ap->bssid));
      } else {
        out.push_back(make(*ap, "evil_twin",
                           "'" + trust.ssid + "' cloned with weaker security (" + ap->security + ") by " +
                               ap->bssid + " (expected " + expected + ")"));
      }
    }
  }
}

// Motor 6: a trusted SSID broadcast from an OUI that none of its trusted BSSIDs has
static void checkDuplicateSsid(const std::vector<Ap>& aps, const std::vector<TrustedAp>& trusted,
                               std::vector<Detection>& out) {
  std::set<String> trustedSsids;
  std::map<String, std::set<String>> trustedOuis;
  for (const auto& t : trusted) {
    trustedSsids.insert(t.ssid);
    if (!t.bssid.isEmpty()) trustedOuis[t.ssid].insert(ouiOf(t.bssid));
  }
  std::map<String, std::vector<const Ap*>> bySsid;
  for (const auto& ap : aps)
    if (trustedSsids.count(ap.ssid)) bySsid[ap.ssid].push_back(&ap);

  for (auto& [ssid, group] : bySsid) {
    std::map<String, int> ouis;
    for (const Ap* ap : group) ouis[ap->oui]++;
    if (ouis.size() < 2) continue;
    auto it = trustedOuis.find(ssid);
    if (it != trustedOuis.end() && !it->second.empty()) {
      std::vector<String> list(it->second.begin(), it->second.end());
      String listed = joinSorted(list, ", ");
      for (const Ap* ap : group)
        if (!it->second.count(ap->oui))
          out.push_back(make(*ap, "duplicate_ssid_diff_vendor",
                             "'" + ssid + "' also seen from OUI " + ap->oui + " on " + ap->bssid +
                                 " (trusted OUIs for this SSID are " + listed + ")"));
      continue;
    }
    // Wildcard-only entry: the most common OUI is the presumed real one
    String primary;
    int best = -1;
    for (auto& [oui, count] : ouis)
      if (count > best) best = count, primary = oui;
    for (const Ap* ap : group)
      if (ap->oui != primary)
        out.push_back(make(*ap, "duplicate_ssid_diff_vendor",
                           "'" + ssid + "' also seen from OUI " + ap->oui + " on " + ap->bssid +
                               " (other APs for this SSID are " + primary + ")"));
  }
}

std::vector<Detection> canaryCheck(const std::vector<Ap>& aps, const std::vector<TrustedAp>& trusted) {
  std::vector<Detection> all;
  checkGlobal(aps, all);
  checkTrusted(aps, trusted, all);
  checkDuplicateSsid(aps, trusted, all);
  // dedupe on (bssid, motor), first one wins
  std::vector<Detection> out;
  std::set<String> seen;
  for (const auto& d : all)
    if (seen.insert(d.bssid + "|" + d.motor).second) out.push_back(d);
  // No known-device escalation here: that needs the Devices table, which
  // only the hub has.
  return out;
}
