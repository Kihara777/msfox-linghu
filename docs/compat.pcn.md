# 互換性検証：Ubuntu / Fedora（containerd container）

[中文](compat.md) | [English](compat.en.md) | [日本語](compat.ja.md) | 偽中国語

口袋玲瓏（Linglong Host）機器 上、containerd / nerdctl 以 **Ubuntu 24.04** 與 **Fedora 41** container 起動、
AppImage（linghud 内蔵）非 NixOS 配布版 中 検証：展開 実行 → 後台服務 導入 → socket 経由 機器状態 読取。

> 本 **container 内** 之 検証：kernel 與 硬体 機器 由来、利用者態 各 配布版 最小 image。
> 真実 配布版 机上 之 検証 未実施（「未検証」参照）。

## 環境

- 宿主：Linglong Host（AMD Ryzen 7 8840U）、NixOS、KDE Wayland；containerd active、nerdctl 2.4.2
- image：`ubuntu:24.04`（24.04.5 LTS）、`fedora:41`（Container Image）——公式 最小 image、**systemd 含不**
- container 実行法：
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
  # Fedora：dnf install -y systemd、其余 同様
  ```
  注意：nerdctl `--privileged` 與 `--systemd` 同時使用 時 `--security-opt privileged-without-host-devices` 追加 要求、
  無 場合 直接 fatal 終了（実測 誤謬：`if --privileged is used with systemd ... must also be used`）。

## 結果

| 検査 | Ubuntu 24.04 | Fedora 41 | 備考 |
|---|---|---|---|
| AppImage 展開実行（`APPIMAGE_EXTRACT_AND_RUN=1` + `QT_QPA_PLATFORM=offscreen`） | 通過 | 通過 | 唯一 container 内 `/tmp` 書込可能 必要、宿主依存 無 |
| `--install-service`（install-service.sh） | 通過 | 通過 | `/opt/linghu` 複製、`linghu` 組 作成、`linghud.service` 書込、`systemctl restart` |
| `linghud.service` active | 通過 | 通過 | `is-system-running` = running |
| `/run/linghud.sock` | `srw-rw---- root linghu` | 同左 | socket 所属組 = `linghu` |
| `state.get`（socket 経由） | ok=true、CPU/GPU 温度、功耗 共有 kernel 由来 | 同左 | `--probe-state` 真実 socket 経由 |
| 一般利用者（`linghu` 組 加入）接続 | 通過 | — | `useradd -u 1001 alice`、`usermod -aG linghu alice` 後 `su - alice` 以 `state.get` 呼出 |
| `ryzenadj`（AppImage 内 wrapper） | 実行可能、`tdp.available=true` | — | `/opt/linghu/bin/ryzenadj` → AppImage 内蔵 glibc loader 以 `/opt/linghu/usr/libexec/ryzenadj` 実行 |
| `deps.get` 欠落 如実 報告 | `/dev/port`、`nmcli`、`modprobe`、`/dev/input` false | — | 下記「外部依存」参照 |

## 修正済 互換問題（今回 変更）

- **`linghud` 之 ffmpeg 路径**：元来 固定書込 `/run/current-system/sw/bin/ffmpeg`（NixOS 専有）。
  `find_ffmpeg()` 変更：`LINGHU_FFMPEG` 環境変数 → 常見 路径 → `PATH` 検索；発見 不能 時 明確 誤謬 報告。
  container 内 ffmpeg 無 時 GPU 負荷検証 明示的 ffmpeg 欠 報告（機器 上 NixOS 路径、従来 通 動作）。
- **`ryzenadj` AppImage 内蔵**：配布版 軟体源 通常 提供 無；AppImage 現在
  `/opt/linghu/usr/libexec/ryzenadj` + `bin/ryzenadj` wrapper 附帯（AppImage 之 glibc loader 使用、宿主 glibc 版 依存 無）。
- **AppRun `--linghud` / `--install-service`** 二 子指令 追加（systemd 単元 與 pkexec 導入 入口）。

## 外部依存（系統 提供、AppImage 内 含不）

| 項目 | 用途 | Ubuntu 24.04 最小 image | Fedora 41 最小 image | 説明 |
|---|---|---|---|---|
| `nmcli` | Wi-Fi 熱点 | 無 | 無 | 机上配布版 通常 NetworkManager 有；`deps.get` hotspot 欠 報告 |
| `modprobe` | 仮想屏幕（vkms） | 無 | `/usr/sbin/modprobe` | kmod 必要 |
| `ffmpeg` | GPU 負荷検証（VAAPI） | 無 | 無 | **内蔵 不**（Nix 之 ffmpeg 閉包 1 GB）；`LINGHU_FFMPEG` 設定 或 `ffmpeg` 導入 可能 |
| `pkexec` | app 内「服務 導入」権限昇格 | 無（container 最小） | 無（container 最小） | 机上配布版 polkit 提供；`sudo <AppImage> --install-service` 可能 |
| `/dev/port`、`/dev/input` | EC/風扇/LED、入力 event | 本 container 未提供（`privileged-without-host-devices`） | 同左 | 真実 系統（root linghud 実行）有 |

## 既知 問題（未修正）

- **`APPIMAGE_EXTRACT_AND_RUN=1` 之 跨利用者 目録 衝突**：AppImage runtime
  `/tmp/appimage_extracted_<hash>`（0700、初回 展開 利用者 所属）展開。root 先行 実行 後、一般利用者 同一 AppImage 再実行 時
  `fopen error: Permission denied` → `Failed to extract AppImage`（Ubuntu container 内 実測）。
  正常 FUSE 掛載 影響 無；FUSE 無 環境 各利用者 自行 `--appimage-extract` 以 自己 目録 展開、`squashfs-root/AppRun` 使用、
  実測 可能（alice 此 方式 `state.get` 呼出 成功）。

## 未検証

- 真実 Ubuntu / Fedora **机上** 導入（container 内 Wayland 会期 無、polkit 弾窓 無）。
- container 内 GPU 負荷検証（ffmpeg 無）、熱点（nmcli 無）、仮想屏幕（Ubuntu modprobe 無）——此等 只「依存 欠落 如実 報告」検証。
- `APPIMAGE` 環境変数 非 extract-and-run 模式 下 之 挙動（container FUSE 無 未測試）。

## 安裝 button（AppImage → pkexec）NixOS 桌面上 検証

2026-12-29、NixOS + KDE Wayland（図形 session；KRunner 経由 起動、該 process 図形 session 所属）：

1. Gate「未检测到玲狐服務，請先安裝。」—— `screenshots/install/gate-missing.png`
2. 「安裝服務」押下 → AppImage 分岐 dialog（pkexec、/opt/linghu、linghu 組、linghud.service 説明）—— `screenshots/install/install-dialog.png`
3. 「安裝後臺服務」押下 → polkit 図形 認証 window「Authentication is needed to run `/tmp/linghu-gate.AppImage --install-service' as the super user」—— `screenshots/install/pkexec-auth.png`
4. 取消 → dialog 表示「安裝失敗（退出碼 …）」—— `screenshots/install/pkexec-cancelled.png`

実装要点：
- pkexec 必須 `--disable-internal-agent`：GUI process 無 controlling tty，無之 pkexec 試作 文本 認証器、以
  `Error opening current controlling terminal` 終了（実測 退出碼 127），不走 polkit 図形 agent。
- QProcess 改 非同期（`finished` signal）：旧 同期 `waitForFinished` 認証中 UI 凍結。
- ssh session 起動 process 不属 図形 session、polkit 返 `No authentication agent found`——環境 制限、非 button 之 缺陷。

**未検証**：非 NixOS 桌面上 入力 password 完成 安裝 全経路（NixOS 上 install-service.sh 拒否 並 促 用 NixOS module；
script 自身 Ubuntu/Fedora container 内 root 実行 成功、見上）。
