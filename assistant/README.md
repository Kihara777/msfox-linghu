# 玲狐小姐 — 人设与记忆模板

结构参考 NovaPaw（ModelScope `shoujiekeji/Novastudio3.0` 的 NovaPaw1.13.zip，Apache-2.0）的
工作区模板 `SOUL.md / PROFILE.md / AGENTS.md / MEMORY.md`，内容为本项目原创改写（非官方文字）。
NixOS 模块把 `md_files/zh/*.md` 装到 `/etc/linghu/assistant/`；Qt 应用「玲狐小姐」页把它拼进
系统提示：先 SOUL.md（人设/原则），再 PROFILE.md（身份/用户），再 MEMORY.md（长期记忆）。


## Qt 端的工具与会话展示

Qt「玲狐小姐」页可调用工具：get_current_time、file_read、file_list、file_write（需确认）、shell_exec（需确认）、load_skill、device_state、memory_note、memory_search、goal_set、goal_update。goal_set / goal_update 维护当前目标（标题、子任务、完成数、完成标记），显示为助手页顶部的目标卡并随会话保存；file_write 的成功写入累计为「已编辑 N 个文件 +x −y」卡片（shell_exec 的改动无法统计，如实注明）；每轮对话记录步数、耗时、tokens 与 tok/s，会话底行显示轮/步/tok/s 汇总。这些元数据（reasoning / files / shellUnknown / stats / goal）保存在会话 JSON 中，重开会话时一并回放。
