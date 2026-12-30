# 玲狐 Linghu · 发布前代码评审

> **收录信息（归档）**
>
> - 评审对象：`Kihara777/msfox-linghu` main @ `6cb9b3d4bc991c53d9bb0e812717faddb29e78ba`（短 hash `6cb9b3d`）
> - 对应版本：`0.2.0`（tag `v0.2.0` 指向 `ca65ba1e6f4629171d75a9977b0c61dc7544ebe2`；评审快照在 tag 之后）
> - 评审日期：2026-12-30；评审环境 macOS arm64；评审时无开放 PR（原文标注）
> - 原文提到的复现脚本 `linghu-review-checks.py` 未随报告提供、不在本仓库；原文原样收录
> - 本仓库的逐项验证与修复状态见 `docs/reviews/linghu-review-6cb9b3d-fixes.md`


**建议先修 5 组高优先级问题，再扩大试用。** 优先确保退出托管时能把风扇交还系统、校准不会用无效数据选档、测试模式不会写入硬件。Hostlink 仍在实验阶段，可单独延后开放，直到并发上传不会丢文件。

评审对象为 [Kihara777/msfox-linghu · main @ 6cb9b3d](https://github.com/Kihara777/msfox-linghu/tree/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba)，2026-12-30。评审时没有开放的 PR。以下结论针对该源码快照，不能直接外推到同版本号的 Release 二进制。P1 表示建议在放开对应功能前修复，P2 表示可分批修复。

项目把桌面、Plasma 和 DSH 的硬件写操作集中在 `linghud`，很适合在这里统一处理失败和恢复。已有的 `power.probe` 也提供了可复用的做法，它先保存原值，正常完成和部分失败路径都会调用 [probe_restore](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/linghud/linghud.c#L694-L718)。建议优先把这套行为扩展到校准和模式切换。

## P1 · 先处理的五组问题

### 1. 切回系统后，风扇仍可能停在手动 20%

**模拟复现**　按默认值进入智能低噪音，再切回系统。两次读取模拟后端均为 `manual=1, percent=20`，总写入次数一直是 1。Qt 此时显示「由系统管理」。能确认的是服务没有发出交还指令，真机固件是否会自行接管还要通过 EC 回读确认。

[低噪音默认值](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/linghud/linghud.c#L55-L62) → [mode.set](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/linghud/linghud.c#L1796-L1807) 先改模式 → [apply_policy](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/linghud/linghud.c#L378-L399) 见到 system 直接返回成功。[风扇库](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/liblinghu/src/fan.c#L18-L28) 需要显式写回自动模式。[Qt 的说明](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/qt-app/main.cpp#L2462) 对用户做了更强的承诺。

同一问题出现在校准结束路径。从 system 经 RPC 发起两档校准，再丢弃结果，模拟后端仍保留最后一档 35 W。[完成](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/linghud/linghud.c#L961-L969)只恢复自动风扇，[丢弃](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/linghud/linghud.c#L2017-L2023)只清待确认状态。[服务退出](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/linghud/linghud.c#L2672-L2681)也没有统一恢复步骤。

**建议**　在首次接管前记录可恢复的原值。退出托管时明确释放手动风扇，恢复服务改动过的限值。校准完成、取消、丢弃以及正常停服都走同一条恢复路径。恢复失败时返回可见错误。验收时同时检查命令响应和硬件回读。

### 2. 温度缺失、全部超线或写入失败时，校准仍会给出推荐档

**模拟复现**　以下结果均进入了待用户确认的 `pending` 状态，不代表它们已经写入正式 profile。

| 试验条件 | 当前结果 | 期望 |
| --- | --- | --- |
| 10 W 和 35 W 两档，温度全为 NaN | 最高和平均温度均为 0 °C，高性能推荐 35 W | 没有有效温度，停止并报告缺测 |
| 10 W 和 15 W 两档均为 98 °C | 高性能、低噪音仍选第一档 10 W | 对要求 ≤95 °C 的风格报告无候选 |
| 15 W 写入返回 I/O 错误，模拟后端仍为 35 W | 记录并推荐 15 W | 终止该档，不用请求值冒充测量条件 |

[测量前写入](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/linghud/linghud.c#L939-L945)忽略返回码。[采样](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/linghud/linghud.c#L1043-L1061)跳过 NaN 温度的加法，却仍增加总样本数。[选档](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/linghud/linghud.c#L969-L993)用第 0 档初始化结果，缺少「无合格候选」分支。另有一个相关的界面问题，[Qt 显示的温度上限](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/qt-app/main.cpp#L6036-L6051)并没有在[日常策略](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/linghud/linghud.c#L393-L399)中执行，校准也使用固定的 95 °C。

**建议**　先检查写入及必要的回读，再开始负载。温度、转速、功耗分别统计有效样本，缺测在协议中用 `null`。先过滤再选档，无候选时保留旧配置并给出原因。若温度值只是候选筛选标准，界面应明确注明其作用范围。

### 3. DRYRUN 仍会进入硬件写接口

**模拟复现**　设置 `LINGHUD_DRYRUN=1` 后，通过原 RPC 分支分别调用一次 `tdp.set` 和 `fan.set`。模拟写接口各被调用一次。测试仅记录调用，没有接触设备。

[协议承诺](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/docs/linghud-protocol.md#L71)与[策略层的判断](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/linghud/linghud.c#L393)一致，但[直接风扇控制](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/linghud/linghud.c#L1738-L1745)、[直接功耗设置](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/linghud/linghud.c#L1778-L1787)不经过该判断。[主循环初始化](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/linghud/linghud.c#L2591-L2595)还会尝试打开真实输入设备。

**建议**　启动时按模式选择真实后端或模拟后端，统一覆盖直接 RPC、热键、策略、校准及外部命令。用记录调用的替身断言测试模式下真实后端写入次数为零。修复前不要依赖这个变量在真机隔离写操作。

### 4. 两次同名上传都报告成功，磁盘上只有一份

**内存 HTTP 复现，真实临时文件**　两个线程同时上传不同内容的 `report.txt`，在首次读取请求体时同步。两次响应均为 HTTP 200，返回的名字均为 `report.txt`，目录中只有一个文件，哪份留下取决于完成顺序。连续复测 5 次均只留一份，两个不同的文件内容都曾成为最后留下的那份。

[unique_path](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/hostlink/hostlinkd.py#L73-L82)只检查候选名是否存在。[上传逻辑](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/hostlink/hostlinkd.py#L192-L211)在读请求体之前选名，结束后用 `os.replace` 覆盖目标。[现有重名测试](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/hostlink/tests/test_hostlinkd.py#L98-L104)的两次上传是串行的。

**建议**　先收完临时文件，再用不会替换既有目标的操作发布。在同一文件系统可用硬链接创建目标，遇到 `FileExistsError` 再尝试下一个后缀，最后清理临时文件。验收要求两个成功响应返回不同名称、两个文件内容各自正确，且列表中不出现上传中的文件。

### 5. 通用状态会把热点密码带进助手上下文，服务组也与安装意图不一致

**源码追踪及 Nix 求值**　[热点启动](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/linghud/linghud.c#L2308-L2329)后服务保留上次密码以便快捷键复用。[state.get](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/linghud/linghud.c#L1719-L1733)直接返回 `hotspot.psk`，关闭热点也没有清除这个字段。[PC 助手](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/qt-app/main.cpp#L3788-L3793)把整个结果放进系统提示。[device_state 工具](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/qt-app/main.cpp#L4402-L4404)也会返回完整内容，工具结果[进入对话](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/qt-app/main.cpp#L5019-L5033)且在成功回答后[写入历史](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/qt-app/main.cpp#L5053-L5056)。这是本地数据流，未观察或推断有外发行为。

另外，Nix 模块[创建专用组](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/nixos/system/linghud.nix#L140-L143)并把指定用户加入 `linghu`，实际[服务环境](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/nixos/system/linghud.nix#L285-L295)却写死 `LINGHUD_GROUP=users`，服务[按该组设置 0660](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/linghud/linghud.c#L2549-L2555)。在多用户机器上，授权范围取决于 `users` 组成员。当前默认助手服务[没有指定独立运行用户](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/nixos/system/linghud.nix#L237-L247)。

**建议**　从通用状态移除 PSK，确需显示时通过单独授权的操作按需读取。助手和 DSH 对状态字段使用允许列表。统一 socket 属组与专用组，给助手配置独立低权限账户。用虚构凭据断言状态、提示、工具返回和持久化会话均不含该值，再用两个本地测试账户检验权限边界。

## P2 · 控制链路和安装

| 位置 | 观察与用户影响 | 建议及回归检查 |
| --- | --- | --- |
| [模式与风格切换](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/linghud/linghud.c#L1796-L1821) · [Qt](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/qt-app/main.cpp#L6280-L6289) | **模拟复现**　让 TDP 写入返回 `LL_ERR_IO`，内部 `last_apply_rc=-3`，`mode.set` 却保存并返回 `ok:true`。界面只判断 `ok`。 | 区分「保存期望值」和「已应用」。写入失败应明确返回失败或部分成功，保留可读回的生效状态，覆盖 TDP 和风扇分别失败的情况。 |
| [专家页读写](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/qt-app/main.cpp#L2631-L2697) · [手动策略](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/linghud/linghud.c#L382-L396) | **源码及模拟复现**　插电 28 W、未插电 12 W 被存成 STAPM/Fast/Slow = 28/28/12 W，切换供电后下发值完全相同。这三个参数在 [ryzenadj 调用](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/liblinghu/src/tdp.c#L24-L28)中同时生效。点「还原默认」还会把默认 Fast 从 34 W 改为 28 W。 | 如果提供 AC/DC 两档，应分别保存、按供电选择。若沿用一个手动档，就展示三项真实参数。确认只改风扇再保存不会改变 Fast。 |
| [刷新定时器](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/qt-app/main.cpp#L6457-L6465) · [表单回填](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/qt-app/main.cpp#L6017-L6023) | **静态**　每 2 秒调用 `readProfile()` 回填正在编辑的控件。改完未保存的值等一轮刷新，输入会被旧值覆盖。「立即应用」直接应用守护进程已保存的值。 | 对未保存的编辑设置 dirty 标志，仅在进入、保存成功或用户主动重载时回填。点击立即应用时提交当前输入或明确提示先保存。 |
| [GPU 验证](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/linghud/linghud.c#L2182-L2202) · [两步写入](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/linghud/linghud.c#L813-L833) | **模拟复现**　找不到 ffmpeg 时，已经调用一次 GPU 配置应用，再返回错误。第二步写 GTT 失败时，第一步性能级别也没有回滚。 | 在写入前检查依赖，保留原值，失败后恢复并报告。模拟缺少 ffmpeg 时应有零次配置写入。 |
| [llctl](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/linghud/llctl.c#L29-L34) · [现有测试](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/linghud/tests/test.sh#L18-L23) | **截获写入字节**　按测试传入参数对象时发出 `{"id":1,"method":"mode.set",{"mode":"smart"}}`。标准 JSON 解析器拒绝，服务端[按字符串查字段](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/linghud/linghud.c#L1068-L1091)掩盖了问题。 | 使用 JSON 库把参数对象合并到顶层，保留 id、method。测试同时检查发送字节可解析以及业务响应，覆盖含引号、空格和反斜线的字符串。 |
| [服务读写](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/linghud/linghud.c#L2636-L2650) · [Qt 接收](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/qt-app/main.cpp#L361-L376) | **模拟分帧复现**　一次 read 返回两条 `mode.get` 只收到第一条响应。将一条请求在 method 中间分两次 read，收到两条 `missing method`。Qt 也在首次可读时就解析。 | 每个连接维护缓冲区，循环消费完整行，保留尾部半行。响应端处理短写，Qt 等到整行再解析。将分段、合并及超长请求加入协议测试。 |
| [热点状态保存](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/linghud/linghud.c#L342-L356) · [加载](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/linghud/linghud.c#L313-L332) | **模拟复现**　`My Home WiFi` 重载为 `My`。读取值用 `%127s`，遇空格就停，Fn+F2 重启热点时会复用错误名称。 | 用结构化格式或只按首个等号分割并转义，保留有效空格。用包含中文、空格和等号的 SSID 做往返测试。 |
| [安装指南](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/docs/install.md#L10-L28) · [DSH 示例](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/dsh-plugin/index.js#L608-L614) | **Nix 求值复现**　文档只传 inputs 时出现 `attribute 'hostUser' missing`。DSH 在模块内部写 `specialArgs.hostUser`，出现 `The option specialArgs does not exist`。 | 两处都改用 [README 的外层写法](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/README.md#L52-L65)，或提供显式模块选项。将三份示例都纳入 Nix 求值测试。README 示例关闭助手后，独立的 [webSearch](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/nixos/system/linghud.nix#L91-L95) 仍默认启动 SearXNG，精简安装可显式关闭。 |

## P2 · 最新的文件传输、会话和模型页

### Hostlink 的连接信息需要统一

- **端口和地址**　[Nix](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/nixos/system/linghud.nix#L214-L223) 支持改端口，[Qt](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/qt-app/main.cpp#L3516-L3564) 固定探测并拼接 8787，只枚举 IPv6。[最新实测记录](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/hostlink/README.md#L47-L59)恰好只跑通了 IPv4。[复制链接](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/qt-app/main.cpp#L3572-L3580)复制的是 127.0.0.1，发给另一台机器会指向对方自己。建议统一从运行配置获取端口，分别提供「打开本机」和「复制给对端」，覆盖仅有 IPv4、双栈及自定义端口。
- **监听与配置**　[监听实现](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/hostlink/hostlinkd.py#L258-L271)使用通配地址。开启 Hostlink 后，公开模块没有添加按接口放行的规则，[文档所引用的 usb4-host.nix](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/hostlink/README.md#L49-L55) 也不在这个快照里。可达性由宿主配置决定。请把所需网络配置纳入公开模块，或清楚列为部署前提。不要为了解决连通性而直接全局开放端口。
- **访问令牌**　[令牌文件](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/hostlink/hostlinkd.py#L43-L55)创建后设为 0644，[网页](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/hostlink/hostlinkd.py#L231-L246)把令牌放在 URL 中，[日志](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/hostlink/hostlinkd.py#L100-L101)记录请求行。离线测试确认临时令牌出现在日志里。建议限制文件读者，接口使用已有的请求头支持，网页采用一次性兑换会话，并在记录请求时去掉查询参数。验收时只使用临时测试令牌。
- **上传示例**　[文档](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/hostlink/README.md#L15-L18)里的 [curl -T](https://github.com/curl/curl/blob/master/docs/cmdline-opts/upload-file.md) 对 HTTP 使用 PUT，现有处理器仅支持 POST，内存请求得到 501。示例可改为 `curl --fail-with-body -H "X-Linghu-Token: $TOKEN" --data-binary @file.txt "http://$HOST:$PORT/upload?name=file.txt"`。

### 桌面端有四个可独立回归的状态问题

| 操作 | 代码路径与预期修正 |
| --- | --- |
| 归档当前有消息的会话 | [归档](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/qt-app/main.cpp#L5701-L5709)先写 archived=true，再调用 [newSession](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/qt-app/main.cpp#L4331-L4335)。它再次调用 [saveSession](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/qt-app/main.cpp#L4170-L4185) 截断重写同一文件，丢失 archived 字段。建议先保存消息，再原子更新归档标志并切换，不要回写旧会话。验证重启后只出现在「已归档」。 |
| 取消勾选「禁用视觉塔」 | 默认值为 [true](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/assistant/models-catalog.json#L144-L155)，[视觉文件](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/assistant/models-catalog.json#L283-L292)初次刷新被隐藏。[刷新逻辑](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/qt-app/local-models-page.cpp#L369-L409)仅隐藏非活动行，未重新显示活动行，缺文件检查却开始计入视觉塔。改为每次执行 `ar.w->setVisible(active)`，以 IQ1_S、MTP 和 ngram 均关闭为例测试反复切换。 |
| 官方预设下载成功后点「应用」 | [初始化](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/qt-app/main.cpp#L5238-L5268)先禁用按钮，仅在检测到成品时启用。[下载完成](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/qt-app/main.cpp#L5325-L5346)只改状态文本和模型列表，未重算该行。成功发布文件后再调一次 `refreshState()`，确保无需重开页面。 |
| 配置了 assistantArgs 后切回官方预设 | [启动脚本](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/nixos/system/linghud.nix#L18-L36)优先使用运行时参数，其次声明式参数，最后才是 router。[界面](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/qt-app/main.cpp#L5275-L5292)只检查 active 和未设置运行时覆盖，可能把声明式直启误报为 router。请区分「恢复声明式默认」和「切到 router」，核对实际运行参数及模型列表后再提示成功。 |

## 性能上优先改采样路径

[Qt 刷新](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/qt-app/main.cpp#L5998-L6007)在 GUI 线程同步请求 `state.get` 和 [gpu.get](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/qt-app/main.cpp#L6108-L6114)。[前者](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/linghud/linghud.c#L1696-L1704)采样一次，后者在智能模式下会先[判断供电](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/linghud/linghud.c#L861-L872)再[单独采样](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/linghud/linghud.c#L2096-L2102)。每次 [ll_sensors_read](https://github.com/Kihara777/msfox-linghu/blob/6cb9b3d4bc991c53d9bb0e812717faddb29e78ba/liblinghu/src/sensors.c#L83-L95) 都固定睡眠 200 ms。按调用次数推算，仅这三次采样在一轮刷新里就包含约 600 ms 等待，尚未计入外部命令。这是静态估算，未在设备上测量。

建议让守护进程定时更新带时间戳的快照，状态查询和订阅共享它，Qt 改为异步收取。用单个 Qt 客户端和同时开启 Plasma 的场景分别记录 RPC 延迟、快照年龄及界面最长停顿。校准采样仍应按自己的时间窗取有效数据。

## 验证范围与复现

在源码快照的根目录运行配套脚本，使用 Python 3.10+ 与支持 GNU C11 的 cc。无需 root 或设备。

```sh
python3 /path/to/linghu-review-checks.py .
```

脚本校验所用 5 个源文件的摘要，从指定版本抽取原 C 函数及 RPC 分支，替换硬件、时钟、负载和传输层，临时编译执行。Hostlink 使用原请求处理器和临时目录。**退出码 0 表示复现了当前快照的 16 个观察结果**，修复后应将对应断言改成期望行为，并迁移到项目测试中。脚本不能直接用于任意改版。

| 已执行 | 结果 |
| --- | --- |
| liblinghu 原有 unit.c，单独编译所需源码 | 0 个失败 |
| 蓝牙键盘 HID、状态机、转发 | 19 项通过 |
| 蓝牙协议、Hostlink 原有测试方法 | 分别有 7 项和 6 项通过，使用内存适配器替换 socket |
| 离线复现脚本 | 16 个观察结果全部复现，其中多个属于同一根因 |
| Nix 与 DSH | 12 个 Nix 文件语法检查通过。用本地 nixpkgs 26.11 对目标 x86_64-linux 做选项求值，复现上述两份示例错误。DSH 入口通过 Node 语法检查。 |

**限制**　环境为 macOS arm64，禁止绑定测试 socket。使用 GitHub 获取固定提交的源码并按 Git blob 校验。本机可用的 nixpkgs 与 flake.lock 的完整内容哈希不同，其中 lib/modules.nix 与锁定版本内容一致。没有完整构建 NixOS、Qt、AppImage，也没有在真机上测试 EC、GPU、蓝牙、USB4、模型推理或运行完整 DSH。桌面端交互问题均标为源码推断或按代码路径给出验收操作。评审不涉及修改仓库或提交公开评论。
