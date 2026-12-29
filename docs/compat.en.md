# Compatibility Verification: Ubuntu / Fedora (containerd containers)

[中文](compat.md) | English | [日本語](compat.ja.md) | [偽中国語](compat.pcn.md)

On a Pocket Linglong (Linglong Host) device, using containerd / nerdctl to start **Ubuntu 24.04** and **Fedora 41** containers,
we verify that the AppImage (with linghud bundled) can, on non-NixOS distributions: extract and run → install the background service → read device state over the socket.

> This is verification **inside containers**: the kernel and hardware come from the device, while user space is each distribution's minimal image.
> Verification on a real distribution desktop has not been done yet (see "Unverified").

## Environment

- Host: Linglong Host (AMD Ryzen 7 8840U), NixOS, KDE Wayland; containerd active, nerdctl 2.4.2
- Images: `ubuntu:24.04` (24.04.5 LTS), `fedora:41` (Container Image) — official minimal images, **without systemd**
- How the containers are run:
  ```sh
  sudo nerdctl run -d --name lh-ubuntu \
    --privileged --systemd=always --security-opt privileged-without-host-devices \
    --net host ubuntu:24.04 sleep infinity
  sudo nerdctl exec lh-ubuntu sh -c 'apt-get update && apt-get install -y --no-install-recommends systemd systemd-sysv dbus'
  sudo nerdctl commit lh-ubuntu linghu-test/ubuntu:24.04-sysd
  sudo nerdctl rm -f lh-ubuntu
  sudo nerdctl run -d --name lh-ubuntu \
    --privileged --systemd=always --security-opt privileged-without-host-devices \
    --net host linghu-test/ubuntu:24.04-sysd /sbin/init
  # Fedora: dnf install -y systemd, otherwise the same
  ```
  Note that nerdctl requires `--security-opt privileged-without-host-devices` when `--privileged` and `--systemd` are used together,
  otherwise it exits fatally (observed error: `if --privileged is used with systemd ... must also be used`).

## Results

| Check | Ubuntu 24.04 | Fedora 41 | Notes |
|---|---|---|---|
| AppImage extract-and-run (`APPIMAGE_EXTRACT_AND_RUN=1` + `QT_QPA_PLATFORM=offscreen`) | Pass | Pass | Only needs `/tmp` writable in the container, no host dependencies |
| `--install-service` (install-service.sh) | Pass | Pass | Copies to `/opt/linghu`, creates the `linghu` group, writes `linghud.service`, `systemctl restart` |
| `linghud.service` active | Pass | Pass | `is-system-running` = running |
| `/run/linghud.sock` | `srw-rw---- root linghu` | Same | socket group = `linghu` |
| `state.get` (over socket) | ok=true, CPU/GPU temperatures and power draw from the shared kernel | Same | `--probe-state` goes through the real socket |
| Regular user (in the `linghu` group) access | Pass | — | after `useradd -u 1001 alice`, `usermod -aG linghu alice`, `su - alice` calls `state.get` |
| `ryzenadj` (wrapper inside the AppImage) | Executable, `tdp.available=true` | — | `/opt/linghu/bin/ryzenadj` → the AppImage's bundled glibc loader runs `/opt/linghu/usr/libexec/ryzenadj` |
| `deps.get` truthfully reports missing items | `/dev/port`, `nmcli`, `modprobe`, `/dev/input` are false | — | see "External Dependencies" below |

## Compatibility Issues Fixed (in this change)

- **`linghud`'s ffmpeg path**: it used to be hardcoded to `/run/current-system/sw/bin/ffmpeg` (NixOS-specific).
  Changed to `find_ffmpeg()`: `LINGHU_FFMPEG` environment variable → common paths → `PATH` search; reports a clear error if not found.
  Without ffmpeg in the container, GPU load verification says plainly that ffmpeg is missing (on the device the NixOS path works as before).
- **`ryzenadj` bundled in the AppImage**: distribution repositories generally do not provide it; the AppImage now ships
  `/opt/linghu/usr/libexec/ryzenadj` + a `bin/ryzenadj` wrapper (using the AppImage's glibc loader, independent of the host glibc version).
- **AppRun gains `--linghud` / `--install-service`** two subcommands (systemd unit and pkexec install entry point).

## External Dependencies (provided by the system, not inside the AppImage)

| Item | Purpose | Ubuntu 24.04 minimal image | Fedora 41 minimal image | Notes |
|---|---|---|---|---|
| `nmcli` | Wi-Fi hotspot | Absent | Absent | Desktop distributions usually have NetworkManager; `deps.get` reports hotspot missing |
| `modprobe` | Virtual display (vkms) | Absent | `/usr/sbin/modprobe` | Requires kmod |
| `ffmpeg` | GPU load verification (VAAPI) | Absent | Absent | **Not bundled** (Nix's ffmpeg closure is 1 GB); set `LINGHU_FFMPEG` or install `ffmpeg` |
| `pkexec` | Elevation for in-app "Install Service" | Absent (minimal container) | Absent (minimal container) | Provided by polkit on desktop distributions; alternatively `sudo <AppImage> --install-service` |
| `/dev/port`, `/dev/input` | EC/fan/LED, input events | Not exposed in this container (`privileged-without-host-devices`) | Same | Present on a real system (linghud runs as root) |

## Known Issues (unfixed)

- **Cross-user directory conflict with `APPIMAGE_EXTRACT_AND_RUN=1`**: the AppImage runtime extracts to
  `/tmp/appimage_extracted_<hash>` (0700, owned by the user who extracted first). After root has run it once, a regular user running the same AppImage gets
  `fopen error: Permission denied` → `Failed to extract AppImage` (observed in the Ubuntu container).
  Normal FUSE mounts are unaffected; in environments without FUSE, have each user run `--appimage-extract` into their own directory and then use `squashfs-root/AppRun`;
  verified to work (alice called `state.get` successfully this way).

## Unverified

- Real Ubuntu / Fedora **desktop** installation (the container has no Wayland session and no polkit dialogs).
- In-container GPU load verification (no ffmpeg), hotspot (no nmcli), virtual display (Ubuntu has no modprobe) — for these, only "missing dependencies are reported truthfully" was verified.
- Behavior of the `APPIMAGE` environment variable in non-extract-and-run mode (not tested; the container has no FUSE).

## Install button (AppImage → pkexec) on the NixOS desktop

2026-12-29, NixOS + KDE Wayland (graphical session; launched via KRunner so the process belongs to the graphical session):

1. Gate "未检测到玲狐服务，请先安装。" — `screenshots/install/gate-missing.png`
2. Click "安装服务" → the AppImage branch dialog (explains pkexec, /opt/linghu, the linghu group, linghud.service) — `screenshots/install/install-dialog.png`
3. Click "安装后台服务" → the polkit graphical prompt "Authentication is needed to run `/tmp/linghu-gate.AppImage --install-service' as the super user" — `screenshots/install/pkexec-auth.png`
4. Cancel → the dialog shows "安装失败（退出码 …）" — `screenshots/install/pkexec-cancelled.png`

Implementation notes:
- pkexec must be called with `--disable-internal-agent`: a GUI process has no controlling tty; without it pkexec tries to create a textual
  agent and exits with `Error opening current controlling terminal` (exit code 127 observed) instead of using the polkit graphical agent.
- QProcess is asynchronous (`finished` signal): the previous synchronous `waitForFinished` froze the UI while the prompt was up.
- A process started from an ssh session does not belong to the graphical session, so polkit answers `No authentication agent found` — an
  environment limitation, not a button bug.

**Not verified**: entering a password and completing the install on a non-NixOS desktop (install-service.sh refuses on NixOS and points to the
NixOS module; the script itself ran successfully as root in the Ubuntu/Fedora containers, see above).
