# 兼容性验证：Ubuntu / Fedora（containerd 容器）

中文 | [English](compat.en.md) | [日本語](compat.ja.md) | [偽中国語](compat.pcn.md)

在口袋玲珑（Linglong Host）设备上，用 containerd / nerdctl 起 **Ubuntu 24.04** 与 **Fedora 41** 容器，
验证 AppImage（内置 linghud）能在非 NixOS 发行版中：解包运行 → 安装后台服务 → 通过 socket 读到设备状态。

> 这是**容器里**的验证：内核与硬件来自设备，用户态是各发行版的最小镜像。
> 真实发行版桌面的验证尚未做（见「未验证」）。

## 环境

- 宿主：Linglong Host（AMD Ryzen 7 8840U），NixOS，KDE Wayland；containerd active，nerdctl 2.4.2
- 镜像：`ubuntu:24.04`（24.04.5 LTS）、`fedora:41`（Container Image）——官方最小镜像，**不含 systemd**
- 容器跑法：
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
  # Fedora：dnf install -y systemd，其余相同
  ```
  注意 nerdctl 要求 `--privileged` 与 `--systemd` 同用时加 `--security-opt privileged-without-host-devices`，
  否则直接 fatal 退出（实测报错：`if --privileged is used with systemd ... must also be used`）。

## 结果

| 检查 | Ubuntu 24.04 | Fedora 41 | 备注 |
|---|---|---|---|
| AppImage 解包运行（`APPIMAGE_EXTRACT_AND_RUN=1` + `QT_QPA_PLATFORM=offscreen`） | 通过 | 通过 | 仅需容器内的 `/tmp` 可写，无宿主依赖 |
| `--install-service`（install-service.sh） | 通过 | 通过 | 复制到 `/opt/linghu`、建 `linghu` 组、写 `linghud.service`、`systemctl restart` |
| `linghud.service` active | 通过 | 通过 | `is-system-running` = running |
| `/run/linghud.sock` | `srw-rw---- root linghu` | 同左 | socket 属组 = `linghu` |
| `state.get`（经 socket） | ok=true，CPU/GPU 温度、功耗来自共享内核 | 同左 | `--probe-state` 走真实 socket |
| 普通用户（加入 `linghu` 组）访问 | 通过 | — | `useradd -u 1001 alice`，`usermod -aG linghu alice` 后 `su - alice` 调 `state.get` |
| `ryzenadj`（AppImage 内 wrapper） | 可执行，`tdp.available=true` | — | `/opt/linghu/bin/ryzenadj` → AppImage 自带 glibc loader 运行 `/opt/linghu/usr/libexec/ryzenadj` |
| `deps.get` 如实报告缺失 | `/dev/port`、`nmcli`、`modprobe`、`/dev/input` 为 false | — | 见下「外部依赖」 |

## 已修的兼容问题（本次改动）

- **`linghud` 的 ffmpeg 路径**：原来硬编码 `/run/current-system/sw/bin/ffmpeg`（NixOS 专有）。
  改为 `find_ffmpeg()`：`LINGHU_FFMPEG` 环境变量 → 常见路径 → `PATH` 搜索；找不到时报明确错误。
  容器里没有 ffmpeg 时 GPU 负载验证会明白地说缺 ffmpeg（设备上是 NixOS 路径，照旧工作）。
- **`ryzenadj` 内置 AppImage**：发行版软件源一般不提供；AppImage 现在带
  `/opt/linghu/usr/libexec/ryzenadj` + `bin/ryzenadj` wrapper（用 AppImage 的 glibc loader，不依赖宿主 glibc 版本）。
- **AppRun 增加 `--linghud` / `--install-service`** 两个子命令（systemd 单元与 pkexec 安装入口）。

## 外部依赖（系统提供，不在 AppImage 内）

| 项 | 用途 | Ubuntu 24.04 最小镜像 | Fedora 41 最小镜像 | 说明 |
|---|---|---|---|---|
| `nmcli` | Wi-Fi 热点 | 无 | 无 | 桌面发行版一般有 NetworkManager；`deps.get` 报 hotspot 缺 |
| `modprobe` | 虚拟显示器（vkms） | 无 | `/usr/sbin/modprobe` | 需要 kmod |
| `ffmpeg` | GPU 负载验证（VAAPI） | 无 | 无 | **未内置**（Nix 的 ffmpeg 闭包 1 GB）；可设 `LINGHU_FFMPEG` 或安装 `ffmpeg` |
| `pkexec` | 应用内「安装服务」提权 | 无（容器最小） | 无（容器最小） | 桌面发行版由 polkit 提供；也可 `sudo <AppImage> --install-service` |
| `/dev/port`、`/dev/input` | EC/风扇/LED、输入事件 | 本容器未给（`privileged-without-host-devices`） | 同左 | 真实系统（root 运行 linghud）有 |

## 已知问题（未修）

- **`APPIMAGE_EXTRACT_AND_RUN=1` 的跨用户目录冲突**：AppImage runtime 解包到
  `/tmp/appimage_extracted_<hash>`（0700，属首次解包的用户）。root 先跑过之后，普通用户再跑同一 AppImage 会
  `fopen error: Permission denied` → `Failed to extract AppImage`（Ubuntu 容器里实测）。
  正常 FUSE 挂载不受影响；无 FUSE 环境下让各用户自行 `--appimage-extract` 到自己的目录再用 `squashfs-root/AppRun`，
  实测可行（alice 以此方式调 `state.get` 成功）。

## 未验证

- 真实 Ubuntu / Fedora **桌面**安装（容器里没有 Wayland 会话、没有 polkit 弹窗）。
- 容器内 GPU 负载验证（没有 ffmpeg）、热点（没有 nmcli）、虚拟显示器（Ubuntu 无 modprobe）——这些只验证了「依赖缺失会被如实报告」。
- `APPIMAGE` 环境变量在非 extract-and-run 模式下的行为（容器无 FUSE 未测）。

## 安装按钮（AppImage → pkexec）在 NixOS 桌面上的验证

2026-12-29，NixOS + KDE Wayland（图形会话；通过 KRunner 启动，使进程属于图形 session）：

1. Gate「未检测到玲狐服务，请先安装。」—— `screenshots/install/gate-missing.png`
2. 点「安装服务」→ AppImage 分支对话框（说明 pkexec、/opt/linghu、linghu 组、linghud.service）—— `screenshots/install/install-dialog.png`
3. 点「安装后台服务」→ polkit 图形授权窗口「Authentication is needed to run `/tmp/linghu-gate.AppImage --install-service' as the super user」—— `screenshots/install/pkexec-auth.png`
4. 取消 → 对话框显示「安装失败（退出码 …）」—— `screenshots/install/pkexec-cancelled.png`

实现要点：
- pkexec 必须带 `--disable-internal-agent`：GUI 进程没有 controlling tty，不带它时 pkexec 会试图建文本认证器并以
  `Error opening current controlling terminal` 退出（实测退出码 127），而不是走 polkit 图形代理。
- QProcess 改为异步（`finished` 信号）：没弹窗之前的同步 `waitForFinished` 会冻结界面。
- 从 ssh 会话启动的进程不属于图形 session，polkit 会回 `No authentication agent found`——这是环境限制，不是按钮的错。

**未验证**：在非 NixOS 桌面上输密码、真正完成安装的整条链路（NixOS 上 install-service.sh 会拒绝并提示用 NixOS 模块；脚本本身已在 Ubuntu/Fedora 容器里以 root 跑通，见上）。
