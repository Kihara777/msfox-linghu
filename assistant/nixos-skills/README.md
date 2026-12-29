# nixos-skills — 仅通过 Nix 打包的 NixOS 技能（默认不提供/不激活）

这些技能只对 **NixOS** 系统有意义（`nixos-modern-cli`、`nixos-garbage-cleanup`、
`recover-nixos-config`），来源为 NixKits 仓 `skills/nixos-*`（单一来源在 NixKits，需同步）。
另外 `nixos-linux-adaptation.md` 说明 NixOS 检测规则与 Windows→Linux/NixOS 映射。

**不进 Qt 通用包、tarball、AppImage**：由 `services.linghu.nixosSkills.enable = true`（默认 false）
时经 `pkgs.callPackage ./nixos-skills {}` 安装到 `/etc/linghu/nixos-skills/`，
玲狐小姐检测到 `/etc/NIXOS` 存在（NixOS）时才会读取这些指引。
