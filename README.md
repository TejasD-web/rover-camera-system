# Rover Camera System — ZED2i / RealSense Live Feed & Switching

This repository contains the ROS2 C++ nodes I personally designed and implemented for the **TerraformersURC** Mars rover team (University of Maryland), as part of our preparation for the CIRC international rover competition (August 2026).

The full rover software stack is maintained across several team repositories under the [TerraformersURC](https://github.com/TerraformersURC) GitHub organization. This repo is a personal snapshot containing only the files I wrote and own — it is not a standalone buildable package, but a reference to the design and code for portfolio purposes.

---

## What this code does

The rover carries two cameras — a ZED2i stereo camera and an Intel RealSense D435 — both connected to an NVIDIA Jetson Orin Nano running inside a Docker container. Camera feeds are streamed live to a base station laptop over a dedicated 5GHz point-to-point radio link (2x MikroTik Metal 52 ac units), since no WiFi or internet is available in the field at competition.

The core problem this code solves: **only one camera should be visible to the operator at a time, and only one camera's data should ever cross the radio link — but switching between them needs to be instant**, with no delay for the operator during a live competition run.

### Architecture

```
Jetson (rover):
  ZED2i  ──> zed_wrapper node (Stereolabs, always running)
  RealSense ──> realsense2_camera node (Intel, always running)
       │
       ├──> camera_manager.cpp  (MY CODE)
       │      - subscribes to both camera topics locally
       │      - republishes ONLY the currently active camera's frames
       │        to a single shared topic
       │      - exposes a ROS2 service (/switch_camera) to change
       │        which camera is active
       │
       ▼
  /shared_camera_topic  ──(radio link)──>

Laptop (base station):
  zed_feed_viewer_dual.cpp  (MY CODE)
       - subscribes to /shared_camera_topic
       - displays the live feed in an OpenCV window
       - press '1' / '2' to call /switch_camera and instantly
         swap which camera is active
```

Because both camera SDKs stay running continuously on the Jetson, switching is instant — it's just a variable flip inside `camera_manager`, not a process restart. Only the active camera's frames are ever republished, so the radio link only ever carries one video stream at a time regardless of how many cameras exist.

---

## Files in this repo

| File | What it does |
|---|---|
| `src/camera_manager.cpp` | ROS2 node (Jetson-side). Subscribes to both raw camera topics, republishes only the active one to `/shared_camera_topic`, and hosts the `/switch_camera` service. |
| `src/zed_feed_viewer.cpp` | ROS2 node (laptop-side). Original single-camera viewer — subscribes directly to the ZED2i's compressed image topic and displays it in an OpenCV window. |
| `src/zed_feed_viewer_dual.cpp` | ROS2 node (laptop-side). Current viewer — subscribes to `/shared_camera_topic`, displays the feed, and lets the operator switch cameras via keypress by calling the `/switch_camera` service. |
| `srv/SwitchCamera.srv` | Custom ROS2 service definition used by `camera_manager` and the viewer to change the active camera. |
| `CAMERA_SYSTEM_DOCUMENTATION.md` | Full internal documentation I authored for the team — architecture, hardware, network setup, Docker/CUDA fixes, troubleshooting reference, and known issues. Written to onboard teammates and preserve institutional knowledge; included here as a demonstration of technical writing and systems-level thinking, not as a description of code solely written by me (it covers the ZED SDK, RealSense SDK, and radio hardware, which are third-party/hardware components, plus some team-shared config). |
| `mikrotik_radio_setup.md` | Documentation of the point-to-point 5GHz radio bridge I configured (2x MikroTik Metal 52 ac units) that this whole camera pipeline streams over — hardware setup, WinBox configuration, wireless troubleshooting, and throughput testing. This is hands-on hardware/networking work I did directly, distinct from the ROS2 code above. |

---

## Key design decisions

- **Compressed image topics, not raw** — raw ZED2i frames at HD720 run ~2.8MB/frame; compressed JPEG topics are 10–20x smaller, which matters significantly over a bandwidth-limited radio link.
- **`BEST_EFFORT` QoS (`rclcpp::SensorDataQoS()`)** instead of the ROS2 default `RELIABLE` — for live video, dropping a late frame and showing the next one is correct behavior; `RELIABLE` would cause growing lag as the link tries to guarantee delivery of every frame in order.
- **Always-on + republish, not process kill/restart** — an earlier version of `camera_manager` killed and relaunched the inactive camera's ROS2 node on every switch. This worked but introduced a 5–10 second delay (mostly ZED SDK/CUDA reinitialization) and a real reliability bug: killing only the parent `ros2 launch` process left orphaned child processes holding onto USB device handles, which could hang subsequent camera switches indefinitely. Redesigning around a lightweight subscribe-and-conditionally-republish pattern eliminated both problems entirely, at the cost of both cameras' SDKs running continuously in the background (acceptable, given Jetson resource headroom in testing).

---

## Broader context (not code artifacts, but part of this work)

Beyond the ROS2 code above, this project also involved:
- Debugging a CUDA library conflict inside Docker on the Jetson's integrated GPU (`LD_PRELOAD` fix for the correct `libcuda.so.1`)
- Configuring the point-to-point MikroTik radio bridge the camera feed streams over — see `mikrotik_radio_setup.md` for the full hardware setup, WinBox configuration, wireless troubleshooting (including the `station` vs `station pseudobridge` fix), and throughput testing
- Setting up CycloneDDS for cross-machine ROS2 discovery over that radio link
- Diagnosing and fixing several Docker device-passthrough issues (GPU device nodes, video devices, ZED2i's HID/MCU interface requiring a udev rule)

Most of this is documented in detail in `CAMERA_SYSTEM_DOCUMENTATION.md` and `mikrotik_radio_setup.md`.
