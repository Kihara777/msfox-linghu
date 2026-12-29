# 玲狐小姐 — 人设与记忆模板

结构参考 NovaPaw（ModelScope `shoujiekeji/Novastudio3.0` 的 NovaPaw1.13.zip，Apache-2.0）的
工作区模板 `SOUL.md / PROFILE.md / AGENTS.md / MEMORY.md`，内容为本项目原创改写（非官方文字）。
NixOS 模块把 `md_files/zh/*.md` 装到 `/etc/linghu/assistant/`；Qt 应用「玲狐小姐」页把它拼进
系统提示：先 SOUL.md（人设/原则），再 PROFILE.md（身份/用户），再 MEMORY.md（长期记忆）。


## Qt 端的工具与会话展示

Qt「玲狐小姐」页可调用工具：get_current_time、file_read、file_list、file_write（需确认）、shell_exec（需确认）、load_skill、device_state、memory_note、memory_search、goal_set、goal_update、ask_user_question、web_search、web_fetch（后两个仅在联网搜索启用时出现）。goal_set / goal_update 维护当前目标（标题、子任务、完成数、完成标记），显示为助手页顶部的目标卡并随会话保存；file_write 的成功写入累计为「已编辑 N 个文件 +x −y」卡片（shell_exec 的改动无法统计，如实注明）；每轮对话记录步数、耗时、tokens 与 tok/s，会话底行显示轮/步/tok/s 汇总。这些元数据（reasoning / files / shellUnknown / stats / goal）保存在会话 JSON 中，重开会话时一并回放。


**狐萝卜**：玲狐小姐的**目标系统**（执行请求 / 目标 / 子任务与进度 / 轮与步统计）的称谓（2026-12-30 定名）；只指这套目标系统。

## 联网搜索（web_search / web_fetch）

NixOS 模块同捆 SearXNG：`services.linghu.webSearch = true`（默认；`false` 声明式禁用，服务不启动且工具不出现），`services.linghu.webSearchPort`（默认 8888，仅监听 127.0.0.1）。模块把状态写进 `/etc/linghu/web-search.json`（`{enabled, url}`），Qt 读取它决定是否把 web_search / web_fetch 加入工具表；非 NixOS 可用 `LINGHU_WEB_SEARCH_URL` 环境变量指向自建 SearXNG。SearXNG 需要 `search.formats` 包含 `json`。

## llama-server 参数的优先级

模式只有两种：**官方模型预设（router）**——`--models-preset`（+ `--models-dir ~/.local/share/linghu/models`，下载到模型目录的官方预设模型也在此模式里）；**Qwen4 自定义参数**——只带一组直启 argv（运行时 `assistant.apply` 或声明式 `assistantArgs`）。本地模型页的「应用并重启服务」切到 Qwen4；「玲珑官方模型预设」条目上的「应用」自动切回官方模型预设（router）并选用该模型（内部 assistant.reset）。

运行时 `assistant.apply` 写 `/var/lib/linghu/assistant/args` 并 `systemctl restart linghu-assistant`，**优先**于声明式默认；声明式默认由 NixOS `services.linghu.assistantArgs` 写 `/etc/linghu/assistant/args`，只在没有运行时参数时使用；都没有则退回 `--models-preset` router 模式。「本地模型」页每次应用即时生效，不需要 nixos-rebuild。`assistant.get` 的 `declared` / `declared_args` 反映声明式默认是否存在；清除运行时覆盖（恢复默认）可调用 linghud 的 `assistant.reset`（删 `/var/lib/linghu/assistant/args` 并重启），或在「本地模型」页的官方预设条目点「应用」；也可以手动删 `/var/lib/linghu/assistant/args` 后 `systemctl restart linghu-assistant`。router 模式带 `--models-dir ~/.local/share/linghu/models`，因此「官方预设」下载到该目录的模型会出现在「模型」下拉里。

## v5（2026-12-30）

- 会话管理：头部「会话｜标题 ›」按钮打开窗口内左滑面板（最近/已归档；点标题切换；重命名=titleMode manual；导出 `{kind:"linghu-session",version:1,title,titleMode,messages:[[提问,回答]]}`；导入校验 kind/version/≤1MiB 并新建 id；归档/恢复）。会话 JSON 新增 `titleMode`（manual 锁定，自动每轮完成更新一次）与 `archived`；旧会话无 titleMode 视作 manual。
- 统计：底行「窗口 used / n_ctx（/props）、累计（Σprompt+completion）、轮·步（每次模型推理算一步）、生成速度（Σtimings.predicted_n/Σpredicted_ms）、缓存命中率（Σusage.prompt_tokens_details.cached_tokens / Σprompt）」；缺数显示 —。输入框占位含 Shift+Enter 发送 · Enter 换行。
- 模型卡：`Qwen4-35B-A3B  UD-IQ1_S · 1M ›`（名称/量化/上下文，不显路径）；多模型弹菜单，单模型弹详情。
- 首页/Plasma：sensors 新增 `mem_total_bytes/mem_used_bytes/gtt_total_bytes/gtt_used_bytes`（/proc/meminfo 与 mem_info_gtt_used/total）；两条双色用量条。
- 首页与侧栏新增「实验特性」页：主机互联（NTP 服务、DP2UVC 采集盒、有线键盘，开发中）与 UEFI 固件（暗色模式、自定义 LOGO、UMA 大小，禁用「开发中」）。
- 测试：`--session-manager` 2.5s 后打开会话管理面板。

## v5.1 打磨（2026-12-30）

- 窄窗：<440 隐藏页标题/本地运行说明/本地模型入口；模型卡两行（名称省略 + 量化 · 上下文）；会话按钮标题中间省略；角色下拉保留；发送按钮 64；聊天页套 QScrollArea（可纵向滚动）；统计条按可用宽度折组，>2 行切紧凑数（k/M）。
- 会话稳健性：自动标题按完成轮幂等（lastTitleTurn），手动锁；列表轮数按最终回答推算；导入预览确认 + QSaveFile 原子写；导出前告知范围/风险（含压缩提示）；窄窗行「管理」收纳。
- 无障碍：按钮可访问名（统计/模型卡/会话/发送等），焦点链实测；四语 en/ja/pcn 键集 698 一致，pcn 零假名。
- 测试开关：`--session-manager`、`--stats-detail`、`--import-session PATH`、`--probe-min`、`--probe-focus`。
