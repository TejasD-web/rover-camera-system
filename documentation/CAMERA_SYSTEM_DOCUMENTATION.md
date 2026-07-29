# TerraformersURC — Camera System Documentation

**For internal team reference | Last updated: July 2026**

---

## 1. System Overview

The rover streams live camera feeds from the Jetson Orin Nano (onboard) to a base station laptop over a dedicated 5GHz radio link. Two cameras are supported — a ZED2i stereo camera and an Intel RealSense D435 — and the operator can switch between them instantly from the laptop with no interruption to the radio link.

```
┌─────────────────────────── JETSON ORIN NANO (rover) ───────────────────────────┐
│                                                                                  │
│  ZED2i ──USB3──> zed_wrapper node ──┐                                          │
│                  (always running)    │                                          │
│                                       ├──> camera_manager node ──> /shared_     │
│  RealSense ──USB3──> realsense2_     │    (subscribes to both,     camera_topic│
│               camera_node             │     republishes only the                │
│               (always running)      ──┘     ACTIVE one)                        │
│                                                                                  │
└──────────────────────────────────┬───────────────────────────────────────────┘
                                    │
                          MikroTik radio link (5GHz)
                                    │
┌──────────────────────────────── LAPTOP (base station) ─────────────────────────┐
│                                                                                  │
│  zed_feed_viewer_dual node                                                      │
│  - subscribes to /shared_camera_topic                                          │
│  - press '1' → calls /switch_camera service → ZED2i becomes active             │
│  - press '2' → calls /switch_camera service → RealSense becomes active         │
│  - displays live feed in OpenCV window                                         │
│                                                                                  │
└──────────────────────────────────────────────────────────────────────────────┘
```

**Key property:** both camera SDKs run continuously on the Jetson (so switching is instant), but only the *active* camera’s frames are republished and sent over the radio — inactive frames are received locally by `camera_manager` and silently dropped, never crossing the radio link.

---

## 2. Hardware

| Component | Details |  |
| --- | --- | --- |
| Jetson | NVIDIA Jetson Orin Nano Developer Kit, 7.3GB unified RAM, 1.8TB NVMe |  |
| **OS** | Ubuntu 24.04.4 LTS, JetPack 7.2, kernel 6.8.12-1021-tegra |  |
| **Camera 1** | ZED2i stereo camera (Stereolabs), USB3, two serials available: `35849989` and `32050746` |  |
| **Camera 2** | Intel RealSense D435, USB3 (must use USB 3.1 Gen1+ rated cable) |  |
| **Radio** | 2x MikroTik Metal 52 ac (`RBMetalG-52SHPacn`), 5GHz point-to-point bridge |  |
| **Base station** | Windows laptop running WSL2 Ubuntu 24.04 (mirrored networking mode) |  |

**Competition configuration:** only **one** ZED2i (either serial) + the RealSense D435 will be connected simultaneously — not both ZED2i units.

---

## 3. Network Setup

### Radio link

| Setting | Value |
| --- | --- |
| SSID | `rover-link` |
| Band | 5GHz-A/N/AC |
| MikroTik #1 (Jetson side) | `ap bridge` mode |
| MikroTik #2 (laptop side) | `station pseudobridge` mode (**not** plain `station` — that silently drops traffic) |
| Country | `united states` (not `etsi` — restricts frequencies) |
| Jetson IP | `192.168.1.20` (interface `enP8p1s0`) |
| Laptop IP | `192.168.1.10` |
| Measured latency | Sub-3ms |
| Measured throughput | 50–100 Mbps at ~80m line of sight |

### Networks that DO NOT work for ROS2 (client isolation blocks multicast)

- `eduroam`
- `umd-guest`
- `umd-iot` (explicitly states devices can’t reach each other)

### Networks that DO work

- `RAL_robots` (lab network, no client isolation) — good fallback for testing without the radio
- Mobile hotspot — works but limited bandwidth
- The dedicated MikroTik radio link — the actual competition setup

### WSL2-specific fix

WSL2 defaults to a virtual NAT adapter that can’t reach the Jetson. Requires mirrored networking mode in `C:\Users\<user>\.wslconfig`:

```
[wsl2]
networkingMode=mirrored
```

### CycloneDDS

ROS2’s discovery (multicast UDP) needs to bind to the correct network interface on both machines. Config file (`~/cyclone_dds.xml`) on both Jetson and laptop:

```xml
<?xml version="1.0" encoding="UTF-8" ?>
<CycloneDDS>
  <Domain>
    <General>
      <NetworkInterfaceAddress>192.168.1.20</NetworkInterfaceAddress> <!-- or .10 on laptop -->
    </General>
  </Domain>
</CycloneDDS>
```

Set before running any ROS2 command:

```bash
export RMW_IMPLEMENTATION=rmw_cyclonedds_cpp
export ROS_DOMAIN_ID=0
export CYCLONEDDS_URI=file:///home/<user>/cyclone_dds.xml
```

**Not version-controlled:** this file currently only exists locally as `~/cyclone_dds.xml` on both the Jetson and the laptop — it isn’t checked into any GitHub repo, same gap noted for the Docker/ZED config files above.

#### What DDS is and why ROS2 uses it

DDS (Data Distribution Service) is the networking layer underneath ROS2 — it’s what actually moves messages between nodes over the network. ROS2 itself just defines the concepts of nodes, topics, and messages; DDS is the implementation that handles finding other nodes and delivering data to them.

The key mechanism is **automatic discovery via multicast UDP**. When a ROS2 node starts, its DDS layer broadcasts a multicast packet announcing itself and what topics it publishes/subscribes to. Every other DDS participant on the same network hears this and responds, and a connection forms — no manual IP configuration of “who talks to whom” is needed at the application level. This is why, for example, `camera_manager` on the Jetson and `zed_feed_viewer_dual` on the laptop don’t need to know each other’s addresses directly; they just both publish/subscribe to named topics and DDS figures out the routing.

#### Why this specifically matters for our setup

Multicast is exactly what university WiFi (`eduroam`, `umd-guest`, `umd-iot`) blocks via client isolation — which is why ROS2 discovery silently failed on those networks even though other traffic (like a basic ping) might partially work. It’s also why, on a machine with multiple network interfaces (e.g. the laptop’s WSL2 virtual adapter alongside the real radio-connected adapter), DDS can pick the *wrong* interface to broadcast on by default — which is the exact problem the `NetworkInterfaceAddress` setting in `cyclone_dds.xml` fixes, by explicitly telling DDS which interface to use for all its discovery and data traffic.

#### CycloneDDS specifically (vs. other DDS implementations)

DDS is a standard, not a single piece of software — ROS2 supports multiple interchangeable implementations of it, selected via the `RMW_IMPLEMENTATION` environment variable (`rmw` = “ROS MiddleWare”, the abstraction layer that lets ROS2 swap DDS implementations without any application code changes). The default in most ROS2 installs is FastDDS; we use **CycloneDDS** (`rmw_cyclonedds_cpp`) instead because it has a reputation for being more lightweight and more reliable on embedded/resource-constrained systems like the Jetson, and for behaving more predictably on non-ideal network links — both relevant given our hardware and the radio link’s real-world conditions.

#### “We don’t use WiFi — why do we still need this config?”

**Laptop:**
- The radio-connected Ethernet adapter (`192.168.1.10`) — the one we actually want DDS to use
- WSL2’s internal virtual NAT adapter (`172.18.x.x`) — created automatically by Windows/WSL2, exists whether or not WiFi is involved
- Possibly an active WiFi adapter too, if Windows happens to be connected to WiFi for unrelated internet access

**Jetson:**
- The radio-connected Ethernet adapter (`192.168.1.20`)
- Docker’s internal bridge network (`docker0`, `172.17.x.x`)
- Possibly a WiFi adapter, even if unused for rover traffic

Without being told explicitly which interface to use, CycloneDDS just picks one by default — and that default is very often the *wrong* one (WSL2’s virtual adapter, or Docker’s bridge), not because WiFi is involved, but simply because multiple candidate interfaces exist and DDS has to guess which one carries real ROS2 traffic.

**What the setting actually does:** `NetworkInterfaceAddress` tells CycloneDDS “send your discovery broadcasts and topic data out through *this specific interface* — the one whose IP is `192.168.1.10` (or `.20` on the Jetson) — not any other interface on this machine.” Since those IPs are specifically assigned to the radio-connected adapters, pointing CycloneDDS at them is effectively saying “route all ROS2 traffic through the radio” — even though the config never literally mentions the radio; it just identifies the interface by IP address.

Without this, CycloneDDS might broadcast on the wrong interface, and ROS2 nodes on the Jetson and laptop would never discover each other — even with the radio link itself working perfectly fine — because DDS traffic simply never reaches it.

If either machine only ever had a single active network interface in total, this config likely wouldn’t be necessary. But that’s not realistic here, given Docker and WSL2 both create their own virtual networking by default.

### What to do when switching to a plain Linux laptop connected to the radio

1. **Connect the laptop's Ethernet port directly to the MikroTik radio** (via the PoE injector, same as the current setup).
2. **Identify the correct network interface**, then assign the laptop a static IP on the `192.168.1.x` subnet.

First, list all network interfaces to find the one physically connected to the radio:

```bash
ip addr show
```

Look for the interface showing `state UP` (or `state DOWN` if not yet configured) that corresponds to the Ethernet port plugged into the radio.

For a cleaner view that distinguishes Ethernet from WiFi, use:

```bash
nmcli device status
```

This shows a table with device name, type (`ethernet`, `wifi`, etc.), and connection state — look for the one listed as `ethernet`.

Once you've identified the interface name (e.g. `eth0`, `enp0s3`, `enp2s0`), set the static IP (replace `<connection-name>` with the connection name shown by `nmcli con show`, which is often the same as the interface name or a default like "Wired connection 1"):

```bash
sudo nmcli con mod "<connection-name>" ipv4.addresses 192.168.1.10/24 ipv4.method manual
sudo nmcli con up "<connection-name>"
```

1. **Create** **`cyclone_dds.xml`** on the new laptop at `~/cyclone_dds.xml`:

```xml
<?xml version="1.0" encoding="UTF-8" ?>
<CycloneDDS>
  <Domain>
    <General>
      <NetworkInterfaceAddress>192.168.1.10</NetworkInterfaceAddress>
    </General>
  </Domain>
</CycloneDDS>
```

Since this file is not version-controlled, it must be created manually — it won't appear from a `git pull`.

1. **Set the required environment variables** before running any ROS2 command:

```bash
export RMW_IMPLEMENTATION=rmw_cyclonedds_cpp
export ROS_DOMAIN_ID=0
export CYCLONEDDS_URI=file:///home/<user>/cyclone_dds.xml
```

1. **Install ROS2 Jazzy** on the new laptop if not already present, matching the Jetson's distro.
2. **Clone and build the required workspaces:**

```bash
git clone git@github.com:TerraformersURC/rover_interface.git ~/rover_interface
cd ~/rover_interface && colcon build --symlink-install

git clone git@github.com:TerraformersURC/comms_rover.git ~/comms_rover
cd ~/comms_rover
source /opt/ros/jazzy/setup.bash
source ~/rover_interface/install/setup.bash
colcon build --symlink-install
```

1. **Verify connectivity and discovery:**

```bash
ping 192.168.1.20
source install/setup.bash
ros2 topic list
```

**What's different from a Windows/WSL2 laptop:** no `.wslconfig` mirrored networking step needed at all — a plain Linux laptop's Ethernet adapter is used directly by CycloneDDS with no virtualization layer in between, which actually makes this setup more straightforward and more predictable than the WSL2 laptop was.

**What stays the same:** the radio hardware itself needs zero reconfiguration — it doesn't care what's plugged into it, Linux or Windows.

---

## 4. Docker Environment (Jetson)

All ROS2 software runs inside a Docker container (`rover-container`) for reproducibility. Key things anyone touching this container needs to know:

### The CUDA fix (critical — do not remove)

The Jetson uses an **integrated GPU**, which the standard NVIDIA container runtime doesn’t fully support (it expects a discrete GPU with NVML). Without this fix, CUDA fails with `cudaErrorNotSupported`:

```yaml
environment:
- LD_PRELOAD=/opt/nvidia/l4t-gpu-libs/nvgpu/libcuda.so.1
```

This forces the correct Jetson-specific CUDA library to load instead of the wrong OpenRM (discrete GPU) version that otherwise gets picked up first.

### GPU device access

```yaml
devices:
- /dev/nvidia0, /dev/nvidia1, /dev/nvidiactl, /dev/nvidia-modeset
- /dev/nvhost-gpu, /dev/nvhost-ctrl-gpu, /dev/nvhost-as-gpu
- /dev/nvmap
volumes:
- /dev/nvgpu:/dev/nvgpu
- /opt/nvidia:/opt/nvidia:rw   # must be rw — NVIDIA runtime writes symlinks here
```

**Important:** on a fresh boot, `/dev/nvgpu/igpu0/*` device nodes may not exist until the `nvgpu` kernel module loads. This is now automatic via `/etc/modules-load.d/nvgpu.conf` (added `nvgpu` line) — confirmed working across reboots.

### Camera device access

Video devices are only visible inside the container if they existed on the host **before** the container started. **Always plug in cameras before running `docker compose up -d`.**

Current camera device mapping (ZED2i first, RealSense second — order matters):

```yaml
devices:
- /dev/video0:/dev/video0   # ZED2i
- /dev/video1:/dev/video1   # ZED2i
- /dev/hidraw0:/dev/hidraw0 # ZED2i MCU/sensors — REQUIRES udev rule (below)
- /dev/video2:/dev/video2   # RealSense
- /dev/video3:/dev/video3   # RealSense
- /dev/video4:/dev/video4   # RealSense
- /dev/video5:/dev/video5   # RealSense
- /dev/video6:/dev/video6   # RealSense
- /dev/video7:/dev/video7   # RealSense
```

### Required udev rule (host, not container)

The ZED2i’s HID/MCU interface needs a udev rule or it fails with `Permissions denied` even though the video stream opens fine:

```bash
echo 'SUBSYSTEM=="usb", ATTRS{idVendor}=="2b03", MODE="0666"' | sudo tee /etc/udev/rules.d/99-zed.rules
echo 'SUBSYSTEM=="hidraw", ATTRS{idVendor}=="2b03", MODE="0666"' | sudo tee -a /etc/udev/rules.d/99-zed.rules
sudo udevadm control --reload-rules
sudo udevadm trigger
```

If this stops working after a container restart, run `sudo udevadm trigger` again and restart the container.

### CycloneDDS inside the container

```yaml
environment:
- RMW_IMPLEMENTATION=rmw_cyclonedds_cpp
- CYCLONEDDS_URI=/home/terrence/cyclone_dds.xml
volumes:
- /home/terrence/cyclone_dds.xml:/home/terrence/cyclone_dds.xml:ro
```

---

## 5. Camera Configuration

**ZED2i** — configured in `zed2i.yaml`:
- Resolution: `VGA` (672x376) — chosen deliberately over HD720 for lower bandwidth + higher framerate
- Framerate: `100fps`
- Depth mode: `PERFORMANCE` (not `NEURAL` — TensorRT isn’t set up in the container yet; pending work)

**RealSense D435** — default profile:
- Color: 640x480 @ 30fps
- Depth: 848x480 @ 30fps

---

## 6. The Camera Manager Design

### Why it exists

Running both cameras’ ROS2 nodes simultaneously means both publish continuously. Without a manager, **both streams travel over the radio at all times** even though the operator only looks at one — wasting roughly half the available bandwidth.

### How it works

`camera_manager` (in `rover_heartbeat`, part of `comms_rover`) is a small always-running node that:
1. Subscribes to both `/zed0/zed_node/rgb/color/rect/image/compressed` and `/camera/camera/color/image_raw/compressed`
2. Tracks which camera is “active” via an internal string variable
3. On every incoming frame, republishes it to `/shared_camera_topic` **only if** it’s from the active camera — otherwise the frame is silently dropped
4. Exposes a ROS2 service, `/switch_camera`, that the laptop calls to change which camera is active

The laptop’s `zed_feed_viewer_dual` node subscribes **only** to `/shared_camera_topic` — it never sees the raw per-camera topics, so only one stream ever needs to cross the radio.

---

## 7. Custom ROS2 Packages

### `rover_interface` (shared message/service definitions)

- `srv/SwitchCamera.srv`:
    
    ```
    string camera_name
    ---
    bool success
    string message
    ```
    

### `rover_heartbeat` (part of `comms_rover` repo)

- `camera_manager` (C++) — the always-on republisher node described above, runs on the **Jetson**. This is the stable integration point — expected to stay as-is regardless of what UI is built.
- `zed_feed_viewer` (C++) — original single-camera OpenCV viewer, subscribes directly to ZED2i’s compressed topic, runs on the **laptop**
- `zed_feed_viewer_dual` (C++) — current viewer, subscribes to `/shared_camera_topic`, calls `/switch_camera` service on keypress, runs on the **laptop**

> **Note:** `zed_feed_viewer_dual` is a working reference implementation, not the planned final UI. The team is planning to build a separate, more polished UI for the operator. That future UI should integrate the same way — subscribe to `/shared_camera_topic`, call the `/switch_camera` service to change cameras — so `camera_manager` on the Jetson doesn’t need to change regardless of what the UI ends up being. The CycloneDDS network configuration (Section 3) is also unaffected by the choice of UI — it’s required for *any* ROS2 node on the laptop to discover Jetson topics over the radio link, not something specific to `zed_feed_viewer_dual`.
> 

Both viewer nodes use:
- **Compressed image topics** (not raw) — ~10-20x smaller than raw frames, critical for radio bandwidth
- **`rclcpp::SensorDataQoS()` (BEST_EFFORT)** — drops late/stale frames rather than backing up, which is correct behavior for live video (RELIABLE QoS would cause growing lag over an imperfect radio link)
- **Direct `cv::imdecode`** instead of `cv_bridge` — simpler and faster since we’re already working with compressed JPEG bytes

---

## 8. How to Launch Everything

**Camera must be plugged in before this step**, and before `docker compose up -d`.

### On the Jetson — Terminal 1 (ZED2i)

```bash
cd ~/terraformers-ws/docker-rover
docker compose up -d
docker exec -it rover-container bash
source /opt/ros/jazzy/setup.bash
source ~/terraformers-ws/install/setup.bash
ros2 launch zed_wrapper zed_camera.launch.py camera_model:=zed2i camera_name:=zed0
```

### On the Jetson — Terminal 2 (RealSense)

```bash
docker exec -it rover-container bash
source /opt/ros/jazzy/setup.bash
source ~/terraformers-ws/install/setup.bash
ros2 launch realsense2_camera rs_launch.py
```

### On the Jetson — Terminal 3 (camera_manager)

```bash
docker exec -it rover-container bash
source /opt/ros/jazzy/setup.bash
source ~/terraformers-ws/install/setup.bash
ros2 run rover_heartbeat camera_manager
```

### On the laptop (viewer)

```bash
cd ~/comms_rover
source install/setup.bash
export RMW_IMPLEMENTATION=rmw_cyclonedds_cpp
export ROS_DOMAIN_ID=0
export CYCLONEDDS_URI=file:///home/<user>/cyclone_dds.xml
ros2 run rover_heartbeat zed_feed_viewer_dual
```

In the viewer window: press `1` for ZED2i, `2` for RealSense, `q` to quit.

### SSH access to Jetson

```bash
ssh terrence@192.168.1.20   # over radio
ssh terrence@192.168.50.157 # over RAL_robots WiFi (fallback)
```

---

## 9. Troubleshooting Reference

| Symptom | Cause | Fix | Likely to recur? |
| --- | --- | --- | --- |
| `cudaErrorNotSupported` / `NO GPU DETECTED` | Wrong `libcuda.so.1` (OpenRM, not nvgpu) loading first | `LD_PRELOAD` env var (already in docker-compose.yml) | **No** — fixed permanently in docker-compose.yml, will only resurface if that env var is accidentally removed |
| `NOT VALID SERIAL NUMBER FOR SENSORS MODULE MCU` / `Permissions denied` on hidraw | Missing/expired udev rule, or container started before rule applied | Re-run `sudo udevadm trigger`, restart container | **Yes** — udev rules can need re-triggering after certain reboots/replugs; not fully automated yet |
| `CAMERA STREAM FAILED TO START` | Camera plugged in after container already started | Unplug/replug camera, then `docker compose down && up -d` | **Yes** — inherent to Docker device passthrough behavior, will happen anytime plug order/timing is off |
| `CALIBRATION FILE NOT AVAILABLE` | ZED2i serial number has no calibration file on this Jetson, and no internet to download it | `/usr/local/zed/tools/ZED_Explorer --dc <serial>` while connected to internet | **No** — both known ZED2i serials now have calibration files downloaded and cached locally; would only recur with a brand new/different ZED2i unit |
| Switching hangs indefinitely (only relevant if reverting to old process-kill design) | Orphaned child processes from `ros2 launch` holding USB handles | Not applicable to current republish design | **No** — this failure mode doesn’t exist in the current architecture at all, since we no longer kill/restart camera processes |
| `/dev/videoN` devices missing inside container | Camera wasn’t plugged in before `docker compose up -d` | Always plug in cameras first | **Yes** — same root cause as above, will recur if the startup order isn’t followed |
| Topics not visible across Jetson↔︎laptop | Wrong network (client isolation) or CycloneDDS bound to wrong interface | Confirm on `RAL_robots` or radio link, check `cyclone_dds.xml` interface IP | **No** — network and CycloneDDS config are now both settled and documented above; only a risk if someone changes networks without updating config |
| `ros2 topic list` shows nothing at all | Not on the container, or not sourced | `docker exec -it rover-container bash`, then source setup files | **Yes** — easy to forget a sourcing step; will keep happening to anyone new to the workflow |

---

---

## 10. Device Numbering Instability (`/dev/videoN`, `/dev/hidrawN`)

Both the ZED2i and RealSense expose themselves as multiple Linux video device nodes (`/dev/video0`, `/dev/video1`, etc.), and these numbers are **not fixed** — they’re assigned dynamically by the kernel in the order devices are detected.

Confirmed mapping (ZED2i plugged in first, then RealSense, both left connected):

| Device | Camera |
| --- | --- |
| `/dev/video0`, `/dev/video1` | ZED2i (2 nodes: left/right sensor) |
| `/dev/video2` → `/dev/video7` | RealSense D435 (6 nodes: color, depth, IR left, IR right, + metadata streams) |
| `/dev/hidraw0` | ZED2i MCU/sensors interface |

**This mapping only holds if cameras are plugged in in that exact order and left untouched.** If the RealSense is unplugged and replugged while the ZED2i stays connected, the RealSense’s device numbers shift (we observed it move to `/dev/video2`–`/dev/video7` after a replug, having previously been `/dev/video4`–`/dev/video9` when a second ZED2i was also present). The `docker-compose.yml` `devices:` list is hardcoded to specific numbers, so **if the plug order changes, the compose file’s device mappings will be wrong** and camera nodes will fail to find their devices inside the container.

**Practical rule for competition setup:** always plug in the ZED2i first, then the RealSense, and don’t unplug/replug either while the container is running. If a camera needs to be replugged, restart the container afterward (`docker compose down && up -d`) so it picks up the current device numbers — and re-verify with `ls /dev/video*` that the mapping still matches what’s in `docker-compose.yml` before assuming it’s fine.

We do **not** currently use udev rules to pin these to fixed, camera-specific names (e.g. `/dev/zed_video0`), which would eliminate this whole class of problem. This is worth doing before competition if there’s time, since it’s the kind of issue that could cause a confusing failure under time pressure in the field.

---

## 11. How the MikroTik Radio Link Relates to the Camera System

The radio link and the camera system are two independent pieces of infrastructure, but the camera system is entirely dependent on the radio working correctly — it’s the only path between the Jetson and the laptop in the field (no WiFi available at competition).

**What the radio provides:** a plain point-to-point Ethernet-like bridge between the Jetson (`192.168.1.20`) and the laptop (`192.168.1.10`), with sub-3ms latency and 50–100 Mbps throughput at ~80m. It has no awareness of ROS2, cameras, or any application-level concept — it’s just a wire replacement.

**What has to be layered on top of it for the camera system to work:**
1. **CycloneDDS must be told to use the radio interface specifically** — both machines have multiple network interfaces (WSL2’s virtual adapter, WiFi, etc.), and DDS discovery (which relies on multicast) needs to go out over the radio’s interface, not one of the others. This is the `cyclone_dds.xml` `NetworkInterfaceAddress` setting on both ends.
2. **The radio must not have client isolation** — this isn’t a concern for the MikroTik link itself (it’s a private point-to-point bridge we control), but it’s exactly the problem that ruled out university WiFi networks during development, and is worth remembering if the team ever considers a different wireless setup.
3. **Bandwidth budget** — the `camera_manager` republish design exists specifically because the radio, while generous (50-100 Mbps), is still a shared, finite resource that also needs to carry other rover telemetry (arm control, GPS, IMU, heartbeat). Sending both camera streams at once was an avoidable waste of that budget; the republish design means the camera system only ever asks for as much radio bandwidth as one active feed needs.
4. **The radio is a single point of failure for the whole camera pipeline** — if the MikroTik link drops, both cameras become invisible to the laptop simultaneously, even though both nodes are still running fine locally on the Jetson. Worth keeping in mind for competition troubleshooting: if the camera feed disappears, check the radio link status before assuming it's a camera or software problem.