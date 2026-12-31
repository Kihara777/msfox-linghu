# インストールガイド

[中文](install.md) | [English](install.en.md) | 日本語 | [偽中国語](install.pcn.md)

## NixOS（宣言的）

1. 本リポジトリを flake input として追加する（または `path:/path/to/msfox-linghu`）
2. システム設定にモジュールを読み込み、任意コンポーネントを有効にする：

```nix
nixpkgs.lib.nixosSystem {
  system = "x86_64-linux";
  specialArgs = { hostUser = "alice"; };  # ローカルログイン名（モジュール引数、NixOS オプションではない）
  modules = [
    inputs.linghu.nixosModules.linghu
    ({ config, ... }: {
      services.linghu = {
        enable = true;     # linghud サービス + linglong グループ + <user> をグループに追加
        # qtApp は Plasma 6 ウィジェットを同梱（独立した plasmoid スイッチはない）
        qtApp = true;      # linghu-qt コントロールパネル（トレイアイコン + .desktop 付き）
        autostart = false; # ログイン後に linghu-qt をトレイへ自動起動
        btKeyboard = false; # Bluetooth キーボード（BLE HOGP 周辺機器）サービス linghu-btkbd（Fn+F3 で制御；bluetoothd が必要）
        webSearch = true;  # ローカル SearXNG（127.0.0.1:8888、JSON）を同梱し「玲狐お嬢様」の web_search/web_fetch に提供；false で宣言的に無効化
        webSearchPort = 8888; # SearXNG のローカルポート（127.0.0.1 のみ）
        assistantArgs = []; # 任意：宣言的な llama-server 既定引数（実行時引数が無い場合のみ有効。「ローカルモデル」ページの適用は実行時引数を書き、優先される。rebuild 不要）
      };
      # 玲狐お嬢様（ローカルアシスタント）は既定で DeepSeek-R1-Distill-Qwen-1.5B Q4_K_M を含む（ビルド時にモデル + modelPresets をダウンロード）；
      # モデルを追加する場合：services.linghu.assistantModels.<id> = { fileName; url; hash; parameters?; }、詳細は docs/linghu-assistant.md。
      # デバイス依存：ryzen_smu モジュール + ryzenadj（玲瓏の hosts/linglong.nix に既に含まれる）
      boot.extraModulePackages = [ config.boot.kernelPackages.ryzen-smu ];
      boot.kernelModules = [ "ryzen_smu" ];
    })
  ];
}
```

3. `nixos-rebuild switch` を実行し、その後 `systemctl status linghud`；`llctl state.get` で検証します。

コンポーネントのソースパス：`liblinghu/`（C ライブラリ）、`linghud/`（サービス）、`plasma-plugin/`、`qt-app/`、`dsh-plugin/`；
いずれもルート flake の `packages.x86_64-linux.*` から個別にビルドできます：`liblinghu`, `linghud`, `linghu-qt`,
`linghu-plasmoid`, `linghu-suite`, `linghu-tarball`。

## その他のシステム（NixOS 以外）

**AppImage（推奨、フロントエンド）**：`nix build github:Kihara777/msfox-linghu#linghu-qt-appimage`
→ `linghu-qt-0.2.0-x86_64.AppImage`（自己完結：Qt プラグイン、フォント、glibc、liblinghu.so をすべて同梱し、/nix/store に依存しない）。
NixOS / FUSE が制限された環境では `APPIMAGE_EXTRACT_AND_RUN=1 ./linghu-qt-0.2.0-x86_64.AppImage` を使用します。
**注意：これは linghu-qt フロントエンドです**：データを得るには `linghud` サービス（root）が動作している必要があります。NixOS ユーザーは `services.linghu.enable` を、
その他のシステムでは `linghud/README.md` に従って自分でビルド・実行してください。

**持ち運び可能なディレクトリ**：`nix build <プロジェクトルート>#linghu-suite` でディレクトリが得られます（`bin/llctl`, `bin/linghu-qt`, `libexec/linghud`,
`lib/liblinghu.so`, `include/linghu.h`, `share/linglong/docs…`）。ただし /nix/store（Qt、glibc など）に依存するため、
NixOS または Nix store を備えた環境でのみ動作します。

systemd ユニットの例：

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

依存関係の一覧は `llctl deps.get` / `liblinghu` の `ll_dependencies()` を参照（依存が欠けている場合は明確にエラーを出し、黙って通過しません）。

**ウェブ検索（任意、SearXNG が必要）**：`web_search` / `web_fetch` はローカルまたは到達可能な SearXNG インスタンス（JSON API）が必要です。NixOS では `services.linghu.webSearch` で同梱されます。非 NixOS では自前で用意してください（例：上流の Docker イメージ）：

```sh
docker run -d --name searxng -p 127.0.0.1:8888:8080 \
  -v searxng:/etc/searxng searxng/searxng
```

SearXNG の `settings.yml` で `search.formats` に `json` を含め（例：`formats: [html, json]`）、`curl 'http://127.0.0.1:8888/search?q=test&format=json'` が JSON を返すことを確認してください。次に linghu-qt に場所を教えます：環境変数 `LINGHU_WEB_SEARCH_URL=http://127.0.0.1:8888` を設定するか、`/etc/linghu/web-search.json` に `{"enabled":true,"url":"http://127.0.0.1:8888"}` を書きます。SearXNG がない場合、ウェブ検索ツールは提供されません（他の機能は影響を受けません）。
