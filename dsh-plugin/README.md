# dsh-plugin — 玲狐（Linghu）DSH 插件

通过共享的 `linghud` 守护进程控制口袋玲珑（Linglong Host）。工具与 `linghu-qt` 页面一一对应，
分**信息收集展示 / 功能配置 / 运行测试**三类，外加「玲狐小姐」本地助手、连接管理与内嵌技能。

| 工具 | 做什么 |
|---|---|
| `linghu_info` | 读：state / sensors / sysinfo / deps / mode / profiles / tdp / gpu / vdisplay / sunshine / hotspot / btkeyboard / touchpad / events |
| `linghu_config` | 改：mode.set / style.set / profile.set / tdp.set / fan.set / led.set / touchpad.set / vdisplay.set / hotspot.start|stop / btkeyboard.set / gpu.set|apply / policy.apply / events.set |
| `linghu_test` | 测：doctor / calibrate.* / gpu.verify* / power.probe* / events.simulate |
| `linghu_assistant` | 玲狐小姐：本地 llama-server（OpenAI 兼容）：health / models / chat |
| `linghu_connect` | 玲珑检测 + 连接：本机 unix socket / 远程 TCP / 远程 ssh 隧道 / USB4 host-to-host（写 `~/.config/linghu/connection.json`） |
| `linghu_install` | 安装说明（nixos / appimage / generic；不改系统） |
| `linghu` | 底层通用方法调用（向下兼容） |

内嵌技能 `linghu`（`skills/linghu/SKILL.md`）：连接配置、参数、与 qt 页面对照、依赖缺失处理。

## 安装

- NixKits 插件索引：`dsh-linghu`（`git` 源，指向本仓库 `dsh-plugin/`）。
- 本地开发：见仓库 `docs/install.md`「DSH 插件」节；关键是插件目录里要有 `@deepseek-ai/dsh-tools` 可达（profile 的 node_modules）。

## 连接

- 本机：linghud 的 unix socket（`/run/linghud.sock`，或 `LINGHUD_SOCKET`）。
- 远程 TCP：`LINGHUD_ADDR=host:port`（对端 `LINGHUD_TCP=host:port`，NixOS：`services.linghu.testTcp`）。
- 远程 ssh：`linghu_connect action="set" transport="ssh" host=… user=… [identityFile=…]` —— 插件起 `ssh -N -L <本地 socket>:/run/linghud.sock`。
- USB4 host-to-host：`linghu_connect action="set" transport="usb4" [user=…] [identityFile=…]` —— 默认对端 169.254.20.3（本机是玲珑时 169.254.20.2），同样经 ssh 隧道。

## 测试

```sh
DSH_NODE_MODULES=<dsh 的 node_modules> node tests/smoke.mjs
```

用 mock linghud（unix socket JSON-line）验证：工具注册、三类工具、连接配置、内嵌技能、断连明确报错。
