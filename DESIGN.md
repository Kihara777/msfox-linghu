# 设计文档（DESIGN.md）

> 最新统一的视觉语言与界面设计规范见 [`docs/design/visual-language.md`](docs/design/visual-language.md)（2026-12-29）。本文件保留为历史设计过程（谁设计的、历次规范与截图）。

记录 Linghu（玲狐）应用的 **UI/UX 设计者、设计过程、已落地/未落地的设计**，以及各版本的截图预览。资产来源与归属另见 [`ASSETS.md`](ASSETS.md)。

## 谁设计了它（诚实说明）

| 角色 | 做了什么 |
|---|---|
| **小爪**（AI 协作智能体，DeepSeek 模型各会话） | 界面代码的设计与实现（Qt Widgets，C++）：早期各页面、首页、侧栏、核显调校页、启动闸门的实现；多次按狐莉反馈迭代。**小爪是 AI 智能体，不是人类设计师**——设计判断来自这些会话的汇总与狐莉的取舍。 |
| **GPT 设计师**（`gpt_design` 插件，模型 `gpt-6.3-astra`；会话页由 GPT 设计师子代理 `gpt_design_delegate` 产出） | 提供了**三份 UI/UX 设计规范**（被采纳后由小爪实现）：① 启动闸门（2026-12-28 14:53）；② 首页 + 导航/侧栏改版（2026-12-28 19:3x）；③ 玲狐小姐会话页（2026-12-28 21:5x，完整规范归档 `docs/design-linghu-sister-chat.md`）。另外独立改过设备线稿第 5 版与键面细节（资产，不是布局规范）。 |
| **狐莉**（项目作者） | 产品方向、需求与反馈：侧栏标签统一四字并重排、「回到首页」、可折叠汉堡侧栏、新增首页且不显示侧栏、首页不用壁纸、配色用系统主题不硬编码、设备线稿多轮细节纠正（折叠小盒/接口/触摸板/转轴/键帽等）。 |
| **Gemini**（`gemini_*` 插件，`gemini-4-helium` / `gemini-4-neon`） | 设备线稿与图标的设计/返工（资产，见 `ASSETS.md`）；**不参与** UI/UX 布局设计。 |

## GPT 设计师给过的规范

### 1. 启动闸门（2026-12-28 14:53，规范由小爪照着实现）

- 外层 `QStackedWidget` 隔离启动页与主界面：服务就绪前主界面的导航与内容**不显示、不可达**。
- 三态：**未安装**（居中透明底 logo 112px + 提示 + 主按钮「安装服务」184×42 + 查看说明）；**启动中**（logo + 自绘不确定进度条 184×4、「正在启动玲狐服务…」、3 秒慢提示、10 秒超时）；**失败**（重试 + 查看日志，不静默假通过）。
- 色板按当时规范：#141414 背景、#F2F2F2 主文字、#B5B5B5 说明、#FFC400 主按钮、#FF8585 错误（此页用了固定色，早于「用系统主题」的要求）。

**截图预览**：`docs/screenshots/qt-breezeblack/gate-missing.png`（Missing 态实拍；Starting / Failed 已实现但**没有截图**）。

### 2. 首页 + 导航/侧栏改版（2026-12-28 19:3x，规范由小爪照着实现）

- 新增默认首页：**不显示侧栏**；系统状态卡（CPU/GPU 温度、功耗、风扇、性能模式、电源状态）+ 设备线稿 + 7 个入口卡片 4+3 网格（关于设备跨两列）。
- 侧栏改为汉堡菜单，可在 **200px（图标+文字）/ 56px（仅图标）** 折叠；首项「回到首页」。
- 导航统一四字并重排：性能管理、核显调校、无线热点、键盘模式、虚拟屏幕、玲狐小姐、关于设备；页面标题与导航一致。
- 配色使用 **QPalette 角色**（`palette(window/base/text/mid/highlight)` 等），不再写死十六进制控件色；并给出焦点/可访问性/键盘可达性、宽度断点、折叠动画等建议。

**截图预览**：`docs/screenshots/qt-breezeblack/home-page.png`（当前首页，**按狐莉后续要求改为无壁纸背景**）、`gpu-page-new.png`（四字标签侧栏 + 汉堡按钮 + 「核显调校」页）。

### 3. 玲狐小姐会话页（2026-12-28 21:5x，规范归档 `docs/design-linghu-sister-chat.md`）

**狐萝卜**：玲狐小姐的**目标系统**（执行请求 / 目标 / 子任务与进度 / 轮与步统计）的称谓（2026-12-30 定名）。只指这套目标系统——思考/工具折叠、文件改动卡、交互式提问、联网工具不算狐萝卜。

- 页头：标题 + 模型下拉（router `GET /models` 动态加载；`docs/linghu-assistant.md`）+ 角色下拉（自由对话/翻译助手/文本续写/文件解读/会议纪要/周报助手/PC 助手）+ 新对话；其下说明行；消息区 `0:1:0:0` 弹性；状态条常驻输入上方；输入卡贴底（多行 `QPlainTextEdit`，Shift+Enter 发送、Enter 换行，发送按钮 88×36）。玲狐小姐页**脱离外层 QScrollArea**（独立堆栈页），整页不滚动、只有消息列表滚动。
- 消息条目：助手在左、用户在右，头像槽 36×36 + 署名 + 圆角气泡（助手 Base 叠 Text 6%、边 Mid；我 Base 叠 Highlight 12%、边 Highlight 35%），可选字正文。
- 空状态：48×48 应用标志 +「想从哪件事开始？」+ 说明 +「整理待办 / 解释报错」两个只填入不发送的建议按钮（仅自由对话且草稿为空时）。
- 头像：**助手用应用 LOGO**（`assets/logo/linghu-mark-app.svg`，深底圆角）；**用户头像动态取 Linux 账户 profile photo**（AccountsService `users/<user>` 的 `Icon=` → `/var/lib/AccountsService/icons/<user>` → `~/.face.icon` → `~/.face`，圆形剪裁；都没有则**无背景版 LOGO** `assets/logo/linghu-mark.svg`）。
- 状态五态：检查中 / 就绪 / 未就绪（重新检查）/ 思考中（可先写下一条）/ 错误（回复失败 + 重新检查）；新对话清空须确认；复制回复只复制最近一条完整回复。
- 会话展示（2026-12-30）：思考过程流式展开、完成后自动折叠为「思考过程 ▸」一行（可点开）；工具卡片执行中展开、完成后折叠为「工具 · 名称 状态 展开 ▸」；每轮回复 meta 行显示「N 步 · X.Xs · tokens A → B · Z tok/s」，输入卡底行显示会话汇总「会话：N 轮 · M 步 · Z tok/s」；助手页在有目标时显示目标卡（目标文字 + 进度条 + 子任务 + 已用时，由 goal_set / goal_update 工具维护，goal 随会话保存）；一轮 file_write 之后插「已编辑 N 个文件 +x −y」折叠卡片（路径与增删行数；shell_exec 改动注明未计入）。会话 JSON 保存 reasoning / files / shellUnknown / stats / goal 并回放。
- 交互式提问（2026-12-30）：模型调用 ask_user_question（question + options）时弹出模态框——问题文字、选项按钮（最多 6 个）、自由输入行、「跳过 / 发送回答」；回答以工具结果返回给模型；状态行显示「等待你的回答…」；问题/回答作为工具调用与结果留在会话里。
- 联网工具（2026-12-30）：web_search（query/limit → 本地 SearXNG JSON，返回 title/url/snippet 与无响应引擎列表）与 web_fetch（url/max_chars → 抓取并转文本，截断）；同捆 SearXNG 由 NixOS 选项 services.linghu.webSearch（默认 true，false 声明式禁用；webSearchPort 默认 8888）控制，Qt 读 /etc/linghu/web-search.json（非 NixOS 可用 LINGHU_WEB_SEARCH_URL 环境变量）；禁用时工具不加入模型工具表且调用返回「未启用」。
- v4（2026-12-30，GPT 设计师 `linghu-assistant-v4`，`docs/design/linghu-assistant-v5/`）：目标条一行（目标·标题 / 状态·用时·子任务 / 4px 进度），整条可焦点、点击打开详情弹层；「本地运行 ⓘ」弹层含端点、社区说明与联网状态（已启用 / 配置禁用 / 未配置），无独立横幅；提问弹窗先选后显式发送（来源分离、空白禁用、Enter 不提交、Esc/关窗走跳过、有内容需「确认跳过」）；成功工具 ≥2 合并为「[思考过程 · ]N 次工具调用」组，失败/拒绝默认展开并单列；完成顺序（实时与回放一致）：回答（含本轮统计）→ 失败 → 文件 → 过程。
- v5（2026-12-30，GPT 设计师 `linghu-assistant-v5`，`design-output/`）：会话下拉改为「会话｜标题 ›」按钮 + 窗口内左滑面板（宽 min(660, 内容宽−48)，≤420 全宽，200ms OutCubic；最近/已归档、切换、重命名、导出/导入 `{kind:"linghu-session",version:1,…}`、归档/恢复；会话 JSON 加 `titleMode`（manual 锁定）/`archived`，自动标题每轮完成更新一次）；模型卡（名称+量化+上下文，不显路径）；输入框占位带「Shift+Enter 发送 · Enter 换行」，底行会话统计（窗口 used/n_ctx、累计、轮·步、生成速度、缓存命中率；步数=每次模型推理，usage.prompt_tokens_details.cached_tokens + timings.predicted_ms/n，/props n_ctx）；首页与 Plasma 小组件内存 / GTT 双色条（sensors: mem_total/used_bytes、gtt_total/used_bytes）；首页与侧栏「实验特性」标签（8 卡 4×2，主机互联 3 项「开发中」静态 + UEFI 固件 3 项禁用「开发中」）；`--session-manager` 测试开关。

**截图预览**：`docs/screenshots/qt-breezeblack/sister-empty.png`（空状态）、`sister-thinking.png`（思考中）、`sister-chat.png`（回复后，设备上有账户照片所以用户头像是圆形照片）。

### 4. 设备线稿（非 UI/UX 规范）

`gpt-6.3-astra` 按狐莉的六面实拍把设备线稿改到第 5 版（键帽 `defs`/`use`、上下转轴、中缝断开键帽与空格）。版本与设计者见 `ASSETS.md` 与 `archive/assets/README.md`。2026-12-28 21:06 小爪手动去内圈后按狐莉要求回退到 v5，交 GPT 设计师返工；返工结果「去掉全部键帽内圈、其余不变」与手动版字节相同（sha256 `751a1c3e…`）。随后按狐莉「去掉内圈后键面细节可以更完整、不要空键」的要求，GPT 设计师（`gpt-6.3-astra`，21:40）再次返工补全全部键面刻字（ESC/F1–F12、数字与字母、标点、修饰键与符号；不加回内圈），为当前 `assets/device/linglong-outline.svg`。

## 小爪自行设计与实现的部分（非 GPT 设计师）

- 早期 Qt 界面各页面：性能管理（仪表、模式、专家参数、校准）、无线热点、键盘模式（Fn 状态）、虚拟屏幕、玲狐小姐、关于设备、核显调校（GPU 页）。布局与实现由小爪完成，并在狐莉反馈下多次改版（侧栏顺序、专家合并进性能页、校准单按钮、GPU 页按 profile 保存等）。
- Plasma 小组件 `org.kde.linghu.host`、Fn OSD（预览/结果/总览网格）的视觉与实现。
- 启动闸门与首页/侧栏是**按 GPT 设计师规范**实现的代码；小爪做了实现取舍（见下）。

**对应截图（较早版本，保留作历史预览）**：
`docs/screenshots/qt/` 与 `docs/screenshots/qt-breezeblack/` 下的
`01-performance.png`、`01b-performance-smart-prefs.png`、`02-expert.png`、`03-hotspot.png`、`04-keyboard.png`、`05-vdisplay.png`、`06-settings.png`、`06b-missing-deps-prompt.png`、`06c-settings-about.png`、`07-plasmoid.png`、`osd-*.png`、`gpu-page.png`。

## 落地 / 未落地（对照 GPT 设计师规范，如实）

**已落地**：首页无侧栏、状态卡与入口 4+3 网格、设备线稿位置、汉堡侧栏 200↔56px（**无动画**）、四字标签与排序、「回到首页」为导航列表首项、新控件用 `palette(...)`、页面标题统一、卡片的 `ignored` 宽度策略与自动换行。会话页：页头角色/新对话、左右气泡 + 头像 + 署名、欢迎块与两个建议按钮、输入卡（Shift+Enter 发送、Enter 换行）、状态五态与重新检查、复制回复、新对话确认、头像解析顺序与圆形照片/透明底 LOGO fallback。

**未落地 / 有出入**：
- 宽度断点（<900/<680/<480 的自适应布局）未做；只适配默认 1020×650。
- 折叠动画（160ms OutCubic）、`QSettings` 折叠偏好未做（当前是即时切换宽度，不持久化）。
- 焦点恢复、`Alt+Home` / `Ctrl+B`、导航项的 AccessibleDescription 未全量实现。
- 「回到首页」做成列表第一项（GPT 建议做成汉堡下独立 QToolButton）。
- 壁纸作为首页背景（GPT 设计里的层）被狐莉后来要求取消；首页现在是纯 `palette(window)` 背景。
- 早期页面（性能/专家等）仍保留了历史固定色（如 choice 按钮的 `rgba(255,196,0,42)`），未统一成 palette。
- 会话页（对照 `docs/design-linghu-sister-chat.md`）未落地/有出入：消息分组（同发送者连续条目不重复头像/署名）未做；不能跨条拖选（每条 QLabel 内可选字）；键盘历史导航（Ctrl+PageUp/PageDown、方向键逐条、Esc 退出）与 Orca 读屏验证未做；错误「查看详情」详情框与失败条目「复制原文」未做；「有新消息 · 回到最新」文案切换未做（只有「回到最新」按钮）；未就绪时欢迎块提示文案未做；宽度/高度断点（W<900、H<680）未做；消息区底色用默认背景、最大宽度 1120 居中未做。
- 会话页头像：设备上有账户照片（`/var/lib/AccountsService/icons/<user>`），**照片分支已截图验证**；**无照片 → 透明底 LOGO 的 fallback 分支已实现但未在设备上实测**（设备有照片）。`--assist-ask TEXT` 是为截图验证加的调试参数（走同一发送入口）。

## 依据

- Kitsunome 日记 `journal/2026-12-27.md`（图标设计）、`journal/2026-12-28.md`（启动闸门、首页改版、核显页、线稿）。
- 提交：`67b8d98`（启动闸门）、`cd316a8` + `9713a80` + `746f114` 等（导航/首页/线稿）。
- 会话页提交：`edff508`（会话页 UI/UX 与头像、规范归档、截图）；GPT 设计师会话页规范：[`docs/design-linghu-sister-chat.md`](docs/design-linghu-sister-chat.md)（由 `gpt_design_delegate` 子代理 `gpt-6.3-astra` 产出；`gpt_design` 三次 300 秒超时未返回）。
- 设计规范原文：启动闸门与首页/侧栏保存在对应会话的 Kitsunome 日记中（未单独归档）；**会话页规范归档于 [`docs/design-linghu-sister-chat.md`](docs/design-linghu-sister-chat.md)**（GPT 设计师子代理 `gpt-6.3-astra` 产出，2026-12-28）。

- v5.1 打磨（2026-12-30）：窄窗适配——窗口 ≤360 时隐藏页标题/本地运行/本地模型入口、模型卡两行（名称省略+量化·上下文）、会话按钮标题中间省略、角色下拉保留（最小宽 76）、发送按钮 64；聊天页包 QScrollArea 可纵向滚动（360×540 下 minW 281，原 415）；统计条按可用宽度动折组，>2 行切紧凑数（k/M）；会话管理 panelW<560 行内收成「管理」；--import-session/--stats-detail/--probe-min/--probe-focus 测试开关。无障碍：--probe-focus 实测焦点链（导航 → 页面滚动 → 会话 → 新对话 → 模型卡 → 角色 → 对话记录 → 复制 → 输入 → 统计；发送禁用时不在链）；按钮可访问名全数。四语：en/ja/pcn 键集 698 一致，pcn 无假名（修 4 条）。
