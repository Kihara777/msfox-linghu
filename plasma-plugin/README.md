# linghu-plasmoid

Plasma 6 小组件（Id `org.kde.linghu.host`）：紧凑态显示 CPU 温度，展开态显示 CPU/GPU 利用率与温度、CPU 功耗和风扇转速。读数缺失显示「—」。配色跟随 Kirigami 和 Plasma 主题。
性能模式（智能、专家、系统）与智能模式偏好（高性能、长续航、静音）分开设置；偏好只在智能模式生效。
数据经 `llctl state.get` / `llctl mode.set` / `llctl style.set`（`org.kde.plasma.plasma5support` 的 executable dataengine）。
依赖：`plasma5support`（提供 DataSource）以及 PATH 上的 `llctl`。

打包只复制文件；验收时还要在 Plasma 中加载，检查展开视图和日志，并对照 `llctl state.get`。
