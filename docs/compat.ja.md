# 互換性検証：Ubuntu / Fedora（containerd コンテナ）

[中文](compat.md) | [English](compat.en.md) | 日本語 | [偽中国語](compat.pcn.md)

ポケット玲瓏（Linglong Host）のデバイス上で、containerd / nerdctl を使って **Ubuntu 24.04** と **Fedora 41** のコンテナを起動し、
AppImage（linghud 組み込み）が NixOS 以外のディストリビューションで動くかを検証：展開して実行 → バックエンドサービスをインストール → socket 経由でデバイス状態を読む。

> これは**コンテナ内**での検証です：カーネルとハードウェアはデバイス由来、ユーザーランドは各ディストリビューションの最小イメージ。
> 実際のディストリビューションのデスクトップでの検証はまだ行っていません（「未検証」を参照）。

## 環境

- ホスト：Linglong Host（AMD Ryzen 7 8840U）、NixOS、KDE Wayland；containerd active、nerdctl 2.4.2
- イメージ：`ubuntu:24.04`（24.04.5 LTS）、`fedora:41`（Container Image）——公式の最小イメージ、**systemd を含まない**
- コンテナの動かし方：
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
  # Fedora：dnf install -y systemd、それ以外は同じ
  ```
  注意：nerdctl は `--privileged` と `--systemd` を同時に使う場合 `--security-opt privileged-without-host-devices` を加える必要があり、
  そうでなければ即座に fatal で終了する（実測のエラー：`if --privileged is used with systemd ... must also be used`）。

## 結果

| チェック | Ubuntu 24.04 | Fedora 41 | 備考 |
|---|---|---|---|
| AppImage の展開実行（`APPIMAGE_EXTRACT_AND_RUN=1` + `QT_QPA_PLATFORM=offscreen`） | 合格 | 合格 | コンテナ内の `/tmp` に書き込めればよく、ホスト依存なし |
| `--install-service`（install-service.sh） | 合格 | 合格 | `/opt/linghu` にコピー、`linghu` グループを作成、`linghud.service` を書き込み、`systemctl restart` |
| `linghud.service` active | 合格 | 合格 | `is-system-running` = running |
| `/run/linghud.sock` | `srw-rw---- root linghu` | 同じ | ソケットのグループ = `linghu` |
| `state.get`（socket 経由） | ok=true、CPU/GPU 温度・消費電力は共有カーネル由来 | 同じ | `--probe-state` は実際の socket を使う |
| 一般ユーザー（`linghu` グループに所属）でのアクセス | 合格 | — | `useradd -u 1001 alice`、`usermod -aG linghu alice` の後に `su - alice` で `state.get` を呼び出す |
| `ryzenadj`（AppImage 内の wrapper） | 実行可能、`tdp.available=true` | — | `/opt/linghu/bin/ryzenadj` → AppImage 同梱の glibc loader で `/opt/linghu/usr/libexec/ryzenadj` を実行 |
| `deps.get` が不足を正直に報告 | `/dev/port`、`nmcli`、`modprobe`、`/dev/input` が false | — | 下の「外部依存」を参照 |

## 修正済みの互換性問題（今回の変更）

- **`linghud` の ffmpeg パス**：元は `/run/current-system/sw/bin/ffmpeg`（NixOS 固有）をハードコードしていた。
  `find_ffmpeg()` に変更：`LINGHU_FFMPEG` 環境変数 → 一般的なパス → `PATH` 検索；見つからなければ明確なエラーを出す。
  コンテナに ffmpeg が無い場合、GPU 負荷検証は ffmpeg が無いことをはっきり告げる（デバイス上は NixOS のパスで従来どおり動作する）。
- **`ryzenadj` を AppImage に同梱**：ディストリビューションのリポジトリでは通常提供されない；AppImage は現在
  `/opt/linghu/usr/libexec/ryzenadj` + `bin/ryzenadj` wrapper を含む（AppImage の glibc loader を使い、ホストの glibc バージョンに依存しない）。
- **AppRun に `--linghud` / `--install-service` の 2 サブコマンドを追加**（systemd ユニットと pkexec インストールの入口）。

## 外部依存（システム提供、AppImage には含まれない）

| 項目 | 用途 | Ubuntu 24.04 最小イメージ | Fedora 41 最小イメージ | 説明 |
|---|---|---|---|---|
| `nmcli` | Wi-Fi ホットスポット | なし | なし | デスクトップ向けディストリビューションには通常 NetworkManager がある；`deps.get` は hotspot の欠落を報告 |
| `modprobe` | 仮想ディスプレイ（vkms） | なし | `/usr/sbin/modprobe` | kmod が必要 |
| `ffmpeg` | GPU 負荷検証（VAAPI） | なし | なし | **未同梱**（Nix の ffmpeg クロージャは 1 GB）；`LINGHU_FFMPEG` を設定するか `ffmpeg` をインストール可 |
| `pkexec` | アプリ内「サービスのインストール」の権限昇格 | なし（最小コンテナ） | なし（最小コンテナ） | デスクトップ向けディストリビューションは polkit が提供；`sudo <AppImage> --install-service` も可 |
| `/dev/port`、`/dev/input` | EC/ファン/LED、入力イベント | このコンテナでは未提供（`privileged-without-host-devices`） | 同じ | 実システム（root で linghud を実行）では存在する |

## 既知の問題（未修正）

- **`APPIMAGE_EXTRACT_AND_RUN=1` のユーザー間ディレクトリ衝突**：AppImage runtime は
  `/tmp/appimage_extracted_<hash>`（0700、最初に展開したユーザーの所有）に展開する。root が先に実行した後、一般ユーザーが同じ AppImage を実行すると
  `fopen error: Permission denied` → `Failed to extract AppImage`（Ubuntu コンテナで実測）。
  正常な FUSE マウントは影響を受けない；FUSE の無い環境では各ユーザーが自分で `--appimage-extract` して自分のディレクトリに展開し `squashfs-root/AppRun` を使う。
  実測で可能（alice はこの方法で `state.get` の呼び出しに成功）。

## 未検証

- 実際の Ubuntu / Fedora の**デスクトップ**インストール（コンテナには Wayland セッションも polkit ダイアログもない）。
- コンテナ内での GPU 負荷検証（ffmpeg なし）、ホットスポット（nmcli なし）、仮想ディスプレイ（Ubuntu は modprobe なし）——これらは「依存の欠落が正直に報告される」ことだけを検証した。
- extract-and-run 以外のモードでの `APPIMAGE` 環境変数の挙動（コンテナに FUSE が無く未測定）。

## インストールボタン（AppImage → pkexec）の NixOS デスクトップ上での検証

2026-12-29、NixOS + KDE Wayland（グラフィカルセッション。KRunner 経由で起動し、プロセスをグラフィカルセッションに属させた）：

1. Gate「未検出玲狐服務、請先安裝。」—— `screenshots/install/gate-missing.png`
2. 「安裝服務」を押す → AppImage 分岐のダイアログ（pkexec、/opt/linghu、linghu グループ、linghud.service の説明）—— `screenshots/install/install-dialog.png`
3. 「安裝後臺服務」を押す → polkit のグラフィカル認証ウィンドウ「Authentication is needed to run `/tmp/linghu-gate.AppImage --install-service' as the super user」—— `screenshots/install/pkexec-auth.png`
4. キャンセル → ダイアログに「安裝失敗（退出碼 …）」—— `screenshots/install/pkexec-cancelled.png`

実装の要点：
- pkexec には `--disable-internal-agent` が必要。GUI プロセスには controlling tty が無く、付けないと pkexec はテキスト認証エージェントを作ろうとして
  `Error opening current controlling terminal` で終了する（実測終了コード 127）。polkit のグラフィカルエージェントへは進まない。
- QProcess は非同期（`finished` シグナル）にした。以前の同期 `waitForFinished` は認証ウィンドウの間 UI を固まらせる。
- ssh セッションから起動したプロセスはグラフィカルセッションに属さないため、polkit は `No authentication agent found` を返す（環境の制限で、ボタンの不具合ではない）。

**未検証**：非 NixOS デスクトップでパスワードを入力しインストールを完了させる経路全体（NixOS では install-service.sh が NixOS モジュールを使うよう促して拒否する。
スクリプト自体は Ubuntu/Fedora コンテナで root として成功済み、上記参照）。
