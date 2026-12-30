<p align="center">
  <img src="assets/logo/linghu-mark-app-256.png" width="128" alt="玲狐 Linghu">
</p>

<h1 align="center">玲狐 Linghu</h1>

<p align="center"><a href="README.md">中文</a> | <a href="README.en.md">English</a> | 日本語 | <a href="README.pcn.md">偽中国語</a></p>

<p align="center">
  <strong>ポケット玲瓏の Linux コントロールパネル</strong>
</p>

<p align="center">
  <a href="https://github.com/Kihara777/msfox-linghu/releases/tag/v0.2.0"><img src="https://img.shields.io/badge/release-v0.2.0-7C40F2?style=flat-square" alt="リリース v0.2.0"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MITNC--1.1-6354B8?style=flat-square" alt="ライセンス MITNC-1.1、ソース公開"></a>
  <br>
  <img src="https://img.shields.io/badge/platform-NixOS%20%2F%20Linux-3979AC?style=flat-square" alt="対象プラットフォーム NixOS / Linux">
  <img src="https://img.shields.io/badge/desktop-Qt%206%20%C2%B7%20KDE%20Plasma%206-087EAA?style=flat-square" alt="デスクトップコンポーネント Qt 6 · KDE Plasma 6">
</p>

玲狐は **ポケット玲瓏（Linglong Host、AMD Ryzen 7 8840U 折りたたみキーボードホスト）** 向けに Qt コントロールパネルと KDE Plasma 6 ウィジェットを提供します。消費電力・温度・ファン回転数を確認でき、システム・スマート・エキスパートモードを切り替え、性能プロファイルごとに iGPU を個別に設定できます。

これはコミュニティプロジェクトであり、玲瓏（Linglong）の公式製品ではありません。

- **NixOS に初めてインストールする場合** → [flake モジュールでサービスとデスクトップコンポーネントをインストール](#nixos-インストール)
- **`linghud` が既に動作している場合** → [Qt フロントエンド AppImage をダウンロード（v0.2.0、x86_64）](https://github.com/Kihara777/msfox-linghu/releases/download/v0.2.0/linghu-qt-0.2.0-x86_64.AppImage)

> [!IMPORTANT]
> [v0.2.0 リリースページ](https://github.com/Kihara777/msfox-linghu/releases/tag/v0.2.0) は Qt フロントエンドのみを提供し、バックエンドサービスは含みません。
> **`linghud` が動作していなければ、パネルにはハードウェアのデータが表示されません。** 他の Linux ディストリビューションでは、先に[バックエンドサービスを設定](docs/install.ja.md)してください。

![玲狐のホーム画面：サービス接続済み。システム状態カードに CPU と GPU の温度、消費電力、ファン回転数、パフォーマンスモード、電源状態を表示。右側にポケット玲瓏のデバイス線画、下部に 7 つの機能入口がある。](docs/screenshots/qt-breezeblack/design-p0-home.png)

<p align="center">
  <sub>実機スクリーンショットは <strong>NixKits の BreezeBlack テーマ</strong>で撮影（KDE Plasma 6、<code>breeze-black</code> 配色とスタイル）。</sub>
</p>

<p align="center">
  <a href="docs/screenshots/qt-breezeblack/design-p2-gpu.png">iGPU チューニング</a>
  ·
  <a href="docs/screenshots/qt-breezeblack/design-p6-chat.png">ローカルアシスタント「玲狐お嬢様」</a>
</p>

## NixOS インストール

既存の `flake.nix` のトップレベルに入力を追加します：

```nix
inputs.linghu.url = "github:Kihara777/msfox-linghu";
```

`outputs` の引数で `linghu` を受け取り、以下の設定を対象ホストの `nixpkgs.lib.nixosSystem` に組み込みます。`alice` をローカルのログイン名に置き換え、既存のモジュールと引数はそのまま残してください。

```nix
specialArgs.hostUser = "alice";
modules = [
  # 既存のホストモジュールを残す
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

この例では `linghud` と Qt パネル（`qtApp` は既定で有効、Plasma 6 ウィジェットを含む）をインストールし、既定で有効な Sunshine・ローカルアシスタント・ComfyUI を明示的に無効にします。Bluetooth キーボードサービス `btKeyboard` とログイン時自動起動 `autostart` は必要に応じて有効にできます。詳細は[モジュールオプション](nixos/system/linghud.nix)を参照してください。

いつもの方法でシステムを再構築して切り替えたあと、サービスが動作しているか、デバイス状態を読めるか、不足している依存関係がないかを確認します：

```sh
systemctl status linghud
llctl state.get
llctl deps.get
```

## コンポーネントとドキュメント

Qt パネル、Plasma ウィジェット、DSH プラグインは同じ `linghud` を共有します。これは root 権限で動作し、`liblinghu` を通じてハードウェアにアクセスします。フロントエンドはローカルソケット `/run/linghud.sock` で通信します。

| 用途 | コンポーネントとソース |
| --- | --- |
| デスクトップ制御 | [linghu-qt](qt-app/) が性能、iGPU、Wi-Fi ホットスポット、キーボードモード、仮想ディスプレイを管理；[linghu-plasmoid](plasma-plugin/) が Plasma パネルにホスト状態を表示し、モードを切り替え |
| サービスとハードウェア | [linghud](linghud/) がバックエンドサービスと `llctl` コマンドラインクライアントを提供；[liblinghu](liblinghu/) が C インターフェースを提供 |
| Bluetooth キーボード | [bt-keyboard](bt-keyboard/) でポケット玲瓏を Bluetooth キーボード周辺機器として使える |
| アシスタントと連携 | [assistant](assistant/) が「玲狐お嬢様」のキャラクター、スキル、モデル設定を提供；[dsh-plugin](dsh-plugin/) で DeepSeek Harness から `linghud` を呼び出せる |
| ローカルモデル | [linghu-qt](qt-app/) の「ローカルモデル」ページ：schema 駆動のモデル設定（Qwen4-35B-A3B など）、HF/ModelScope のダウンロード元、アセット一覧とダウンロード制御、ブラックリスト。適用時は選択した引数で `llama-server` を再起動（router なし）。カタログは `assistant/models-catalog.json` |
| パッケージングと素材 | [packaging](packaging/) が AppImage、tarball、`linghu-suite` をビルド；[assets](assets/) にアイコンとデバイス線画を収録 |

[インストールガイド](docs/install.ja.md) · [コンポーネント構成](docs/architecture.ja.md) · [linghud 通信プロトコル](docs/linghud-protocol.ja.md) · [liblinghu C ABI](docs/liblinghu-api.ja.md) · [UI デザイン仕様](docs/design/visual-language.md)

## 適用範囲

ポケット玲瓏のハードウェア、NixOS、KDE Wayland の組み合わせでのみ実機検証を行っています。その他の環境および Orca スクリーンリーダーの体験は未検証です。

このリポジトリが提供するのはコンポーネントと NixOS モジュールであり、完全なホスト設定ではありません。ホスト全体の NixOS 設定、リバースエンジニアリングと収集記録、受け入れ記録はプライベートリポジトリに保管しています。

## ライセンスと素材

[MIT + No Capture License（MITNC-1.1）](LICENSE) はソース公開ライセンス（Source-Available）であり、**OSI 認定のオープンソースライセンスではありません**。

自前のデザイン素材は本リポジトリのライセンスに従って公開しています。スクリーンショット内の玲瓏 OEM 壁紙、KDE BreezeBlack テーマなどの第三者素材は元の権利者に帰属します。詳細は[アセット声明](ASSETS.md)を参照してください。
