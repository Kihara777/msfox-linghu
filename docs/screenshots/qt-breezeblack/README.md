# 玲狐 Qt 应用 / 桌面小组件 / Fn OSD 截图 — BreezeBlack 主题（2026-12-28）

设备（玲珑，KDE Plasma Wayland 200% 缩放）上用 `spectacle -a`（活动窗口）/ `spectacle -f`（全屏）截取；
启动 Qt 应用时带桌面环境变量（`KDE_FULL_SESSION=true KDE_SESSION_VERSION=6 XDG_CURRENT_DESKTOP=KDE QT_QPA_PLATFORMTHEME=kde`）加载 BreezeBlack。

| 文件 | 内容 |
|---|---|
| 01-performance.png | 性能管理页（上半）：仪表、TDP、性能模式 **系统 智能 专家**（选中项加粗+淡金底） |
| 01b-performance-smart-prefs.png | 性能管理页（下半，`--scroll-bottom`）：**智能模式偏好**（高性能/长续航/静音） |
| 02-expert.png | 专家设置 |
| 03-hotspot.png | Wi-Fi 热点 |
| 04-keyboard.png | 键盘（Fn 表） |
| 05-vdisplay.png | 虚拟显示器 + 指示灯 |
| 06-settings.png | 设置（关于 + 依赖列表） |
| 07-plasmoid.png | 桌面 Plasma 小组件（`org.kde.linghu.host`，裁剪自全屏） |
| osd-preview-f6.png / osd-result-f6.png | Fn+F6 OSD：先预览「切换为智能模式 · 性能档」→ 淡化后「智能模式 · 性能档」 |
| osd-preview-f7.png / osd-result-f7.png | Fn+F7 OSD：预览 → 结果「专家模式：已应用 STAPM 28 W · Fast 34 W · Slow 30 W · 风扇 自动」 |

更新（2026-12-28 10:12）：01 与 01b 已换成「低噪音」标签版本；01b 增加三档 profile 详情 + 校准结果（短测 15W/20W 阶梯）。

更新（2026-12-28 10:25）：06-settings.png 增加「系统信息」段；新增 06b-missing-deps-prompt.png（用假 linghud `LINGHU_RYZENADJ=/nonexistent` 非 root 触发「缺失依赖提示词」）。

更新（2026-12-28 10:52）：新增 osd-overview-f12.png — Fn+F12（MSC_SCAN 0x8C）触发的「Fn 快捷键总览」OSD。

更新（2026-12-28 11:14）：osd-big-grid.png（长按 Meta 大 OSD，4×3 网格，F6 高亮）、osd-custom-grid.png（Fn+F12 L1~L4 OSD，L1 高亮）、osd-custom-result.png（L1 触发结果）。
更新（2026-12-28 13:02）：06c-settings-about.png — 设置页关于区（无背景单字标 linghu-mark-256.png + 应用信息）。

更新（2026-12-28 14:53）：gate-missing.png — 启动闸门「未检测到玲狐服务」状态（GPT 设计师方案：居中透明底 logo 112px、18px 提示、金色安装服务按钮 184×42、查看安装说明；不显示主界面）。

更新（2026-12-28 19:07）：gpu-page.png — GPU 侧栏页（配置档下拉、当前生效/是否已保存自定义 GPU 配置、性能级别 自动/高性能/低功耗、GTT 共享显存、UMA 只读与 BIOS 指引、保存/应用并验证负载/清除、开机自动应用）。

更新（2026-12-28 19:33）：home-page.png — 新的默认首页（无侧栏；壁纸 + 系统主题遮罩、系统状态卡、Gemini Helium 画的口袋玲珑线条图、7 个功能入口 4+3 网格）；gpu-page-new.png — 「核显调校」页 + 四字标签侧栏（回到首页/性能管理/核显调校/无线热点/键盘模式/虚拟屏幕/玲狐小姐/关于设备）与汉堡按钮（折叠未截图）。

更新（2026-12-28 19:58）：home-page.png — 首页改为纯系统主题背景（不再用官方壁纸）；设备线条图换成 Gemini Helium 按六面实拍重画的版本（展开键盘 + 折叠小盒、4 电量灯、USB-A+2×USB-C 侧面、触控板、方向键、L1-L4）。

更新（2026-12-28 20:15）：home-page.png — Gemini Helium 按六面实拍返工的线稿（去掉折叠小盒；左半侧底面空白；侧右面接口自上而下 USB-C、USB-C、USB-A；键盘比例更扁长；触摸板、方向键、L1–L4 布局还原）。

更新（2026-12-28 20:31）：home-page.png — 第三版线稿（Gemini Helium）：触摸板独立矩形、键帽不压扁、右下 L1–L4/方向键/SHIFT 布局按实拍；接口 A 与两 C 间有间隔并加圆形运行指示灯。

更新（2026-12-28 20:49）：home-page.png — 第四版线稿（GPT 设计师 gpt-6.3-astra）：<defs>/<use> 键帽（圆角内框 + 简笔刻字）、上下转轴铰链、中缝键帽/空格断开。

更新（2026-12-28 21:06）：home-page.png — 设备线稿去掉键帽内圈（仅留外框+刻字），整体更精简。

更新（2026-12-28 21:2x，无新截图）：home-page.png 无需重截 —— 设备线稿按狐莉要求回退到 GPT 第 5 版，交 GPT 设计师（`gpt-6.3-astra`）返工「去掉全部键帽内圈、其余不变」；落盘结果与 21:06 小爪手动去内圈版字节相同（sha256 `751a1c3e…`），外观与设备部署均无变化。

更新（2026-12-28 21:40）：home-page.png — 按狐莉「去掉内圈后键面细节可以更完整、不要空键」，交 GPT 设计师（`gpt-6.3-astra`）做键面细节返工：补全 ESC/F1–F12、数字与字母、标点、Ctrl/Fn/Alt、Home/Enter 等刻字（`<path>` 绘制，不加回内圈）；已重新构建部署并重截。

更新（2026-12-28 22:1x）：新增 `sister-empty.png`（玲狐小姐会话页空状态：欢迎块 + 两个建议按钮 + 状态条 + 输入卡）、`sister-thinking.png`（发送后「思考中」占位 + 用户头像）、`sister-chat.png`（回复后：助手头像 = 应用 LOGO、用户头像 = 设备账户照片圆形剪裁）。设计规范见 `DESIGN.md` 与 `docs/design-linghu-sister-chat.md`。

更新（2026-12-28 22:4x）：`sister-thinking.png` / `sister-chat.png` 重截 —— 页头加「模型」下拉（llama.cpp router `/models` 动态加载：deepseek-r1-distill-qwen-1.5b-q4_k_m），经 router 回复成功（见 `docs/linghu-assistant.md`）。

更新（2026-12-28 23:4x）：新增 `model-manager.png`（模型管理对话框：23 个官方模型、未下载）、`model-manager-downloading.png`（下载中 15% 进度条）、`model-manager-downloaded.png`（已下载）。该对话框仅非 NixOS 显示；这里是 NixOS 上用调试参数 `--model-manager` 强制显示的截图。另外 `sister-chat.png` / `sister-thinking.png` 的模型下拉现为两项（`deepseek-r1-distill-qwen-1.5b-q4_k_m`、`qwen3.5-9b-q4_k_m`）。

更新（2026-12-29 01:15）：新增 `p1-stream-thinking.png`（流式中的思考折叠块「思考过程 ▾」+ 停止按钮）、`p1-done-usage.png`（完成后正文 + tokens 用量 1281→166）。P1 流式/思考展示/停止/用量实机验证。

更新（2026-12-29 01:20）：新增 `p3-tool-time.png`（get_current_time 工具卡片 + 回答）与 `p3-tool-shell.png`（shell_exec 工具卡片 uname -r → 6.18.66）。P3 工具调用核心实机验证（qwen3.5-9b，--tool-approve）。

更新（2026-12-29 01:26）：新增 `p2-compact.png`（上下文压缩卡片：前 5 条 → 摘要 355 字，预算 200 tokens，估算 432；回答 1+1 等于 2）、`p2-session-restore.png`（重启后恢复 session 的提问）。

更新（2026-12-29 01:35）：新增 `p4-tool-deny.png`（file_write 被 --tool-deny 拒绝，文件不存在）、`p4-tool-device-state.png`（device_state 工具卡片）、`p4-tool-skill.png`（load_skill 返回技能正文）。

更新（2026-12-29 01:36）：新增 `p4-file-read.png`（file_read /etc/hostname 成功）与 `p4-file-write-text.png`（file_write 的 --tool-approve 测试：模型只回文字确认请求、未发起 tool_call，文件未创建——未验）。

更新（2026-12-29 01:39）：新增 `p4-file-write-ok.png`（file_write + --tool-approve 写入成功）与 `p4-file-list.png`（file_list ~ 成功）；提示词加 AGENTS.md 与「直接发起 function call」要求。

更新（2026-12-29 01:43）：新增 `p4-tool-combo.png`（file_read + get_current_time 多工具组合与最终汇总回答）；修复工具循环后最终回答未写入 assistHistory 的问题。

更新（2026-12-29 01:46）：新增 `p4-memory-note.png`（memory_note 写入 MEMORY.md：暗号 42）与 `p4-memory-recall.png`（新会话召回 42）。

更新（2026-12-29 01:48）：新增 `p4-memory-search.png`（memory_search 命中「用户的暗号是 42」）。

更新（2026-12-29 02:17）：新增 p2-session-restore-full.png（完整助手气泡恢复）、p2-compact-default.png（默认 8192 预算触发压缩）、p4-tool-approve-dialog.png（真实审批弹窗）、p4-tool-approve-clicked.png（dotool 点 Yes 后写入成功）。

更新（2026-12-29 02:26）：新增 p4-tool-deny-clicked.png（真实点击 No 拒绝）、p1-stop-clicked.png（真实点击停止 → 保留正文 + 已停止标记）、p1-think-toggle-expanded.png / p1-think-toggle-collapsed.png（真实点击思考折叠块）。

更新（2026-12-29 02:31）：新增 p5-session-new.png（新对话→欢迎页）、p5-session-b.png（会话 B）、p5-session-combo.png（会话下拉列表）、p5-session-switch-a.png（真实点击切回会话 A）。

更新（2026-12-29 02:33）：新增 p4-tool-skill-docx.png（load_skill docx 返回正文）。
