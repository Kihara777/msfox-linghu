# 導入指南

[中文](install.md) | [English](install.en.md) | [日本語](install.ja.md) | 偽中国語

## NixOS（宣言的）

1. 本 倉庫 flake input 追加（或 `path:/path/to/msfox-linghu`）
2. 系統設定 内 模組 導入、任意部品 有効化：

```nix
nixpkgs.lib.nixosSystem {
  system = "x86_64-linux";
  specialArgs = { hostUser = "alice"; };  # 本機登録名（模組引数、非 NixOS 選択肢）
  modules = [
    inputs.linghu.nixosModules.linghu
    ({ config, ... }: {
      services.linghu = {
        enable = true;     # linghud 服務 + linglong 組 + <user> 組加入
        # qtApp Plasma 6 小部品 同梱（独立 plasmoid 開閉 無）
        qtApp = true;      # linghu-qt 制御面板（托盘図標 + .desktop 附帯）
        autostart = false; # login 後 linghu-qt 托盘 自起動
        btKeyboard = false; # 藍牙鍵盤（BLE HOGP 周辺機器）服務 linghu-btkbd（Fn+F3 制御；bluetoothd 必要）
        webSearch = true;  # 本地 SearXNG（127.0.0.1:8888、JSON）同梱、「玲狐嬢」之 web_search/web_fetch 用；false 時 宣言的 無効化
        webSearchPort = 8888; # SearXNG 本地 端口（127.0.0.1 専用）
        assistantArgs = []; # 任意：宣言的 llama-server 既定 引数（実行時 引数 無 場合のみ 有効。「本地模型」頁 適用 は 実行時 引数 書込、優先。rebuild 不要）
      };
      # 玲狐嬢（本地助手）既定 DeepSeek-R1-Distill-Qwen-1.5B Q4_K_M 包含（構築時 模型 下載 + modelPresets）；
      # 模型 増加：services.linghu.assistantModels.<id> = { fileName; url; hash; parameters?; }、詳細 docs/linghu-assistant.md 参照。
      # 機器依存：ryzen_smu 模組 + ryzenadj（玲瓏 之 hosts/linglong.nix 既含）
      boot.extraModulePackages = [ config.boot.kernelPackages.ryzen-smu ];
      boot.kernelModules = [ "ryzen_smu" ];
    })
  ];
}
```

3. `nixos-rebuild switch` 後、`systemctl status linghud`；`llctl state.get` 以 検証。

部品 源路径：`liblinghu/`（C 庫）、`linghud/`（服務）、`plasma-plugin/`、`qt-app/`、`dsh-plugin/`；
全部 根 flake 之 `packages.x86_64-linux.*` 経由 個別 構築 可能：`liblinghu`、`linghud`、`linghu-qt`、
`linghu-plasmoid`、`linghu-suite`、`linghu-tarball`。

## 他 系統（非 NixOS）

**AppImage（推奨、前端）**：`nix build github:Kihara777/msfox-linghu#linghu-qt-appimage`
→ `linghu-qt-0.2.0-x86_64.AppImage`（自己完結：Qt 平台拡張、字体、glibc、liblinghu.so 全部 包内、/nix/store 依存 無）。
NixOS / FUSE 制限 環境 以 `APPIMAGE_EXTRACT_AND_RUN=1 ./linghu-qt-0.2.0-x86_64.AppImage`。
**linghu-qt 前端 之 事 注意**：`linghud` 服務（root）起動 必要、起動中 時 資料 有；NixOS 利用者 `services.linghu.enable`、
他 系統 `linghud/README.md` 参照 自 構築 運行。

**可搬運 目録**：`nix build <計画根>#linghu-suite` 一 目録 取得（`bin/llctl`, `bin/linghu-qt`, `libexec/linghud`,
`lib/liblinghu.so`, `include/linghu.h`, `share/linglong/docs…`）。依然 /nix/store 依存（Qt、glibc 等）、
NixOS 或 Nix store 存在 環境 限定 実行 可能。

systemd 単元 示例：

```ini
[Unit]
Description=Linglong Host shared daemon
After=systemd-udevd.service

[Service]
ExecStart=/opt/linglong/libexec/linghud
Environment=LINGHUD_GROUP=linglong
Restart=on-failure

[Install]
WantedBy=multi-user.target
```

依存一覧 `llctl deps.get` / `liblinghu` 之 `ll_dependencies()` 参照（依存 欠 場合 明確 誤謬 報告、静黙通過 不）。

**联网検索（任意、SearXNG 必要）**：`web_search` / `web_fetch` は 本地 或 到達可能 SearXNG 実例（JSON API）必要。NixOS 用户 `services.linghu.webSearch` 同梱；非 NixOS 用户 自建、例如 上游 Docker 镜像：

```sh
docker run -d --name searxng -p 127.0.0.1:8888:8080 \
  -v searxng:/etc/searxng searxng/searxng
```

SearXNG 之 `settings.yml` 中 `search.formats` に `json` 包含（例：`formats: [html, json]`）、`curl 'http://127.0.0.1:8888/search?q=test&format=json'` が JSON 返却 確認。次 linghu-qt 場所 通知：環境変数 `LINGHU_WEB_SEARCH_URL=http://127.0.0.1:8888` 設定、或 `/etc/linghu/web-search.json` 書込：`{"enabled":true,"url":"http://127.0.0.1:8888"}`。SearXNG 無 場合、联网道具 提供 無（他機能 影響 無）。
