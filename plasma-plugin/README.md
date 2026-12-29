# linghu-plasmoid

Plasma 6 小组件，**三个形态**（同一源码树、同一 flake 包 `linghu-plasmoid`，安装到 `$out/share/plasma/plasmoids/`）：

| 包 | Id | 用途 |
|---|---|---|
| 玲狐 · 性能 | `org.kde.linghu.host` | 紧凑态 CPU 温度；展开 CPU/GPU 利用率与温度、CPU 功耗、风扇、内存与共享显存 GTT 双色条、性能模式、智能模式偏好 |
| 玲狐小姐 | `org.kde.linghu.assistant` | 本地 AI 助手对话（`127.0.0.1:8080/v1/chat/completions`，模型 `linghu-assistant`）；紧凑态「玲狐」 |
| 玲狐 · 综合 | `org.kde.linghu.suite` | 超大号合体：左右两列，左性能面板、右玲狐小姐 |

数据经 `llctl state.get` / `llctl mode.set` / `llctl style.set`（`org.kde.plasma.plasma5support` 的 executable dataengine）与助手的 OpenAI 兼容端点。读数缺失显示「—」。
依赖：`plasma5support`（提供 DataSource）、PATH 上的 `llctl`、性能面板用的 `linghud`；助手用的本地 assistant 端点。

打包只复制文件；验收时在设备 `kpackagetool6 -t Plasma/Applet -l` 看到三个 Id，并在 Plasma 中加载检查展开视图和日志。
