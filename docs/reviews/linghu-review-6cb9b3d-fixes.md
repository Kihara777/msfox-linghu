# linghu-review-6cb9b3d 的验证与修复状态

> 评审原文：[linghu-review-6cb9b3d.md](linghu-review-6cb9b3d.md)（对象：`Kihara777/msfox-linghu` main @ `6cb9b3d4bc991c53d9bb0e812717faddb29e78ba`，版本 0.2.0）。
> 本文件记录 2026-12-31 对每条的核对结果、修复 commit 与仍未做的部分。

## 已修（P1）

| 评审条目 | 状态 | 修复 commit | 说明 |
| --- | --- | --- | --- |
| P1-1 切回系统/校准结束/停服时交还风扇与 TDP | 已修 | `1156f13` | `reclaim_record`/`reclaim_release`：启动与首次接管前记录原值；`apply_policy(system)`、`calib_finish`、`calibrate.cancel`、`calibrate.discard`、正常停服统一恢复（手动风扇交还 + TDP 写回）；恢复失败时 `mode.set`/`style.set` 返回 `ok:false` |
| P1-2 校准用无效数据选档 | 已修 | `1156f13` | `calib_apply_step` 返回写入结果，失败则该档无效不参与选档；温度/风扇/功耗分别计数，缺测时协议输出 `null`；无合格候选或全无温度时保留旧配置并给出 `error`；按各风格的 `temp_limit` 选档（不再固定 95 ℃） |
| P1-3 DRYRUN 仍写硬件 | 已修 | `1156f13` | 新增 `hw_*` 模拟层（tdp/fan/led/touchpad/hotspot/vdisplay/events_open），所有写调用走它；DRYRUN 下不打开真实输入设备 |
| P1-4 并发同名上传丢文件 | 已修 | `8cc8851` | 收完临时文件后用 `os.link` 发布（不覆盖既有目标，`FileExistsError` 换后缀）；新增 `test_07_concurrent_same_name`（7 项 unittest 通过） |
| P1-5 state.get 带热点密码；socket 组不一致 | 部分修 | `1156f13`、`0ceaff1`、`490014d` | `state.get` 不再含 `hotspot.psk`，新增 `hotspot.psk` 按需读取（Qt F2 详情用）；`LINGHUD_GROUP=linghu`。**未做**：助手独立低权限账户、助手/DSH 字段允许列表 |

## 已修（P2 · 控制链路与安装）

| 评审条目 | 状态 | 修复 commit | 说明 |
| --- | --- | --- | --- |
| mode/style 写入失败仍 ok | 已修 | `34473a9` | `apply_policy` 的 rc 透传：失败时 `ok:false` + 错误文本（模式/风格期望值仍保存），`state.get.policy.last_apply_rc` 保留生效读数 |
| 专家页 AC/DC 两档被压成 STAPM/Fast/Slow | 已修 | `0e980cc` | 专家页改为 STAPM / Fast / Slow 三项真实参数；「还原默认」= 28/34/30 W；只改风扇保存不再改 Fast |
| 2 秒刷新覆盖未保存编辑 | 已修 | `0e980cc` | `expertDirty` + `QSignalBlocker`；有未保存改动时不回填；「立即应用」遇到 dirty 明确提示先保存 |
| GPU 验证先写后查依赖、第二步失败不回滚 | 已修 | `34473a9` | ffmpeg 检查移到 `gpu_apply_conf` 之前；GTT 写入失败时把性能级别恢复原值 |
| llctl 拼出非法 JSON | 已修 | `34473a9` | 参数对象剥括号合并到顶层（保留 id/method），`{}` 与含引号/空格/反斜线的参数均可解析 |
| 服务端一次 read 只处理一行/半行 | 已修 | `34473a9`、`0e980cc` | linghud 每连接 `inbuf` 循环消费完整行、保留尾部半行、处理短写；Qt `callDaemon` 等整行再解析。已用手工脚本验证两行合并与半行拆分 |
| 热点 SSID 含空格被截断 | 已修 | `34473a9` | `load_state` 按首个 `=` 切分并保留值内空格 |
| install/DSH 示例求值失败；webSearch 默认 | 已修 | `6c7a748` | `docs/install{,.en,.ja,.pcn}.md` 与 `dsh-plugin` snippet 改为 `nixpkgs.lib.nixosSystem{ specialArgs = { hostUser = ...; }; ... }` 外层写法；README 四语示例加 `webSearch = false`。**未做**：把示例纳入 Nix 求值测试 |

## 已修（P2 · hostlink / 桌面状态）

| 评审条目 | 状态 | 修复 commit | 说明 |
| --- | --- | --- | --- |
| hostlink 端口写死、只枚举 IPv6、复制 127.0.0.1 | 已修 | `0e980cc`、`6c7a748` | Nix 写 `/etc/linghu/hostlink.json`（端口），Qt 读它并探测；thunderbolt0 优先 IPv4、其次 IPv6 link-local；按钮分「打开本机页面」「复制本机链接」「复制给对端」 |
| hostlink 监听与防火墙 | 文档说明 | `6c7a748` | 公开模块不加防火墙规则，README 明确列为部署前提（把端口限制在受信接口，不全局开放） |
| 令牌 0644 / URL / 日志带 token | 已修 | `8cc8851` | 令牌文件 0600；`GET /?token=…` 换 HttpOnly 会话 cookie 后 302；页面与后续请求不再带 token；日志不记查询串 |
| 上传示例用 curl -T（PUT） | 已修 | `6c7a748` | README 改为 `curl -H "X-Linghu-Token: …" --data-binary @file` 的 POST 示例 |
| 归档当前会话丢 archived | 已修 | `0e980cc` | 先 `newSession()`（保存并切换）再对目标文件原子写 `archived=true` |
| 取消「禁用视觉塔」后活动行不回来 | 已修 | `0e980cc` | `local-models-page.cpp`：每次 `ar.w->setVisible(active)` |
| 官方预设下载后「应用」仍禁用 | 已修 | `0e980cc` | 下载成功分支补 `refreshState()` |
| assistantArgs 下切预设误报 router | 已修 | `0e980cc` | 以 `running_args` 是否含 `models-preset` 判断 router；声明式直启另给提示 |

## 未做 / 未验

- **性能**：已修 — linghud 状态快照（`d69a80c`，实测 `state.get` 10–14 ms）+ Qt 异步收取（`ea6d5b6`：QThreadPool 后台取 9 个 RPC，主线程 `applyRefresh`，busy 防重入；`nix build #linghu-qt` 通过）。
- **字段允许列表**：已修（`2d3c4f2`）。
- **Nix 求值测试**：已做（`e10e78a`：`tests/nix-eval-examples.py` 对 README / docs/install.md / dsh-plugin 的 NIXOS_SNIPPET 三份示例求值，3/3；install 与 DSH 示例补 `system` 行、DSH 注释 `//` → `#`）。
- **助手独立低权限账户**：按狐莉指示不做（无视）。
- **真机验证**：2026-12-31 09:26 设备不可达（LAN ping 无响应、`thunderbolt0` 不存在），EC 回读 / GPU / 蓝牙 / USB4 未复跑。
- 评审原文提到的 `linghu-review-checks.py` 未随报告提供，本轮没有运行该脚本。
