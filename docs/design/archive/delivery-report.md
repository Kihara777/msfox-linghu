# Linghu 全套组件产品级打磨 · 交付报告

2026-12-29 · goal「打磨 linghu 全套组件到产品级且足够好」的交付记录。
只写**已发生并留证**的事；没做的列在最后一节。

## 交付物

| 路径 | 内容 |
|---|---|
| [`qt-app/tokens.h`](../../qt-app/tokens.h) | 自有深空色板 + `palette()` + `globalQss()` + `gateQss()` |
| [`qt-app/main.cpp`](../../qt-app/main.cpp) | token 接入（Fusion/QPalette 锁死）、9 枚图标加载、八页重排、ToolCard、窄窗断点、OSD 颜色、`--size`/`--probe-min`/`--osd-demo` |
| [`assets/icons/`](../../assets/icons/) | 线性 SVG：home/perf/gpu/wifi/keyboard/vdisplay/assist/about/menu |
| [`plasma-plugin/contents/ui/main.qml`](../../plasma-plugin/contents/ui/main.qml) | Kirigami.Theme 覆盖为深空色、`friendlyError()` |
| [`docs/design/ui-review-v1.md`](ui-review-v1.md) | GPT 设计师（gpt-6.3-astra）第一轮整体评审与视觉规范（93 行） |
| [`docs/design/visual-language.md`](visual-language.md) | 已落地的视觉语言与界面设计规范（交付物之一） |
| [`docs/design/contrast-check.mjs`](contrast-check.mjs) | 色板 WCAG 对比度复核脚本（断言；全 PASS） |
| [`docs/design/implementation-log.md`](implementation-log.md) | 逐轮落地台账（每轮改了什么、部署 hash、截图） |
| [`docs/design/gpt-designer-log.md`](gpt-designer-log.md) | GPT 设计师使用记录 |
| `docs/screenshots/qt-breezeblack/design-*.png` | 各改动实拍证据 |

## 已完成并实拍验证

- **token 层**：`app.setStyle("Fusion")` + `app.setPalette(Tok::palette())`；`grep palette(` 只剩这一处。全局 QSS（导航紫底+紫竖条、模式卡/选择钮紫边、输入卡 Bg1、发送钮金、`#primary`/`#danger`/QProgressBar 青轨）全部读 token。证据：`design-tokens-p0.png`、`design-tokens-p6.png`。
- **图标**：9 枚线性 SVG，`QIcon::fromTheme` 清零（导航、首页入口、汉堡、窗口、托盘）；装到 `share/linghu/icons/` 且 AppImage 拷贝。证据：`design-icons-p0.png`。
- **p0 首页**：服务状态只报「服务已连接/服务离线」，初始「正在连接…」；入口卡 `StrongFocus` + 2px FocusRing 焦点环（Tab 实测）；副文「本地对话与工具」；侧栏 item 带 `AccessibleTextRole`。证据：`design-p0-focus.png`。
- **p3 无线热点**：当前状态行、限宽 600 设置卡、密码要求常显、复选「应用后生效」、结果 Error/Success 色、金色主按钮。证据：`design-p3-wifi.png`。
- **p6 玲狐小姐**：两行页头；消息轨道 880 居中；`ToolCard`（Bg1/细边/状态色/参数结果等宽可选中/2000 字截断提示），清空时同步清。证据：`design-p6-chat.png`、`design-p6-welcome.png`。
- **p1 性能管理**：dashboard 高度 196–216 不伸展；QProgressBar 青轨；内容 <680 时仪表单列、模式卡竖排。证据：`design-p1-perf.png`、`design-verify-680x560.png`、`design-verify-480x540.png`。
- **p2 核显调校**：保存（金 primary）/ 应用并验证（次）/ 清除（红边 danger）分层；提示「验证会先保存，约 5 秒」；清除弹确认并复述档名；清除后的 `gpu.apply` 检查返回。
- **p4 键盘模式**：开关（立即生效）先行、触摸板/蓝牙查响应回滚 + 状态色；Fn 表列头；窄时快捷键表单列；L1–L4 只读说明。
- **p5 虚拟屏幕**：虚拟输出 / 串流（Sunshine） / 指示灯分区；vdisplay 与 LED 查响应回滚；「只表示灯态」说明。
- **p7 关于设备**：「设备与系统」「组件与依赖」分区、依赖摘要、缺项置顶、列表按条数算高不嵌双滚动。
- **窄窗（断点 900/680）**：<900 侧栏自动 56；内容 <680 单列/竖排/两列；`outer->setSizeConstraint(NoConstraint)` + `win.setMinimumSize(360,300)`；480×540 下 p0/p1 无横向滚动条（探针：stack 各页 minW 348–380、home 446、contentStack 378）。
- **失败回读**：`systemctl stop linghud` → 首页「服务离线」、读数「—」、模式按钮禁用；`start linghud` 恢复。证据：`design-verify-failback-offline.png`。
- **对比度**：`contrast-check.mjs` 全部 PASS（最差 5.84:1 弱文字 on SurfaceSelected）——**设计色值**核算。
- **Plasma 小组件**：深空色主题覆盖 + 断连错误折叠为「服务离线：未连上 linghud」；`systemctl --user restart plasma-plasmashell.service` 重载后实拍 `design-plasmoid-theme.png`。
- **Fn OSD**：标题/详情/格样式 token 化；`--osd-demo preview` 实拍 `design-osd-preview.png`。
- **规范**：`visual-language.md` 已写；`DESIGN.md` 顶部指向它。

## GPT 设计师每次使用（gpt-6.3-astra）

| # | 时间 (JST) | 调用 | 结果 |
|---|---|---|---|
| 1 | 2026-12-29 03:04 | `gpt_design_delegate`（附壁纸 + p0–p7 截图）：八页评审 + 统一视觉语言 v1 | 成功；产出 `docs/design/ui-review-v1.md`（sha256 `acb0852e…`） |
| 2 | 2026-12-29 03:47 | `gpt_design_delegate`（附最新 p0–p7 截图）：对照一轮复核落地情况 | **未执行**：界面确认框等待 120 秒超时，未调用 OpenAI、未发送文件；需在界面重新确认后再发起 |

## 未完成 / 未验（如实）

- **第二轮 GPT 设计师复核没跑成**（见上表第 2 条）——「交 GPT 设计师复核精修」到目前只完成了第一轮评审。
- **FocusRing**：第 18 轮已统一——输入控件 QSS 2px `BorderControl` 边 + `:focus` 2px `FocusRing`（Tab 实测 `design-verify-focus-wifi.png`）。**未做**：评审要求的「2px 环 + 2px 深色隔离带」（当前环直接贴边）。
- **对比度**：设计值核算全 PASS；渲染像素核对（`render-contrast-check.mjs`：p0/p6 主色命中 tokens，文字对背景 16.58/18.10:1）；**第 34 轮加控件渲染采样**（`control-contrast-check.mjs`：p3/p4/p5 空复选框边框 `#7784a4` 对底 4.82–5.26:1、p1 滚动滑块 5.26:1（对页面底；对实际槽 #1C2235 是 4.23:1），全部 ≥3:1——第二轮复核实测到的 1.03–1.09/1.25 阻断项已修）。未做全部控件/页面两两全量。
- **Orca 读屏读屏未验**：`/run/current-system/sw/bin/orca` 51.1 存在，但 `orca -t --replace` 启动后无输出/进程很快退出（日志只有 gst-plugin-scanner 的 `pygobject initialization failed: No module named gi`）——环境不完整，**未验到读屏**；键盘焦点第 39 轮做了全页 Tab 链探针（`--probe-focus`，八页结果 `docs/design/focus-probe.txt`：可操作控件均在 Tab 链内、无焦点陷阱；第 40 轮补显式 accessibleName 并用 `QAccessible::Name` 复测——八页每个 Tab 停靠项都有读屏名，无空名）。缩放细审（第 37 轮）：1.5 + 660×420、2 + 500×300 实拍，布局按断点重排正常、无横滚；2×500×300 时输入区被压到视口下（极矮窗）；不调大小的 1020×650 会超屏（裁切非破版）。
- 480×540 八页均已逐张复核（无横条、可纵滚，截图 design-verify-480-p*.png）；480 以下未定义。
- p1 480 下 TDP 行换行后被滚动区截在「Slow」（可纵滚看到余下）；`design-verify-480x540.png`。
- 480 横条根因：侧栏 `QListWidget#nav` 溢出 10px → nav 关横条 + 图标 20 修掉（第 23 轮）。
- 状态图标已换线性 SVG（第 29 轮，`status-*.svg`；AppImage 中的方块字问题一并修掉）；工具区无字符图标。
- `nixos-rebuild switch` 在个别轮报 exit 4：已查——`linghu-comfyui.service` 启动即 `Fatal Python error: Segmentation fault`（comfyui-source 的 import 阶段），服务 `Restart=on-failure` 每 5 秒重启循环，switch 收尾时报 failed unit。与 UI 改动无关（`readlink /run/current-system` 仍切到新系统、`linghu-assistant` active）。**已修**（2026-12-29 12:07）：`--use-pytorch-cross-attention` 会触发 `aotriton_supported()` 探测（model_management.py:524），在 gfx1103 上 segfault；改传 `--use-split-cross-attention` 跳过探测 → `linghu-comfyui` active、8188 监听、`systemctl --failed` 空。
- 窄窗下面板/下拉等尚未逐项验证。

## 下一步（如果继续磨）

1. 在界面确认第二次 GPT 设计师复核（gpt-6.3-astra，8 张最新截图已备在 `/tmp/linghu-shots/final/`），按反馈修正。
2. 焦点环「2px 深色隔离带」；状态字符图标（✓/○/…/⚠）换 SVG。
3. Orca（环境缺 gi，先修环境）；缩放三档细审。
4. 查 `linghu-comfyui.service` 崩溃根因，消除 switch exit 4 噪声。

## 第 18–26 轮补充（报告初稿之后的进展）

- 第 18 轮：FocusRing 统一（输入控件 QSS `:focus` 2px `FocusRing`），Tab 实测 p3 密码框青环。
- 第 19 轮：`QT_SCALE_FACTOR` 1.25/1.5/2 三档启动未崩、1.5 截图可读（粗测）。
- 第 20 轮：渲染像素核对（`render-contrast-check.mjs`）：p0 16.58:1、p6 18.10:1，截图主色命中 tokens。
- 第 21 轮：switch exit 4 根因查明（linghu-comfyui 启动 segfault 循环；**第 45 轮已修**）。
- 第 22–24 轮：480×540 逐页复核——根因是侧栏 `QListWidget#nav` 溢出 10px；关横条 + 图标 20 后 **480 八页逐张通过**（无横条、可纵滚，`design-verify-480-p*.png`）；更新 `visual-language.md`。
- 第 25 轮：Orca 读屏尝试失败（`orca -t` 无输出，gi 缺失）——仍为未验。
- 第 26 轮：第二次 GPT 设计师复核重发仍 120 秒确认超时（`gpt-designer-log.md` 第 3 条，未调用 OpenAI）。
- 提交：`248bfd8`（FocusRing）、`9f91a83`（缩放）、`47c377d`（渲染像素）、`96446ce`（comfyui 根因）、`ee05754`（nav 横条）、`e26714f`（480 八页）、`80d5bc6`（Orca）、`5eba36e`（GPT 复核超时）。

- 第 27 轮：报告更新至当时状态。
- 第 28 轮：**AppImage 原先构建失败**（`qt-app` callPackage 缺 `liblinghu`）→ 修传参后构建成功（60.8MB），设备 `APPIMAGE_EXTRACT_AND_RUN=1` 运行通过；发现 AppImage 里状态 ✓ 变方块（只带 wqy_zenhei）。
- 29 轮：状态五态字符改线性 SVG（`status-{checking,ok,unready,busy,error}.svg`）；部署与重建 AppImage 后都实拍确认绿勾正常。

- 第 33 轮：补 `QLabel#dim` 样式（此前 dim 标签没样式、显示 TextPrimary）；通用 `QPushButton` 次按钮 QSS（圆角平面，替 Fusion 方角渐变）；p3 密码占位缩短为「输入热点密码」；p4 Fn 状态列统一「—」、系统键标注移到功能列；p7 设备信息改 HTML 两列表格对齐；`PageStack` 按当前页 sizeHint 撑高（短页无长滚动条）。

- 第 35 轮：p4/p5 立即生效控件改 `ToggleSwitch`（有位移开关，与 p3 待应用方框区分形状）；p5 Sunshine 状态/路径分层（状态单独一行，路径 dim 另起）。

- 第 36 轮：p6 会话下拉「展开读全」——根子是 `assistantSessionTitle` 的 `left(18)`（改成 60、旧标题自动补全）；item 加 ToolTipRole；`WideCombo::showPopup` 按内容撑宽弹层。实拍 Tab 焦点环 + Space 展开列表读全完整标题（design-p6-session-popup.png / design-verify-focus-session.png）。

- 第 37 轮：缩放细审（`QT_SCALE_FACTOR` 1.5/2 + 相应缩小窗口），实拍 design-scale15-p1.png / design-scale20-p6.png。

- 第 38 轮：`dsh-plugin/icon.svg` 换 tokens 色（Bg0/Violet/Cyan/TextPrimary）并同步到本机 web profile 安装副本；渲染证据 design-dsh-plugin-icon.png。

- 第 39 轮：`--probe-focus` 逐页 Tab 链探针，八页焦点序列存档 docs/design/focus-probe.txt。

- 第 40 轮：补显式 accessibleName（scroll/依赖列表/GPU 控件/热点输入框等）；探针改读 `QAccessible::Name`，八页焦点链每项都有名字。

- 第 41 轮（第三轮复核第一批）：p1 数值标签留宽（24.1 W 不再裁成 V）、p4/p5 空状态行折叠、p5 Sunshine 状态色提亮、p1 专家卡文案；probe 加 vscroll 读数。**未修**：GTT 箭头（试过 ± 按钮导致文字消失已回退）、p5 短页滚动（max=570 待查）。

- 第 43 轮：p5 短页滚动修好——`setWidgetResizable(false)` + `syncStackSize` 手动同步（切页 + 400ms timer）；probe p1/p5 `max=0`、p2 `max=435` 正常。第三轮复核的三件事（p1 功耗、p5 滚动、GTT 箭头）至此都已修。

- 第 44 轮（第四轮复核后续）：p7 CPU 文案改「16 个逻辑处理器」（`sysconf` 来源是逻辑数）；模式卡只标题粗体（说明常规）；GTT 文字左内边距两种 QSS 都未生效，已移除无效规则、记未修。**第四轮 GPT 复核结论：可以签「产品级且足够好」（视觉定稿）。**

## 收尾（2026-12-29 09:16）

第四轮 GPT 设计师复核（gpt-6.3-astra）结论：**可以签「产品级且足够好」（视觉定稿），不需要第五轮整体设计**（`docs/design/ui-review-v4.md`，使用记录第 8 条）。

- 规范：`docs/design/visual-language.md`（视觉语言与界面设计规范，含色板/字形/边框/控件/图标/窄窗断点）。
- 证据：`docs/screenshots/qt-breezeblack/design-*.png` 全套实拍；`docs/design/implementation-log.md` 逐轮台账；`docs/design/focus-probe.txt` 八页 Tab 链；`docs/design/control-contrast-check.mjs` / `contrast-check.mjs` / `render-contrast-check.mjs` 对比度三件。
- 未验（如实）：Orca 读屏（设备 orca 51.1 但 `orca -t` 无输出、环境缺 `gi`）；第四轮提到的「实时功耗数值回放 / 全部焦点态 / 点击行为」只有部分（失败回读、焦点探针、Tab 截图）；`linghu-comfyui` 启动 segfault 循环——已于 2026-12-29 12:07 修好（见上）。
