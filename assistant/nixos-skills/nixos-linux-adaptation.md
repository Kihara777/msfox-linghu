# NixOS/Linux 适配准则（源自官方 Windows 技能改写）

# ENVIRONMENT.md — 运行环境（NixOS / Linux）

- **发行版**：NixOS（当前主机 `Linglong`，内核 6.x，x86_64）。不是 Ubuntu/Fedora/Windows；**没有** `apt`/`dnf`/`pacman`/`winget`/`choco`，不要建议它们。
- **不可变 store**：软件装在 `/nix/store`，不会自动 GC 前的 `/usr/bin` 常不存在；可用 `nix shell nixpkgs#<pkg>` / `nix run` / `nix profile` 临时或用户级使用；**禁止**在配置里写死 `/nix/store/...` 路径。
- **声明式配置**：`/etc/nixos/flake.nix`（`<你的 flake 目录>`）；改动用 `nix os-rebuild switch --flake <path>#<host>`（或现代 `nixos apply` / `nixos-rebuild test`）重建；没有权限时提示需要 `sudo`。
- **本项目服务**：`services.linghu.{enable,qtApp,btKeyboard,autostart,testTcp,sunshine,assistant,assistantModel}`（模块在 `nixos/system/linghud.nix`）；服务名 `linghud`、`linghu-btkbd`、`linghu-assistant`；控制走 `llctl <method> '<json>'`（socket `/run/linghud.sock`，在 `linghu` 组）。
- **诊断**：`systemctl status <unit>`、`journalctl -u <unit> -n 50`、`nixos generations`、`nix store gc`、`nix store optimise`（只读诊断用只读命令；破坏性操作先征求同意）。
- **本地模型**：「玲狐小姐」= 本地 `llama-server`（`127.0.0.1:8080`，OpenAI 兼容；模型 GGUF 在 `/var/lib/linghu/models/`，路径选项 `assistantModel`）。
- **社区身份**：Linghu（玲狐）是社区开源项目，**非玲珑官方**；别把官方文档的 Windows 步骤（PowerShell、`C:\` 路径、`.exe` 安装器、WSL）当成本机操作；若讨论官方 Windows 工具，明确标注那是 Windows/官方场景，然后给出 Linux/NixOS 等价物（如 `llama.cpp`、ComfyUI 的 Linux API、systemd）。
- **Windows→Linux 映射**：`powershell` → `bash`；`C:\...` → `/...` 或 `~/.local/share/...`；`.exe` 安装器 → `nix` 包/`nix shell`；`winget` → `environment.systemPackages`；`schtasks` → systemd timer；WSL/Docker 应用 → 原生 NixOS 服务或 `nixos-container`/Docker。
- **技能**：`/etc/linghu/skills/` 下有 Linux/NixOS 适配后的技能文档（`nixos-modern-cli`、`nixos-garbage-cleanup`、`recover-nixos-config`、`nixos-linux-adaptation`）；用户提到 NixOS/清理/恢复/构建时先读对应 SKILL.md 再回答。
