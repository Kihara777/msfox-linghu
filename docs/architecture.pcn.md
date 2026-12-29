# 構造（部品区分）

[中文](architecture.md) | [English](architecture.en.md) | [日本語](architecture.ja.md) | 偽中国語

2026-12-27 狐莉 決定：

```
  ┌─────────── 前端（只 client 立場、硬体 不触）────────────┐
  │  DSH 拡張      Plasma 拡張       Qt app (linghu-qt)     │
  └────────────────────┬────────────────────────────────────┘
                      │  AF_UNIX socket + JSON lines
                /run/linghud.sock（root:linglong 0660）
                      │
  ┌────────────────────▼────────────────────────────────────┐
  │  linghud（共有服務）                                    │
  │  · 唯一 特権 工程（root）                               │
  │  · 唯一 状態 保持者：mode/style/profiles/校准           │
  │  · 5s 毎 再適用（DE 上書 防止）/ dry-run                │
  └────────────────────┬────────────────────────────────────┘
                      │  liblinghu.so 接続
  ┌────────────────────▼────────────────────────────────────┐
  │  liblinghu.so（下層 庫）                                │
  │  · EC /dev/port、ryzenadj、hwmon、powercap、hid ……      │
  │  · 依存 自己申告 ll_dependencies / ll_feature_available │
  └─────────────────────────────────────────────────────────┘
```

## 目録

| 路径 | 内容 |
|---|---|
| `liblinghu/` | C 庫（gnu11、MITNC）：`include/linghu.h`、`src/*`、`tests/smoke.c`、`default.nix`、`README.md` |
| `linghud/` | 共有服務：`linghud.c`、`llctl.c`、`default.nix`、`README.md` |
| `dsh-plugin/` | DSH Host-only 拡張包（`linglong` 道具、依存 検証後 linghud 呼出） |
| `qt-app/` | Qt Widgets 前端（`main.cpp`、`default.nix`） |
| `nixos/` | 只 `system/linghud.nix` 含（nixosModules.linghu / services.linghu）；整機 host 設定 公開 倉庫 内 無 |
| `flake.nix` | 公開 flake：`nixosModules.linghu` + `packages.{liblinghu,linghud,linghu-qt,linghu-plasmoid,bt-keyboard,linghu-qt-appimage,linghu-suite,linghu-tarball}` |

## 依存検証契約（消費側 必須 遵守）

各 消費者（Qt app、Plasma 拡張、DSH 拡張包、公共服務）起動/実行 前 必須：

1. `ll_dependencies()`（或 linghud 之 `deps.get` 経由）呼出、逐項 検査 與 欠落 報告；
2. `ll_feature_available("sensors"|"tdp"|"ec"|"fan"|"led"|"touchpad"|"all")` 以 自己 必要 機能 判定；
3. 依存 欠 → 明確 誤謬 報告 / 縮退 / 起動 拒否、**静黙通過 不許**。

DSH 拡張 実装済（method → feature 対応；欠 場合 `{"ok":false,"error":"missing dependencies",...}` 返却）。

## NixOS 宣言的 有効化（任意部品）

`nixos/system/linghud.nix` 提供 `services.linghu.{enable,plasmoid,qtApp}`（既定 全部 有効）；
`linghud` + `plasmoid`（+ `plasma5support`）+ `linghu-qt` 導入、`linglong` 組 作成、`<user>` 組 加入。
