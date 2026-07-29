# MikroTik Radio Link Setup — TerraformersURC Rover
## Point-to-Point Wireless Bridge: Jetson Orin Nano ↔ Windows Laptop

---

## Overview

This document covers the full process of setting up a 5GHz point-to-point wireless radio link between a Jetson Orin Nano (rover side) and a Windows laptop (base station side) using two MikroTik Metal 52 ac units for the University Rover Challenge (URC) / CIRC competition.

The goal was to establish a transparent wireless bridge so that the Jetson and laptop appear to be on the same Ethernet segment — enabling ROS 2 node discovery and camera feed streaming without any routing complexity.

---

## Hardware

- **2x MikroTik Metal 52 ac** (`RBMetalG-52SHPacn`)
  - 5GHz 802.11ac outdoor radios
  - 31 dBm TX power
  - Gigabit Ethernet port (PoE IN only)
  - IP55 weatherproof enclosure
  - Identified via label on bottom of unit
- **2x Gigabit PoE injectors** (included in box, passive 24V)
- **2x Ethernet cables**
- **NVIDIA Jetson Orin Nano** (Ubuntu 24.04, JetPack 7.2)
- **Windows laptop** (Windows 11, WSL2 running Ubuntu 24.04 — primary development environment)

### MikroTik Unit Identifiers
| Unit | Role | MAC Address |
|---|---|---|
| MikroTik #1 | AP (Jetson side) | `04:F4:1C:CA:B3:8A` |
| MikroTik #2 | Station (Laptop side) | `04:F4:1C:CA:B4:1C` |

---

## Final Working Architecture

```
[Windows Laptop] <--ETH--> [PoE Injector #2] <--ETH--> [MikroTik #2 Station Pseudobridge]
                                                                )))5GHz rover-link(((
[Jetson Orin Nano] <--ETH--> [PoE Injector #1] <--ETH--> [MikroTik #1 AP Bridge]
```

### IP Addresses
| Device | IP | Interface |
|---|---|---|
| Laptop | `192.168.1.10/24` | Ethernet 4 (Windows) / `eth0` (WSL2 — shares same MAC and IP as Windows adapter) |
| Jetson | `192.168.1.20/24` | `enP8p1s0` |

### Wireless Configuration
| Setting | Value |
|---|---|
| SSID | `rover-link` |
| Band | `5GHz-A/N/AC` |
| Channel Width | `20/40/80MHz Ceee` |
| Frequency | `5180` |
| Country | `united states` |
| MikroTik #1 Mode | `ap bridge` |
| MikroTik #2 Mode | `station pseudobridge` |
| WDS Mode | `dynamic` |
| WDS Default Bridge | `bridge1` |

### Results
- **Latency:** Sub-5ms
- **Packet loss:** 0%
- **TX Link rate:** 433.3 Mbps
- **Signal strength:** -43/-47 dBm (indoors, same room)

---

## Design Choices & Rationale

### Why MikroTik Metal 52 ac?
The Metal 52 ac is an outdoor-grade 5GHz 802.11ac radio with 31 dBm TX power. For a rover competition operating at 100m+ range in an open field, it provides:
- Far more TX power than consumer WiFi adapters (~20 dBm)
- Weatherproof housing suitable for outdoor deployment on the rover
- Gigabit Ethernet passthrough for high-bandwidth camera feeds
- RouterOS which allows fine-grained configuration of bridge modes

### Why 5GHz instead of 2.4GHz?
- Less interference at a competition venue surrounded by other teams' WiFi
- Higher throughput for camera streaming (ZED2i stereo + RealSense D435)
- 5180 MHz (channel 36) is a clean, non-DFS channel requiring no radar detection

### Why a transparent bridge instead of a routed link?
A transparent bridge means the Jetson and laptop appear to be on the **same Ethernet segment** — no routing, no NAT, no gateway configuration needed. This is critical for ROS 2 / CycloneDDS which uses multicast for node discovery. A routed link would require additional CycloneDDS peer configuration.

### Why `station pseudobridge` instead of `station bridge`?
`station bridge` requires WDS (Wireless Distribution System) to be fully negotiated between both units. Despite enabling WDS on both sides, traffic was not forwarding. `station pseudobridge` avoids WDS negotiation entirely by performing MAC address translation at the station — it presents the AP's MAC to the network while translating frames transparently. This is more compatible across chipsets and was the mode that resolved traffic forwarding.

### Why static IPs instead of DHCP?
No DHCP server exists on this point-to-point bridge. The MikroTik units are configured as transparent bridges (not routers), so they do not assign IPs. Static IPs ensure predictable, persistent addressing for ROS 2 and SSH access across reboots.

---

## Step-by-Step Process

### 1. Understanding the Hardware

**Key insight learned early:** The MikroTik Metal 52 ac has only **one Ethernet port**, which is a **PoE IN** port. It gets both power and data through a single Ethernet cable from the PoE injector.

The PoE injector has two labeled ports:
- **PoE OUT** → connects to the MikroTik unit (carries data + power)
- **DATA** → connects to your machine (laptop or Jetson)

**Misstep:** Initially assumed the MikroTik had multiple ports including a dedicated PoE OUT for powering downstream devices. This is not the case — the single port is PoE IN only.

**Another misstep:** Initially confused about why the MikroTik powered off when the Ethernet cable was unplugged. This is expected PoE behavior — the Ethernet cable is the power source.

---

### 2. Downloading WinBox

WinBox is MikroTik's GUI configuration tool. Downloaded from:
**https://mikrotik.com/download** → WinBox64.exe (no installation needed, single .exe)

**Why WinBox?** WinBox can discover MikroTik devices on the local network by **MAC address** even when no IP is configured. This is critical for initial setup after wiping the default configuration, since the device has no IP at that point.

---

### 3. Configuring MikroTik #1 as AP (Jetson Side)

**Physical connection for configuration:**
Laptop ETH → PoE Injector #1 DATA port → MikroTik #1

**In WinBox:**

1. Opened WinBox → clicked **Neighbors** → saw device listed with MAC `04:F4:1C:CA:B3:8A` and IP `192.168.88.1`
2. Clicked the MAC address row → logged in with user `admin`, blank password
3. Clicked **Remove Configuration** on the default RouterOS config dialog
   - **Misstep:** Removing the default config also removes the static IP `192.168.88.1`, which immediately dropped the WinBox connection. Had to reconnect via MAC address (IP showed as `0.0.0.0`). Password remained blank.

4. Went to **Wireless → WiFi Interfaces → double-clicked wlan1 → Wireless tab:**
   - Mode: `ap bridge`
   - Band: `5GHz-A/N/AC`
   - Channel Width: `20/40/80MHz Ceee`
   - Frequency: `5180`
   - SSID: `rover-link`
   - Country: `united states`
   - Installation: `any`
   - Clicked **Apply → OK**
   - Enabled `wlan1` interface (was showing as disabled/X)

5. Created Bridge:
   - **Bridge → Bridge tab → New** → name: `bridge1` → OK

6. Added Bridge Ports:
   - **Bridge → Ports tab → New** → Interface: `ether1`, Bridge: `bridge1` → OK
   - **Bridge → Ports tab → New** → Interface: `wlan1`, Bridge: `bridge1` → OK

7. Configured WDS on wlan1:
   - **Wireless → double-click wlan1 → WDS tab**
   - WDS Mode: `dynamic`
   - WDS Default Bridge: `bridge1`
   - Apply → OK

---

### 4. Configuring MikroTik #2 as Station (Laptop Side)

**Physical connection for configuration:**
Laptop ETH → PoE Injector #2 DATA port → MikroTik #2

**In WinBox:**

1. Opened new WinBox window → Neighbors → connected via MAC `04:F4:1C:CA:B4:1C`
2. Removed default configuration (same reconnection-via-MAC process as above)

3. Went to **Wireless → wlan1 → Wireless tab:**
   - Mode: `station` initially (changed to `station pseudobridge` later — see Troubleshooting)
   - Band: `5GHz-A/N/AC`
   - Channel Width: `20/40/80MHz Ceee`
   - SSID: `rover-link`
   - Country: `united states`
   - Installation: `any` ← **important fix** (default was `outdoor` which restricted frequencies)
   - Apply → OK

4. Created `bridge1` and added `ether1` and `wlan1` as bridge ports (identical to MikroTik #1)

5. Configured WDS:
   - WDS Mode: `dynamic`
   - WDS Default Bridge: `bridge1`

---

### 5. Wireless Link Troubleshooting

#### Problem 1: MikroTik #2 stuck in `S` (Searching) state

After configuring both units, MikroTik #2's `wlan1` showed status `S` (searching) and frequency remained `auto` — it could not find `rover-link`.

**Scanner check:** Opened Wireless → Scanner → Start. Only UMD networks visible (`eduroam`, `umd-iot`, `umd-guest`). No `rover-link`.

**Root cause: Country set to `etsi`**

Both units defaulted to `Country: etsi` (European regulatory domain). ETSI restricts which 5GHz channels are available. MikroTik #1 was broadcasting on frequency 5180 (channel 36) which was not available for scanning under the ETSI regulatory domain on MikroTik #2.

**Fix:** Changed `Country` to `united states` on both units. After this change, MikroTik #1's status immediately changed to `running ap` and `rover-link` appeared in the scanner on MikroTik #2 with **-26 dBm signal** (extremely strong — max is ~0 dBm).

#### Problem 2: MikroTik #2 `Installation: outdoor` further restricting channels

Even after fixing the country, MikroTik #2's `Installation` setting was `outdoor` which applies additional frequency restrictions in the US regulatory domain.

**Fix:** Changed `Installation` to `any` on MikroTik #2.

After both fixes, MikroTik #2 showed:
- Status: `connected to ess`
- `RUNNING SLAVE`
- Scanner confirmed `rover-link` visible at -26 dBm

---

### 6. IP Assignment

#### Laptop (Windows)

Went to: **Settings → Network & Internet → Ethernet → Ethernet 4 → Edit IP assignment → Manual → IPv4 On**

Set:
- IP address: `192.168.1.10`
- Subnet prefix length: `24`
- Gateway: (blank)

#### Jetson

**First attempt — wrong interface name:**
```bash
sudo ip addr add 192.168.1.20/24 dev eth0
# Error: Cannot find device "eth0"
```

**Misstep:** The Jetson Orin Nano's Ethernet interface is `enP8p1s0`, not `eth0`. Found via `ip link show`.

**Second attempt — correct interface name but wrong approach:**
```bash
sudo ip addr add 192.168.1.20/24 dev enP8p1s0
sudo ip link set enP8p1s0 up
```

This worked temporarily but had a conflict: NetworkManager had already auto-assigned `192.168.1.27` to `enP8p1s0` via DHCP from a previous connection. The manually added `192.168.1.20` became a **secondary** address, and routing used `192.168.1.27` as primary.

**Misstep:** Using `ip addr add` manually does not override NetworkManager — it just adds a secondary address. The correct approach is to configure the IP through NetworkManager directly.

**Final fix — via nmcli:**
```bash
nmcli con mod "Wired connection 1" ipv4.addresses 192.168.1.20/24 ipv4.method manual
nmcli con up "Wired connection 1"
# Output: Connection successfully activated
```

This sets `192.168.1.20` as the sole static IP via NetworkManager, which persists across reboots.

---

### 7. Ping Troubleshooting

#### Problem: Ping failing despite correct IPs

Both machines had correct IPs but ping failed in both directions.

**Debugging methodology — layer by layer:**

**Layer 2 check first (ARP):**

On Windows:
```cmd
arp -a
# Interface: 192.168.1.10 --- 0xc
#   192.168.1.20    4c-bb-47-7b-1c-93    dynamic  ← Jetson's MAC ✅
```

On Jetson:
```bash
arp -n
# 192.168.1.10    ether    00:e0:4c:68:3d:95    C    enP8p1s0  ← Laptop's MAC ✅
```

Both machines saw each other's MAC addresses — **layer 2 bridge is working**. The problem is at layer 3.

**Layer 3 check (tcpdump):**

Installed tcpdump on Jetson:
```bash
sudo apt install tcpdump -y
sudo tcpdump -i enP8p1s0 icmp
```

While pinging from Windows — **zero packets captured on Jetson**. This confirmed packets were not crossing the bridge at all, despite ARP working.

**Root cause: `station` mode does not forward layer 3 traffic transparently**

Plain `station` mode in RouterOS, even with WDS enabled, does not perform transparent MAC-level forwarding for unicast traffic in this configuration. Only ARP broadcasts were getting through (which is why ARP worked but ping didn't).

**Fix: Changed MikroTik #2 mode from `station` to `station pseudobridge`**

`station pseudobridge` performs MAC address translation at the wireless layer — it presents the AP's BSSID MAC to the wireless network while translating unicast frames transparently. This allows arbitrary layer 2 traffic (not just broadcasts) to flow through the bridge.

After the mode change, tcpdump immediately showed:
```
IP 192.168.1.10 > terrence: ICMP echo request
IP terrence > 192.168.1.10: ICMP echo reply
```

#### WSL2 Networking Complication

The laptop runs Windows with WSL2 (Ubuntu 24.04). WSL2 has its own virtual network stack — it sits behind a NAT on a separate subnet (`172.18.x.x`) and does not directly share the Windows Ethernet interface by default.

**Misstep:** Initially tried pinging from WSL2 without specifying the interface:
```bash
ping 192.168.1.20
# From 192.168.1.10: Destination Host Unreachable
```

The "Destination Host Unreachable" reply was coming from `192.168.1.10` (the Windows host itself) — meaning WSL2's packets were reaching Windows but Windows couldn't route them out through the correct Ethernet adapter.

**Fix:** Specify the interface explicitly in WSL2:
```bash
ping -I eth0 192.168.1.20
```

WSL2's `eth0` shares the same MAC address (`00:e0:4c:68:3d:95`) and IP (`192.168.1.10`) as the Windows Ethernet 4 adapter — they share the physical interface. Specifying `-I eth0` forces the ping to go out through the correct adapter.

**Note:** Once the bridge mode was fixed (`station pseudobridge`), pinging from Windows CMD directly also worked without any special flags:
```cmd
ping 192.168.1.20
```

The `-I eth0` flag is only needed when pinging from WSL2.

#### Windows Firewall rabbit hole

**Misstep:** Before identifying `station` vs `station pseudobridge` as the root cause, significant time was spent troubleshooting Windows Firewall. Added ICMPv4 inbound and outbound rules, disabled the firewall completely across all profiles — none of it mattered because the problem was upstream at the bridge layer. Firewall rules are irrelevant if packets never reach the host.

**Restored firewall** after debugging:
```cmd
netsh advfirewall set allprofiles state on
```

---

### 8. Final Ping Verification

From WSL2:
```bash
ping -I eth0 192.168.1.20
# 64 bytes from 192.168.1.20: icmp_seq=1 ttl=64 time=5.03 ms
# 64 bytes from 192.168.1.20: icmp_seq=2 ttl=64 time=3.10 ms
# 9 packets transmitted, 9 received, 0% packet loss
# rtt min/avg/max/mdev = 2.934/3.734/5.440/0.848 ms
```

From Windows CMD directly:
```cmd
ping 192.168.1.20
# Works without needing -I flag
```

From Jetson:
```bash
ping 192.168.1.10
# Working with replies
```

---

## Throughput Testing (iperf3)

iperf3 is used to measure real-world throughput over the radio link. This is important for determining whether the link can sustain a live camera feed.

### Setup

**On Jetson (server side):**
```bash
sudo apt install iperf3 -y
iperf3 -s
# Listening on port 5201 by default
```

**On laptop WSL2 (client side):**
```bash
sudo apt install iperf3 -y
```

### Test Commands

**Basic TCP test (10 seconds):**
```bash
iperf3 -c 192.168.1.20
```

**Reverse direction — Jetson → Laptop (most relevant for camera feed):**
```bash
iperf3 -c 192.168.1.20 -R
```
This is the critical test — camera data flows from Jetson to laptop, so this direction matters most.

**UDP test (best for camera/video characterization):**
```bash
iperf3 -c 192.168.1.20 -u -b 100M
```
Camera feeds typically use UDP (or compressed ROS 2 topics over UDP-based DDS). The `-b 100M` flag sets the target bitrate — adjust based on your camera's actual output. UDP results also show **jitter** and **packet loss** which matter more for video than raw throughput.

**Longer test for stable average:**
```bash
iperf3 -c 192.168.1.20 -t 30
```

**Parallel streams (simulates multiple camera topics simultaneously):**
```bash
iperf3 -c 192.168.1.20 -P 4
```

### Expected Results

Given the 433.3 Mbps TX rate shown in WinBox and sub-5ms latency, you should expect:
- TCP throughput: ~150-300 Mbps (limited by protocol overhead and radio half-duplex)
- UDP throughput: ~100-200 Mbps at low packet loss
- Jitter: <2ms for UDP at moderate bitrates

These values are more than sufficient for:
- ZED2i compressed stereo feed: ~20-50 Mbps
- RealSense D435 compressed feed: ~10-30 Mbps
- Both cameras simultaneously with ROS 2 overhead: ~80-100 Mbps total

---

## Key Lessons Learned

1. **PoE injector port labeling matters:** PoE OUT → antenna unit, DATA → your machine. Swapping these will either not power the unit or not provide data connectivity.

2. **Country setting is critical:** `etsi` restricted frequencies and prevented the link from forming entirely. Always set to `united states` for URC/CIRC. Check this first when a station can't find the AP.

3. **`station pseudobridge` not `station`:** For transparent layer 2 bridging on MikroTik, use `station pseudobridge`. Plain `station` mode does not forward unicast traffic transparently even with WDS enabled and configured.

4. **Debug layer by layer:** Check ARP before ping. If ARP resolves correctly (both machines see each other's MACs via `arp -a` / `arp -n`), the layer 2 bridge is working. Ping failures after that point to layer 3 issues (routing, firewall, OS config) not bridge config.

5. **NetworkManager owns the interface:** Don't use `ip addr add` manually if NetworkManager is managing the interface — use `nmcli` instead. Manual `ip addr add` adds a secondary address that doesn't override the primary DHCP-assigned one.

6. **Jetson Ethernet interface is `enP8p1s0`**, not `eth0`. Always run `ip link show` on a new machine to confirm interface names before assuming.

7. **WinBox connects by MAC address:** Even when IP is `0.0.0.0` after config wipe, WinBox can connect via MAC address — this is essential for recovery without a factory reset.

8. **Removing default RouterOS config drops WinBox connection:** The default config includes IP `192.168.88.1` — removing it means WinBox loses its IP-based connection. Always reconnect via MAC address after wiping the config.

9. **Installation: outdoor restricts frequencies:** Even with the correct country set, `Installation: outdoor` applies additional restrictions. Set to `any` for lab/competition use.

10. **WSL2 ping requires explicit interface:** WSL2 sits behind a NAT and won't automatically route pings out through the Windows Ethernet adapter. Use `ping -I eth0 192.168.1.20` from WSL2. Pinging from Windows CMD directly works without any flags.

---

## Competition Notes (URC / CIRC)

- The link is **completely independent of WiFi** — works without internet or any campus network
- Settings **persist across power cycles** on both MikroTik units (stored in RouterOS flash)
- Jetson IP `192.168.1.20` persists across reboots (configured via NetworkManager)
- Laptop IP `192.168.1.10` persists across reboots (configured via Windows Settings)
- **Point antennas toward each other** for best signal at distance — Metal 52 ac is omnidirectional but orientation still matters at range
- Metal 52 ac has 31 dBm TX power — sufficient for 100m+ line-of-sight range at URC/CIRC
- The link is independent of UMD WiFi — no eduroam or university network required

### Next Steps After This Setup
- Configure CycloneDDS to bind to `192.168.1.x` interface on both Jetson and laptop for ROS 2 node discovery
- Run throughput test (`iperf3`) to characterize the link before deploying camera pipeline
- Verify Jetson IP persists after full reboot: `ip addr show enP8p1s0`

---

## Quick Reference — Startup Checklist

1. Plug PoE Injector #1 into wall → DATA → Jetson, PoE OUT → MikroTik #1
2. Plug PoE Injector #2 into wall → DATA → Laptop, PoE OUT → MikroTik #2
3. Wait ~30 seconds for wireless link to form
4. Verify on Jetson:
   ```bash
   ip addr show enP8p1s0
   # Should show: inet 192.168.1.20/24
   ```
5. Verify ping from Windows CMD:
   ```cmd
   ping 192.168.1.20
   ```
6. Verify ping from Jetson:
   ```bash
   ping 192.168.1.10
   ```
7. Optional — verify link quality in WinBox: Wireless → Registration → check Signal and Tx Rate

---

## WinBox Recovery Procedure

If WinBox can't connect after a config change:

1. Open WinBox → click **Neighbors** tab in the connection dialog
2. Wait for device to appear with its MAC address (even if IP shows `0.0.0.0`)
3. Click the MAC address row to populate the Connect To field
4. Leave password blank (unless you set one)
5. Click **Connect**
