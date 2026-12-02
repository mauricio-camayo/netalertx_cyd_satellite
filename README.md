# NetAlertX WiFi satellite (ESP32 "Cheap Yellow Display")

A firmware for the ESP32-2432S028 ("CYD": ESP32 + 2.8" 320x240 touch TFT) that
acts as a WiFi-side sensor for a [NetAlertX](https://github.com/netalertx/NetAlertX)
hub. Every few minutes it:

1. scans the 2.4 GHz WiFi neighbourhood and runs the scan-based checks of
   NetAlertX's **WIFICANARY** plugin (pwnagotchi / WiFi Pineapple signatures,
   evil twin, clone while the trusted AP is missing, security downgrade, a
   trusted SSID from an unexpected vendor), ported to C++ with the same motors
   and reasons;
2. ARP-sweeps its own /24 to see which devices are on the WiFi side;
3. pushes both to the hub exactly as a NetAlertX **SYNC** node does
   (`POST <hub>/sync`, AES-256-CBC with the shared `SYNC_encryption_key`), so
   the hub needs no changes;
4. shows the result on screen: Uptime Kuma status, last push to the hub, the
   canary, device count, the weather (Open-Meteo), WiFi signal and uptime.

It is the microcontroller sibling of the
[Raspberry Pi Zero W satellite](https://github.com/mauricio-camayo/netalertx_rpi0_satellite), which
runs a full NetAlertX instance. What this one doesn't have: a local NetAlertX
(UI, database, history, other plugins), the known-device escalation of
WIFICANARY findings (it needs the hub's Devices table), device names (only MAC
and IP; the hub adds vendors). What it gains: no SD card, no Linux WiFi driver
to babysit, boots in seconds; when the WiFi is gone for 5 minutes it simply
restarts.

## Hardware

ESP32-2432S028R (ILI9341 + XPT2046, one micro-USB port). The pin map is in
`platformio.ini`. Variants with the ST7789 panel or two USB ports need other
TFT settings.

## Build and flash

There are no prebuilt `.bin` releases: build the firmware yourself with
[PlatformIO](https://platformio.org/):

```bash
pio run -e cyd -t upload          # first time, over USB
pio run -e cyd-ota -t upload --upload-port <hostname>.local [--auth=<admin password>]
```

## Setup

A board with no WiFi settings starts an open access point
`<hostname>-setup` (default `cyd-satellite-setup`) and shows how to join it on
screen. Any page opened on it leads to the settings form at
`http://192.168.4.1/config`. After saving, it restarts and joins your network;
from then on the settings are at `http://<hostname>.local/config`.

| Setting | |
|---|---|
| WiFi SSID / password | The network to join (2.4 GHz). |
| Hostname | mDNS and OTA name. |
| Node name | `SYNC_node_name`: how the hub tags what this node sends. Defaults to the hostname. |
| Hub URL | The hub's API port, e.g. `http://netalertx-hub.local:20212`. `.local` names are resolved with mDNS. |
| Hub API_TOKEN, SYNC_encryption_key | Same values as in the hub's settings. |
| Trusted APs | One per line, `SSID\|BSSID\|wpa2,wpa3`. BSSID optional; security defaults to `wpa2`. List a range extender as its own line (same SSID, its BSSID). Same rules as `WIFICANARY_trusted_aps`. |
| Minutes between scans | Default 5. |
| ARP sweep | Push the devices found on the local /24 (on by default). |
| Uptime Kuma URL + status page slug | Optional Kuma row. |
| Latitude / longitude | Optional weather panel. |
| Time zone | POSIX TZ string, e.g. `<-05>5` for UTC-5 without DST. |
| Language | English or Spanish (screen and web page). |
| Admin password | Protects the settings page (user `admin`) and OTA. Blank = open. |

Secrets (WiFi password, token, key, admin password) are never shown again;
leave a field blank to keep its current value.

**On the hub:** set `API_TOKEN` and `SYNC_encryption_key`, and load
`WIFICANARY` with `WIFICANARY_RUN` on a schedule and `WIFICANARY_IFACE`
blank (hub-only mode): its run is what ingests the findings synced from nodes.
Devices arrive through the `SYNC` plugin, tagged with the node name.

## Web page

`http://<hostname>.local/` shows the same rows as the screen, every finding
with its full reason, and **Refresh** / **Reboot** buttons. No login (trusted
LAN only); POSTs must come from the page itself (`Origin`/`Referer` host must
match `Host`). The **Refresh** button on the screen and on the page runs a full
cycle right away (scan, sweep, push, Kuma; about 20 s) and restarts the
schedule from there.

## Notes

- The WiFi scan runs while connected; the link stays up but traffic pauses
  for the few seconds it takes.
- The ARP sweep covers the board's own /24 only (in batches of 8, about 15 s),
  whatever the subnet mask.
- The API token and the encryption key are stored in the ESP32's flash
  (NVS, not encrypted): anyone holding the board can read them.
- The push format is NetAlertX's internal SYNC protocol; a hub release that
  changes it would need a firmware update.

## Related projects

- [netalertx_rpi0_satellite](https://github.com/mauricio-camayo/netalertx_rpi0_satellite):
  a full NetAlertX instance on a Raspberry Pi Zero W as the WiFi-side node,
  with an e-ink status screen, syncing to the same hub.
- [NetAlertX](https://github.com/netalertx/NetAlertX): the hub both satellites
  report to.

## License

GPL-3.0. The Meteocons weather font (`include/meteocons24pt7b.h`, by Alessio
Atzeni, converted by Dan Cogliano for Adafruit) is MIT-licensed.
