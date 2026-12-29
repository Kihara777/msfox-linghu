# assistant/skills — 通用 Linux 技能

面向所有 Linux 用户的基础技能（不绑定 NixOS）：`comfyui-image-generation.md`、
`comfyui-image-editing.md`（由官方 NovaStarter 的 Windows 技能改写为 Linux API）。
`docx.md` / `pdf.md` / `pptx.md` / `xlsx.md` 是办公文档技能：按本机工具环境
（无预装 python/libreoffice/pandoc，用 `nix shell` 临时提供）自行编写，能力范围
参考 NovaPaw 1.13 内置同名技能（其文本为 Proprietary，未逐字复制）。

NixOS 专属技能（nixos-modern-cli / nixos-garbage-cleanup / recover-nixos-config /
nixos-linux-adaptation）在 `../nixos-skills/`，只经 Nix 包安装、默认不提供不激活；
见 `../nixos-skills/README.md`。
