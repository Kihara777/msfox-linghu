# 架构（组件划分）

中文 | [English](architecture.en.md) | [日本語](architecture.ja.md) | [偽中国語](architecture.pcn.md)

2026-12-27 狐莉定：

```
  ┌──────────── 前端（只当客户端，不碰硬件）────────────┐
  │  DSH 插件      Plasma 插件       Qt 应用 (linghu-qt) │
  └───────────────────┬──────────────────────────────────┘
                      │  AF_UNIX socket + JSON lines
                /run/linghud.sock（root:linglong 0660）
                      │
  ┌───────────────────▼──────────────────────────────────┐
  │  linghud（共用服务）                                │
  │  · 唯一特权进程（root）                              │
  │  · 唯一状态持有者：mode/style/profiles/校准            │
  │  · 每 5s 重施加（防 DE 覆盖）/ dry-run                │
  └───────────────────┬──────────────────────────────────┘
                      │  链接 liblinghu.so
  ┌───────────────────▼──────────────────────────────────┐
  │  liblinghu.so（底层库）                             │
  │  · EC /dev/port、ryzenadj、hwmon、powercap、hid ……    │
  │  · 依赖自述 ll_dependencies / ll_feature_available    │
  └──────────────────────────────────────────────────────┘
```

## 目录

| 路径 | 内容 |
|---|---|
| `liblinghu/` | C 库（gnu11，MITNC）：`include/linghu.h`、`src/*`、`tests/smoke.c`、`default.nix`、`README.md` |
| `linghud/` | 共用服务：`linghud.c`、`llctl.c`、`default.nix`、`README.md` |
| `dsh-plugin/` | DSH Host-only 插件包（`linglong` 工具，校验依赖后调 linghud） |
| `qt-app/` | Qt Widgets 前端（`main.cpp`、`default.nix`） |
| `nixos/` | 只含 `system/linghud.nix`（nixosModules.linghu / services.linghu）；整机 host 配置不在公开仓库 |
| `flake.nix` | 公开 flake：`nixosModules.linghu` + `packages.{liblinghu,linghud,linghu-qt,linghu-plasmoid,bt-keyboard,linghu-qt-appimage,linghu-suite,linghu-tarball}` |

## 依赖校验契约（消费方必须遵守）

每个消费者（Qt 应用、Plasma 插件、DSH 插件包、公共服务）启动/执行前必须：

1. 调 `ll_dependencies()`（或经 linghud 的 `deps.get`）逐项检查并报告缺失；
2. 用 `ll_feature_available("sensors"|"tdp"|"ec"|"fan"|"led"|"touchpad"|"all")` 判定自己需要的功能；
3. 缺依赖 → 明确报错 / 降级 / 拒绝启动，**不得静默通过**。

DSH 插件已实现（按 method → feature 映射；缺则返回 `{"ok":false,"error":"missing dependencies",...}`）。

## NixOS 声明式开关（可选组件）

`nixos/system/linghud.nix` 提供 `services.linghu.{enable,plasmoid,qtApp}`（默认全开）；
装上 `linghud` + `plasmoid`（+ `plasma5support`）+ `linghu-qt`，并建 `linglong` 组、把 `<user>` 加入组。
