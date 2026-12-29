# 资产声明（Assets）

## 所有权与许可（2026-12-29 公开版）

- **自有设计资产**（logo、图标、设备线稿、界面截图）：作者 狐莉（Kitsunori），随本仓库的 LICENSE（MIT + MITNC-1.1）发布。
- **第三方 / 外来资产**：保留其**所有权归原权利人**，本仓库不据此主张权利：
  - 口袋玲珑（Linglong）设备、OEM 壁纸、系统镜像、名称与标识 —— 所有权归玲珑 / 上海首界科技（ARFirst）及其许可方。
  - BreezeBlack 主题与预览图 —— [NixKits · breeze-black](https://github.com/Kihara777/NixKits/blob/main/docs/zh/breeze-black.md)。

本声明列出本仓库中图片 / 矢量设计资产的**设计与改进者**。时间与模型名依据 git 提交与 Kitsunome 日记（2026-12-27、2026-12-28）。

称呼：**小爪** = 本仓库的 AI 协作智能体（DeepSeek 模型各会话）；**GPT 设计师** = `gpt_design`（OpenAI，模型 id 标注）；**Gemini** = `gemini_*`（Google AI Studio，模型 id 标注）；**狐莉** = 项目作者。当前在用资产之外的旧版本保存在 [`archive/assets/`](archive/assets/README.md)（不再被引用）；界面设计者与设计过程见 [`DESIGN.md`](DESIGN.md)。

## 自有设计资产

| 资产 | 路径 | 设计者 | 改进者 / 迭代 | 依据 |
|---|---|---|---|---|
| 玲狐主图标（两行 MS/FOX 版，已归档） | `archive/assets/logo/linghu.svg`、`linghu-app.svg`、`linghu-256.png`、`linghu-app-256.png`、`linghu-64.png`、`linghu-32.png` | Gemini（`gemini-4-neon` 子代理，2026-12-27 15:40） | Gemini 四轮迭代（9 构图 → 红块移位 → 渐变/无缝 → ear64 32px 对齐）；此前小爪草稿（15:05，未采纳作主图标）；PNG 预览由小爪用 librsvg 渲染 | `assets/logo/README.md`；journal 2026-12-27 15:05 / 15:40 |
| 玲狐单字标（linghu-mark） | `assets/logo/linghu-mark.svg`、`linghu-mark-app.svg`、`linghu-mark-256.png`、`linghu-mark-64.png`、`linghu-mark-32.png`、`linghu-mark-app-256.png` | Gemini（`gemini-4-neon` 子代理，2026-12-27 16:00） | Gemini 四轮迭代（9 构图 → 红块移位 → 渐变/无缝 → ear64 32px 对齐）；狐莉 2026-12-27 16:05 选定通过（安装点改用它） | journal 2026-12-27 16:00 / 16:05 |
| 单字标 mono 草稿（已归档） | `archive/assets/logo/linghu-mono.svg`、`linghu-mono-app.svg`、`linghu-mono-32.png`、`linghu-mono-app-256.png` | 小爪（2026-12-27 15:55；当时 Gemini 429 返回限流） | 未采纳为主图标，留作历史候选 | `assets/logo/README.md`；journal 2026-12-27 15:55 |
| 口袋玲珑设备线稿 | `assets/device/linglong-outline.svg` | Gemini Helium（`gemini-4-helium`，2026-12-28 初版：参考网络照片 + 官方壁纸） | **Gemini Helium** 第二版（按狐莉六面实拍重画）、第三版（按右下角键区/接口特写返工：触摸板、键帽、接口间隔与运行灯）；**GPT 设计师（`gpt-6.3-astra`）第四版**：键帽 `defs`/`use` 内框与刻字、上下转轴铰链、中缝断开键帽与空格；2026-12-28 21:06 小爪手动去内圈（v6 归档）后按狐莉要求回退，**GPT 设计师（`gpt-6.3-astra`，21:2x）返工**去掉全部键帽内圈（结果与 v6 字节相同）；**GPT 设计师（`gpt-6.3-astra`，21:40）键面细节返工（当前最终版）**：补全全部键面刻字（ESC/F1–F12、数字/字母/标点、Ctrl/Fn/Alt 及 Home/Enter 等符号，`<path>` 绘制，不加回内圈、不改键位与外框）。参考照片：狐莉拍摄的六面实拍（未入库）。历史版本（v1–v5）已归档于 `archive/assets/device/` | journal 2026-12-28（19:30–20:49）；提交 `b7febbf`、`9e46961`、`7e6c698`、`d339231`、`746f114`、`368f3f5`（GPT 键面细节返工） |
| DSH 插件图标 | `dsh-plugin/icon.svg` | **未记录**（随 DSH 插件 v0.1 初始提交 `c646ea1` 于 2026-12-27 11:27 引入；无独立设计说明，不记名） | — | `git show c646ea1` |
| 交互设计稿（UI 原型） | `docs/design/linghu-assistant-v5/`（最新）；`docs/design/archive/`（历史版本与评审记录，含 `ui-review-v1..4.md`、`gpt-designer-log.md`） | GPT 设计师（`gpt-6.3-astra`，见 `docs/design/archive/gpt-designer-log.md`） | 多轮迭代：统一视觉规范与八页评审（v1–v4）、助手原型（v4：目标/提问/过程卡/文件卡）、助手 v5（会话滑盖/模型卡/统计/内存条/实验特性）；狐莉审定 | `docs/design/archive/gpt-designer-log.md`；journal 2026-12-29 / 2026-12-30 |
| 界面截图 | `docs/screenshots/qt/*.png`、`docs/screenshots/qt-breezeblack/*.png`（含 `home-page.png`、`gpu-page*.png`、`gate-missing.png`、OSD 截图等；设计者与版本说明见 `DESIGN.md`） | 小爪（设备上用 spectacle 截取） | 界面由小爪实现；启动闸门与首页/侧栏改版按 GPT 设计师（`gpt-6.3-astra`）规范（2026-12-28）；多次按狐莉反馈改版。截图里可能出现 KDE 主题元素与玲珑 OEM 壁纸（按各自许可） | `docs/screenshots/qt-breezeblack/README.md`；journal 2026-12-28 |

## 第三方 / 外来资产（非本项目设计）

| 资产 | 路径 | 来源 / 设计者 |
|---|---|---|
| OEM 壁纸 `linglong-oem.jpg` | `nixos/assets/wallpaper/linglong-oem.jpg` | 玲珑原装 Windows 恢复分区 `Recovery/OEM/Backup/img0.jpg`（3840×2160，sha256 `789874c0…`）；设计者为玲珑（OEM） |
| BreezeBlack 主题与预览图 | `nixos/assets/plasma/org.kde.breezeblack.desktop/`（含 `contents/previews/preview.png`、`fullscreenpreview.jpg`） | [NixKits · breeze-black](https://github.com/Kihara777/NixKits/blob/main/docs/zh/breeze-black.md) |

## 许可

本仓库采用 **MITNC-1.1**（MIT + No Capture License），文本见根 `LICENSE`（与 `liblinghu/LICENSE` 相同，来自 NixKits）。
第三方资产按各自许可（原厂壁纸为玲珑 OEM 资产，仅用于本机复刻）；自有设计资产随仓库按 MITNC-1.1 分发。
