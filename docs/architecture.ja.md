# 構成（コンポーネント分割）

[中文](architecture.md) | [English](architecture.en.md) | 日本語 | [偽中国語](architecture.pcn.md)

2026-12-27 狐莉が決定：

```
  ┌────────── フロントエンド（クライアント専用・HW 非依存） ───────────┐
  │  DSH プラグイン      Plasma プラグイン       Qt アプリ (linghu-qt) │
  └───────────────────┬────────────────────────────────────────────────┘
                      │  AF_UNIX socket + JSON lines
                /run/linghud.sock（root:linglong 0660）
                      │
  ┌───────────────────▼────────────────────────────────────────────────┐
  │  linghud（共有サービス）                                           │
  │  · 唯一の特権プロセス（root）                                      │
  │  · 唯一の状態保持者：mode/style/profiles/キャリブレーション        │
  │  · 5 秒ごとに再適用（DE による上書き防止）/ dry-run                │
  └───────────────────┬────────────────────────────────────────────────┘
                      │  liblinghu.so をリンク
  ┌───────────────────▼────────────────────────────────────────────────┐
  │  liblinghu.so（低レベルライブラリ）                                │
  │  · EC /dev/port、ryzenadj、hwmon、powercap、hid ……                 │
  │  · 依存関係の自己記述 ll_dependencies / ll_feature_available       │
  └────────────────────────────────────────────────────────────────────┘
```

## ディレクトリ

| パス | 内容 |
|---|---|
| `liblinghu/` | C ライブラリ（gnu11、MITNC）：`include/linghu.h`、`src/*`、`tests/smoke.c`、`default.nix`、`README.md` |
| `linghud/` | 共有サービス：`linghud.c`、`llctl.c`、`default.nix`、`README.md` |
| `dsh-plugin/` | DSH Host-only プラグインパッケージ（`linglong` ツール、依存関係を検証してから linghud を呼び出す） |
| `qt-app/` | Qt Widgets フロントエンド（`main.cpp`、`default.nix`） |
| `nixos/` | `system/linghud.nix` のみ（nixosModules.linghu / services.linghu）；ホスト全体の設定は公開リポジトリにない |
| `flake.nix` | 公開 flake：`nixosModules.linghu` + `packages.{liblinghu,linghud,linghu-qt,linghu-plasmoid,bt-keyboard,linghu-qt-appimage,linghu-suite,linghu-tarball}` |

## 依存関係検証の契約（利用側が必ず守る）

各利用側（Qt アプリ、Plasma プラグイン、DSH プラグインパッケージ、共有サービス）は起動・実行の前に必ず：

1. `ll_dependencies()`（または linghud の `deps.get` 経由）を呼び、項目ごとに確認して不足を報告する；
2. `ll_feature_available("sensors"|"tdp"|"ec"|"fan"|"led"|"touchpad"|"all")` で自分が必要とする機能を判定する；
3. 依存が欠けている → 明確にエラー / 縮退動作 / 起動拒否、**黙って通過してはならない**。

DSH プラグインは実装済み（method → feature のマッピングに従う；欠けていれば `{"ok":false,"error":"missing dependencies",...}` を返す）。

## NixOS の宣言的スイッチ（任意コンポーネント）

`nixos/system/linghud.nix` が `services.linghu.{enable,plasmoid,qtApp}` を提供（既定ですべて有効）；
`linghud` + `plasmoid`（+ `plasma5support`）+ `linghu-qt` をインストールし、`linglong` グループを作成して `<user>` をグループに追加する。
