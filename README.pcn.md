<p align="center">
  <img src="assets/logo/linghu-mark-app-256.png" width="128" alt="玲狐 Linghu">
</p>

<h1 align="center">玲狐 Linghu</h1>

<p align="center"><a href="README.md">中文</a> | <a href="README.en.md">English</a> | <a href="README.ja.md">日本語</a> | 偽中国語</p>

<p align="center">
  <strong>口袋玲瓏 之 Linux 制御面板</strong>
</p>

<p align="center">
  <a href="https://github.com/Kihara777/msfox-linghu/releases/tag/v0.2.0"><img src="https://img.shields.io/badge/release-v0.2.0-7C40F2?style=flat-square" alt="発布版 v0.2.0"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MITNC--1.1-6354B8?style=flat-square" alt="許諾 MITNC-1.1、源可視"></a>
  <br>
  <img src="https://img.shields.io/badge/platform-NixOS%20%2F%20Linux-3979AC?style=flat-square" alt="対象平台 NixOS / Linux">
  <img src="https://img.shields.io/badge/desktop-Qt%206%20%C2%B7%20KDE%20Plasma%206-087EAA?style=flat-square" alt="机上部品 Qt 6 與 KDE Plasma 6">
</p>

玲狐、**口袋玲瓏（Linglong Host、AMD Ryzen 7 8840U 折畳鍵盤主机）** 向 Qt 制御面板 與 KDE Plasma 6 小部品 提供。功耗、温度、風扇回転数 閲覧、系統·智能·専門 模式 間 切替、性能段階別 iGPU 個別設定 可能。

本 社区計画 之 物、玲瓏（Linglong）公式製品 非。

- **初回 NixOS 上 導入** → [flake 模組 以 服務 與 机上部品 導入](#nixos-導入)
- **本機 既存 `linghud` 有** → [Qt 前端 AppImage（v0.2.0、x86_64）下載](https://github.com/Kihara777/msfox-linghu/releases/download/v0.2.0/linghu-qt-0.2.0-x86_64.AppImage)

> [!IMPORTANT]
> [v0.2.0 発布頁](https://github.com/Kihara777/msfox-linghu/releases/tag/v0.2.0) 只 Qt 前端 提供、後台服務 含不。
> **`linghud` 起動中 無 場合、面板 硬体資料 無。** 他 Linux 配布版、先 [後台服務 設定](docs/install.pcn.md) 参照。

![玲狐首頁：服務 接続済、系統状態札 CPU 與 GPU 温度·功耗·風扇回転数·性能模式·電源状態 表示；右側 口袋玲瓏 機器線画、下方 七 機能入口 有。](docs/screenshots/qt-breezeblack/design-p0-home.png)

<p align="center">
  <sub>実機 截図 NixKits 之 <strong>BreezeBlack 主題</strong> 下 撮影（KDE Plasma 6、<code>breeze-black</code> 配色 與 風格）。</sub>
</p>

<p align="center">
  <a href="docs/screenshots/qt-breezeblack/design-p2-gpu.png">iGPU 調整</a>
  ·
  <a href="docs/screenshots/qt-breezeblack/design-p6-chat.png">本地助手「玲狐嬢」</a>
</p>

## NixOS 導入

既存 `flake.nix` 頂層 輸入 追加：

```nix
inputs.linghu.url = "github:Kihara777/msfox-linghu";
```

`outputs` 引数 内 `linghu` 受取、下記 設定 目標主机 之 `nixpkgs.lib.nixosSystem` 合入。`alice` 本機 login 名 変更、既存 模組 與 引数 保留。

```nix
specialArgs.hostUser = "alice";
modules = [
  # 既存 主机模組 保留
  linghu.nixosModules.linghu
  {
    services.linghu.enable = true;
    services.linghu.sunshine = false;
    services.linghu.assistant = false;
    services.linghu.comfyui = false;
    services.linghu.webSearch = false;
  }
];
```

本 示例 `linghud` 與 Qt 面板 導入（`qtApp` 既定 有効、Plasma 6 小部品 含）、既定 有効 之 Sunshine、本地助手、ComfyUI 明示的 無効化。藍牙鍵盤 服務 `btKeyboard` 與 login 自起動 `autostart` 必要 応 有効化 可能。詳細 [模組選項](nixos/system/linghud.nix) 参照。

従来 方式 以 再構築 與 系統 切替 後、服務 起動 有無、機器状態 読取 可否、不足 依存 確認：

```sh
systemctl status linghud
llctl state.get
llctl deps.get
```

## 部品與文書

Qt 面板、Plasma 小部品、DSH 拡張 同一 `linghud` 共用。root 権限 以 運行、`liblinghu` 経由 硬体 接続。前端 本機 socket `/run/linghud.sock` 経由 通信。

| 用途 | 部品與源 |
| --- | --- |
| 机上制御 | [linghu-qt](qt-app/) 性能管理、iGPU 調整、Wi-Fi 熱点、鍵盤模式、仮想屏幕 管理；[linghu-plasmoid](plasma-plugin/) Plasma 面板 上 主机状態 表示、模式 切替 |
| 服務與硬体 | [linghud](linghud/) 後台服務 與 `llctl` 指令行 client 提供；[liblinghu](liblinghu/) C interface 提供 |
| 藍牙鍵盤 | [bt-keyboard](bt-keyboard/) 口袋玲瓏 藍牙鍵盤 周辺機器 使用 可能 |
| 助手與統合 | [assistant](assistant/)「玲狐嬢」之 角色·技能·模型設定 提供；[dsh-plugin](dsh-plugin/) DeepSeek Harness `linghud` 呼出 可能 |
| 本地模型 | [linghu-qt](qt-app/)「本地模型」頁：schema 駆動 模型配置（Qwen4-35B-A3B 等）、HF/ModelScope download 源、asset 一覧＋download 門控、黑名単；適用時 組合引数 生成＋`llama-server` 再起動（非 router）。catalog：`assistant/models-catalog.json` |
| 梱包與素材 | [packaging](packaging/) AppImage·tarball·`linghu-suite` 構築；[assets](assets/) 図標 與 機器線画 収録 |

[導入指南](docs/install.pcn.md) · [部品構造](docs/architecture.pcn.md) · [linghud 通信規約](docs/linghud-protocol.pcn.md) · [liblinghu C ABI](docs/liblinghu-api.pcn.md) · [界面設計規範](docs/design/visual-language.md)

## 適用範囲

唯 口袋玲瓏 硬体、NixOS 與 KDE Wayland 組合 上 実機検証済。他 環境 及 Orca 読屏 体験 未検証。

本 倉庫 提供 物 部品 與 NixOS 模組、完整 主机設定 非。整機 NixOS 設定、逆工程分析 與 採集記録、検収記録 私有 倉庫 内 保留。

## 許諾與素材

[MIT + No Capture License（MITNC-1.1）](LICENSE) 源可視許諾（Source-Available）、**OSI 認証 開源許諾 非**。

自有 設計素材 本 倉庫 許諾 下 発布。截図 内 玲瓏 OEM 壁紙、KDE BreezeBlack 主題 等 第三者素材 原権利者 帰属、詳細 [資産声明](ASSETS.md) 参照。
