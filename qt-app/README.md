# linghu-qt — 玲狐

按官方 WPF 玲珑管家（1020×650，Fluent 左侧导航）重建的 Qt Widgets 前端。仪表光晕、选中态和控件颜色跟随系统调色板，不强制深色。

- **性能管理**：CPU/GPU 利用率、功耗/温度/风扇；**性能模式**三卡（智能 / 专家 / 系统 → `mode.set smart|manual|system`）+ **智能模式偏好**三按钮（高性能 / 长续航 / 静音 → `style.set performance|battery|quiet`），与 Plasma 小组件同一套设计
- **专家设置**：插电功耗 / 未插电功耗 / 风扇 %（写入 manual profile：stapm/fast、slow、fan_percent）+ 保存 / 还原默认设置
- **Wi-Fi 热点**：开关 + 热点名称/密码 + 应用（`hotspot.start`/`hotspot.stop`，wlan0）
- **键盘**：Fn+F1–F11 功能键说明 + 触摸板开关（`touchpad.set`）
- **虚拟屏幕**：虚拟显示器开关（`vdisplay.set`，Linux 下是 vkms）
- **设置**：关于 + 依赖列表（`deps.get`）

利用率环区分缺测（—）和实测零值。进度条量程为 30 W、100 ℃、7200 RPM；超量程仍显示原始数字。专家设置进入及保存后经 `profiles.get` 独立显示已保存参数，不把超范围读数截断后冒充已保存值。

数据每 2s 刷新（`state.get`/`hotspot.get`/`vdisplay.get`），依赖列表每 10s 刷新；一切经 linghud unix socket，不直接碰硬件。
带系统托盘（显示窗口/退出）与 `linghu.desktop`。

未做/偏差：官方 4 点风扇曲线（EC 只有百分比手动风扇，linghud 仅 fan_percent）；蓝牙键盘页只有说明文案（BlueZ HOGP 未实现）；Sunshine 串流页未接。
