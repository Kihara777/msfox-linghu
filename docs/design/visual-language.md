# 玲狐 Linghu · 视觉语言与界面设计规范

> 2026-12-29 · 适用于 `linghu-qt`（Qt 6 Widgets）、Plasma 小组件 `org.kde.linghu.host`、Fn OSD。
> 色板与组件契约来自 GPT 设计师（gpt-6.3-astra）的 [`archive/ui-review-v1.md`](archive/ui-review-v1.md)；本文件只写**已落地**的实现与**待落**的契约，落点以 `qt-app/tokens.h` 为准。

## 一句话

**深空底、光环边、金色动作。** 壁纸是黑底上一条左紫右青的霓虹光环（Linglong 标志）。界面借它的光，不把星球贴进窗口：大面积暗场，少量亮边；金色只告诉人「按这里」，紫色只告诉人「你在这里」，青色用来显示测量值。

## 原则（可验收）

1. **不借系统颜色**。一份 C++ token 表同时供给 `QPalette`、QSS、QPainter 与状态色；`main()` 里 `app.setStyle("Fusion")` + `app.setPalette(Tok::palette())`。`grep palette(` 只剩 `app.setPalette(Tok::palette())` 这一处。翻脸：换桌面主题/强调色后客户端色漂移，或代码里再出现 `palette(...)`。
2. **位置、动作、焦点分开**。选中页 = 紫条 + 紫底；焦点 = 青色环；主动作 = 金底。灰度下仍可分辨。翻脸：三者只靠颜色区分。
3. **状态按证据说话**。连上只报「服务已连接」，不断言「设备正常」；无读数写「—」不写 0；请求失败回滚勾选并写原因（Error 色）；成功写「已应用」（Success 色）。翻脸：写失败或缺读数时显示正常。
4. **放大/窄窗不丢功能**。客户区宽 <900 自动收起侧栏到 56；内容宽 <680 时性能仪表改单列、模式卡竖排、首页状态卡与线稿竖排、入口改两列、键盘快捷键表改单列。翻脸：出现横向滚动条、按钮被裁或数值被切。
5. **不靠鼠标找路**。可聚焦控件有可见焦点（首页入口卡自绘 FocusRing 环；其余用 QSS `:focus` 或 Fusion 的 Highlight）。**待落**：统一 2px FocusRing + 2px 深色隔离、输入控件的 FocusRing 焦点环。
6. **操作有结果和退出路径**。清除类操作弹确认并复述对象名（如「清除『高性能 · 带电』的自定义 GPU 配置？」）；审批弹窗默认 No；拒绝不重试（工具循环依赖模型的 tool result）。
7. **对比度看核算**。`docs/design/contrast-check.mjs` 从 `tokens.h` 读色值算 WCAG 比值并断言（全部 PASS；最差 5.84:1 弱文字 on SurfaceSelected）。**待落**：最终渲染像素级复测。

## 色板（`qt-app/tokens.h`）

| Token | 值 | 用途 |
|---|---|---|
| `Bg0` | `#090B13` | 窗体底 |
| `Bg1` | `#121625` | 卡片、侧栏、设置卡、工具卡片、OSD 普通格 |
| `Bg2` | `#1C2235` | 悬浮层、助手气泡、下拉 |
| `SurfaceHover` | `#272E45` | 悬停 |
| `SurfaceSelected` | `#292443` | 选中项、当前页、我的气泡、OSD 高亮格 |
| `BorderSubtle` | `#313953` | 装饰分隔、卡片静态边 |
| `BorderControl` | `#7784A4` | 可交互控件边（入口卡、输入框边） |
| `TextPrimary` | `#F4F5FF` | 标题、正文、数值 |
| `TextSecondary` | `#C5CCE1` | 标签、说明 |
| `TextMuted` | `#A0ABC6` | 占位、时间、次要元信息、思考/元信息行 |
| `Gold` / `GoldHover` / `GoldPressed` | `#FFC400` / `#FFD34D` / `#E5AA00` | 主操作（主按钮、启动闸门主按钮） |
| `OnBright` | `#15121C` | 金底上的文字 |
| `Violet` | `#B998FF` | 导航选中竖条、选中/模式卡边 |
| `Cyan` | `#65DFFF` | 仪表进度、思考状态图标、Dashboard 弱光 |
| `Success` / `Warning` / `Error` / `Info` | `#65E2AD` / `#FFAB69` / `#FF879A` / `#8FBCFF` | 状态图标与状态文案 |
| `FocusRing` | `#95ECFF` | 焦点环 |
| `MeterTrack` | `#626B84` | 仪表轨道（仅 Bg0/Bg1/Bg2 上） |

规则：金只用于主动作（每任务区最多一个实心金钮：`objectName("primary")`）；当前页不用金；紫只表示「当前位置/选中」；状态色只用于状态图标与短句，常规说明仍用正文色。

## 字体与尺度

| 用途 | 字号 | 字重 |
|---|---|---|
| 核心数据（仪表数值） | 由环径决定（`d/6`） | 600 |
| 页面标题 (`QLabel#title`) | 18pt | 600 |
| 分组标题 (`QLabel#sub`) / 卡片标题 | 13pt | 600 |
| 数据大字 (`QLabel#big`) / 首页数值 | 15pt | 600 |
| 正文（Qt 默认） | 系统默认 | 400 |
| 说明 / `dim` | 略小 | 400 |
| 按数据 | 等宽（工具卡参数/结果、诊断详情） | 400 |

间距约定：功能页边距 24；首页水平 32；卡片内 16；卡间 12；按钮间距 8。

## 组件

- **主按钮** `QPushButton#primary`：金底/金 hover/金 pressed/深字/2px 透明边（焦点时 `border-color: FocusRing`）/禁用 Bg2+TextMuted/圆角 8。
- **危险按钮** `QPushButton#danger`：透明底 + Error 边 + Error 字，悬停 SurfaceHover，焦点 FocusRing。
- **次按钮**：默认 Fusion（Bg2 底、控件边）；**幽灵**：flat。
- **卡片**：Bg1 + 1px BorderSubtle + 圆角 12；静态卡不可点。
- **入口卡**（`HomeEntryButton`）：Bg1/悬停 SurfaceHover/按下 SurfaceSelected，边 BorderControl，焦点自绘 2px FocusRing 环（圆角 11）；图标 24；主文字 TextPrimary、副文 TextSecondary；最小高 84。
- **侧栏**（`QListWidget#nav`）：Bg1，200↔56 折叠；行高约 44；选中 SurfaceSelected + 左 3px Violet；所有条目保留 `Qt::AccessibleTextRole`；宽 <900 自动折叠。
- **输入控件**：Bg2 + BorderControl + 圆角 8（QSS 通过 Fusion 调色板）。**待落**：FocusRing 外环。
- **仪表**（`LoadRing`）：环径 112–144+，描边 8px，轨道 MeterTrack，进度 Cyan；无效值显示「—」。
- **进度条**（QProgressBar）：轨道 MeterTrack，chunk Cyan，高 8，圆角 4。
- **消息气泡**：助手左（Bg2 底 + BorderSubtle 边）、我右（SurfaceSelected 底 + Violet 边），圆角 12，可选文本；消息轨道最大宽 880，居中。
- **工具卡片**（`ToolCard`）：Bg1 + BorderSubtle + 圆角 12；标题行「工具 · 名称 + 状态」；参数/结果分段等宽、可选中，>2000 字截断并标「仅显示前 2000 字符」；状态：执行中 Info / 已完成 Success / 已拒绝·失败 Error。
- **启动闸门**：Bg0；三态（未安装/启动中/失败）；主按钮金；不假报进度。
- **OSD**：全局浮层；标题 TextPrimary，详情 TextSecondary；GridOsd 选中格 TextPrimary + 2px Gold 边 + SurfaceSelected 底。
- **Plasma 小组件**：Kirigami.Theme 覆盖为同一套深空色；断连时显示「服务离线：未连上 linghud」而不是原始错误。

## 页面与断点

- 断点：窗口宽 <900 → 侧栏自动 56；内容宽（窗口宽−侧栏）<680 → p1 仪表单列/模式卡竖排、首页状态卡与线稿竖排+入口两列、kbd 快捷键表单列。
- p0 首页：`品牌行（玲狐 Linghu / 口袋玲珑 | 服务已连接）→ 状态卡(64) | 线稿(36) → 功能入口 4+3`（窄时状态卡上、线稿下、入口 2 列；包在 QScrollArea 可纵滚）。
- p1 性能管理：`双环 + 功耗/温度/风扇条 + TDP 三值 → 性能模式三卡 → 智能/专家细分`；dashboard 高 196–216（窄 380–420），不再吃伸展。
- p2 核显调校：`正在生效 + 所选配置档状态 → 性能单选 → GTT/UMA → 保存到配置档(主)/应用并验证(次)/清除(危险) + 提示 → 验证结果 → 开机自动应用 → 说明`。
- p3 无线热点：`当前状态 → 限宽 600 设置卡（名称/密码+常显要求/复选/结果+金色应用）`。
- p4 键盘模式：`开关（立即生效）：触摸板/蓝牙 → 功能键：Fn 守护+快捷键表（列头）→ 最近按下 → L1–L4 只读说明`（窄时单列）。
- p5 虚拟屏幕：`虚拟输出(vkms) → 串流(Sunshine) → 指示灯（只表示灯态）`。
- p6 玲狐小姐：两行页头（标题+会话+新对话 / 模型+角色），端点在说明行，消息区限宽 880 居中，状态行（五态 + 停止/回到最新/复制回复），输入卡（Shift+Enter 发送、Enter 换行）；会话内：思考与工具卡片完成后折叠成一行可展开，目标卡（目标/进度条/子任务/已用时），文件改动卡（路径 +x −y），每轮 meta 显示步数·耗时·tokens·tok/s，输入卡底行显示会话汇总；交互式提问为模态框（问题 + 选项 + 自由输入 + 跳过）；联网工具 web_search / web_fetch（同捆 SearXNG，可在 NixOS 声明式禁用）。v4（2026-12-30）：目标条单行+详情弹层、「本地运行 ⓘ」含联网状态、提问先选后显式发送（确认跳过）、成功工具合并成「N 次工具调用」组、失败默认展开、完成顺序 回答→统计→失败→文件→过程。
- p7 关于设备：`应用信息 → 设备与系统 → 组件与依赖（摘要 + 缺项置顶 + 可滚） → 缺失依赖提示词与复制`。

## 调试与复核

- `--page N`：直接打开某页（0 首页 … 7 关于设备）。
- `--size WxH`：设置窗口逻辑尺寸（用于窄窗截图）。
- `--probe-min`：启动 1.5s 后写 `/tmp/linghu-min.log`（窗口与各页 minimumSizeHint）。
- `--osd-demo preview`：2.2s 后弹 OSD 预览。
- `node docs/design/contrast-check.mjs`：对比度核算（tokens.h → WCAG 比值 → 断言）。
- 证据截图在 `docs/screenshots/qt-breezeblack/design-*.png`；台账 `docs/design/implementation-log.md`；GPT 使用记录 `docs/design/gpt-designer-log.md`。

## 已知未落地（如实）

- FocusRing 2px + 2px 深色隔离的统一规则只在自绘入口卡有；QSS 只做 border-color 变化，输入控件（QLineEdit/下拉）焦点仍是 Fusion 的 Highlight 金边。
- 对比度：设计值核算全部 PASS（`contrast-check.mjs`）；控件渲染采样 `control-contrast-check.mjs`（空复选框边框/滚动滑块 ≥4.82:1，第 34 轮）；另有初步渲染像素核对（`render-contrast-check.mjs`：最终截图主色命中 tokens，p0 16.58:1 / p6 18.10:1 文字对背景）——**未逐对全量实测**。
- 480×540 八页均已逐张复核（无横向滚动条、可纵滚）；680 亦为无横滚；480 以下未定义。
- Orca/读屏实测、125/150/200% 缩放测试未做。
- 图标：首页/侧栏/状态行全部为线性 SVG（`assets/icons/`，含 `status-*.svg`），不再依赖系统图标主题或字体（AppImage 下也不缺字）。

- DSH 插件图标（`dsh-plugin/icon.svg`）：Bg0 底 + Violet 环 + Cyan 段 + TextPrimary 狐尾，与 linghu-qt 图标同色板。
