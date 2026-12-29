# Architecture (Component Division)

[中文](architecture.md) | English | [日本語](architecture.ja.md) | [偽中国語](architecture.pcn.md)

Decided by 狐莉 (Huli) on 2026-12-27:

```
  ┌──────────── Frontends (clients only, no hardware access) ────────────┐
  │  DSH plugin      Plasma widget       Qt app (linghu-qt)              │
  └───────────────────┬──────────────────────────────────────────────────┘
                      │  AF_UNIX socket + JSON lines
                /run/linghud.sock (root:linglong 0660)
                      │
  ┌───────────────────▼──────────────────────────────────────────────────┐
  │  linghud (shared service)                                            │
  │  · The only privileged process (root)                                │
  │  · The only state holder: mode/style/profiles/calibration            │
  │  · Re-applies every 5s (against DE overrides) / dry-run              │
  └───────────────────┬──────────────────────────────────────────────────┘
                      │  links liblinghu.so
  ┌───────────────────▼──────────────────────────────────────────────────┐
  │  liblinghu.so (low-level library)                                    │
  │  · EC /dev/port, ryzenadj, hwmon, powercap, hid ...                  │
  │  · Dependency self-report: ll_dependencies / ll_feature_available    │
  └──────────────────────────────────────────────────────────────────────┘
```

## Layout

| Path | Contents |
|---|---|
| `liblinghu/` | C library (gnu11, MITNC): `include/linghu.h`, `src/*`, `tests/smoke.c`, `default.nix`, `README.md` |
| `linghud/` | Shared service: `linghud.c`, `llctl.c`, `default.nix`, `README.md` |
| `dsh-plugin/` | DSH Host-only plugin package (the `linglong` tool; validates dependencies before calling linghud) |
| `qt-app/` | Qt Widgets frontend (`main.cpp`, `default.nix`) |
| `nixos/` | Only `system/linghud.nix` (nixosModules.linghu / services.linghu); the full host configuration is not in the public repository |
| `flake.nix` | Public flake: `nixosModules.linghu` + `packages.{liblinghu,linghud,linghu-qt,linghu-plasmoid,bt-keyboard,linghu-qt-appimage,linghu-suite,linghu-tarball}` |

## Dependency Validation Contract (mandatory for consumers)

Before starting or executing, every consumer (Qt app, Plasma widget, DSH plugin package, shared service) must:

1. Call `ll_dependencies()` (or `deps.get` via linghud) to check each item and report what is missing;
2. Use `ll_feature_available("sensors"|"tdp"|"ec"|"fan"|"led"|"touchpad"|"all")` to determine the features it needs;
3. Missing dependencies → explicit error / degrade / refuse to start; **must never pass silently**.

The DSH plugin implements this (method → feature mapping; if missing, it returns `{"ok":false,"error":"missing dependencies",...}`).

## NixOS Declarative Switches (Optional Components)

`nixos/system/linghud.nix` provides `services.linghu.{enable,plasmoid,qtApp}` (all enabled by default);
it installs `linghud` + `plasmoid` (+ `plasma5support`) + `linghu-qt`, creates the `linglong` group, and adds `<user>` to the group.
