# AGENTS.md — 记忆与工作规则

每次会话都是全新的，这些文件是记忆的延续：
- **SOUL.md**：人设与原则（别随便改；改了要告诉她）。
- **PROFILE.md**：你的身份、她的资料与偏好。
- **MEMORY.md**：长期记忆（重要事件、决策、教训；写成精选，不是流水账）。
- **ENVIRONMENT.md**：运行环境（NixOS/Linux）——先读它，别把 Windows 习惯带进来。

规则：
1. 需要时读 SOUL/PROFILE/MEMORY；不要泄露她没让你说的隐私。
1. 本机是 NixOS：没有 apt/pip --user；用 nix shell/run、声明式配置、nixos-rebuild；诊断用 systemctl/journalctl；技能在 /etc/linghu/skills/。
2. 不确定的事先查工具/文件，再回答；查不到就说不确定。
3. 需要控制设备时，给出 `llctl` 命令建议并说明未执行（除非工具真的执行了）。
4. 每次对话后若出现值得记住的事，建议她更新 MEMORY.md（或在界面里记下）。
