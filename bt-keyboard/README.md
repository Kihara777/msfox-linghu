# bt-keyboard —— 玲珑当蓝牙键盘（BLE HOGP 外设）

让玲珑（Linglong Host，Intel AX210 + BlueZ 5.87）作为一个 **BLE HID 键盘外设**被手机 /
电脑发现、配对并发送按键。含守护进程、命令行控制端、离线测试与 Nix 打包。

## 为什么是 BLE HOGP，不是经典 RFCOMM HID（2026-12-27 实测结论）

- 经典 HID 走不通：BlueZ 内置的 `input` 插件（host 角色）已经注册了 HID UUID
  `0x1124` 并监听 L2CAP PSM `0x11`/`0x13`。再用 `ProfileManager1.RegisterProfile`
  注册 `0x1124` 会报 `UUID already registered`，自己 `bind()` 那两个 PSM 会
  `EADDRINUSE`。
- LE HOGP 可用：设备上 `org.bluez.GattManager1` 可用（实测调用进入
  `gatt-database.c`，注册 GATT 应用 + `LEAdvertisingManager1` 广告成功），且
  不需要改 bluetoothd 启动参数、不需要禁用 input 插件。
- 对端兼容性：Android / iOS / Windows / BlueZ（`hog` 插件）都支持 HOGP。

## 目录

```
bt-keyboard/
  default.nix          # 打包：$out/bin/linghu-btkbd、$out/bin/linghu-btkbdctl、systemd unit
  btkbd/
    state.py           # 纯状态机（off / listening / connected，超时）——可离线单测
    hid.py             # HID 报告描述符、键名→usage、8 字节报告编码
    gatt.py            # BlueZ GATT 对象（HID Service 0x1812 + Device Information 0x180A）+ LE 广告对象
    ble.py             # BLE HOGP 后端：D-Bus 注册 GATT app / 广告 / 配对 agent，监听连接
    server.py          # Unix socket JSON-lines 服务 + 状态机驱动 + --fake 假后端
    cli.py             # linghu-btkbdctl
    __main__.py        # python -m btkbd
  tests/
    test_state.py      # 状态机转换与超时
    test_hid.py        # 键名映射/报告编码
    test_socket.py     # 真实 Unix socket 的 JSON 协议（--fake 模式，起子进程）
    run.sh             # 离线 smoke 入口
```

## 构建与测试

宿主（NixOS，已带 nix）：

```sh
cd projects/msfox-linghu
nix build --impure --expr '
  let f = builtins.getFlake "path:~/Kitsunome/projects/msfox-linghu";
      pkgs = f.inputs.nixpkgs.legacyPackages.x86_64-linux;
  in pkgs.callPackage ~/Kitsunome/projects/msfox-linghu/bt-keyboard {}' \
  --no-link --print-out-paths
```
构建阶段会跑内建离线测试（`doCheck = true`，18 个用例：状态机 7 + HID 4 + socket 7）。
离线单测不需要蓝牙/BlueZ：

```sh
nix shell nixpkgs#python3 --command bash bt-keyboard/tests/run.sh
```

### 把产物送到设备

设备上 kix 不是 Nix `trusted-users`，普通 `nix copy` 会被签名校验拒绝
（`lacks a signature by a trusted key`）；用：

```sh
export NIX_SSHOPTS="-i ~/.ssh/linglong -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null"
nix copy --no-check-sigs --to ssh-ng://<user>@<device-ip> /nix/store/<hash>-linghu-btkbd-0.2.0
```

设备上没有 `python3`；产物自带解释器闭包（`python3.withPackages [ dbus-next ]`），
经 nix copy 后直接执行 `/nix/store/.../bin/linghu-btkbd` 即可。

## 运行

需要 **root**（BlueZ 的 `GattManager1` / `AgentManager1` D-Bus 策略，以及 BlueZ 服务端
权限）。不需要 CAP_NET_ADMIN 或改 bluetoothd 配置。

```sh
sudo /nix/store/.../bin/linghu-btkbd --socket /run/linghu-btkbd.sock --listen-timeout 60
```

参数：`--socket PATH`（默认 `/run/linghu-btkbd.sock`）、`--listen-timeout 60`、
`--fake`（不碰蓝牙，只跑状态机/socket，测试用）、`--adapter /org/bluez/hci0`（默认
自动发现第一个 Adapter1）、`-v`。

daemon 启动后创建 Unix socket，权限 `0660 root:linglong`（kix 在 `linglong` 组，可直接
用 CLI；linghud 以 root 运行也能访问）。

### CLI

```sh
linghu-btkbdctl status
linghu-btkbdctl start              # → listening（60s 后自动回 off）
linghu-btkbdctl allow-through      # 仅 connected 有效：切换 allow_through（toggle）
linghu-btkbdctl stop               # 任意状态 → off（会断开当前连接、停止广告）
linghu-btkbdctl send-key a
linghu-btkbdctl send-key b --modifier ctrl
linghu-btkbdctl send-key enter --hold-ms 30
linghu-btkbdctl --socket /tmp/x.sock --json status
```

### Unix socket 协议（linghud 接入点）

`/run/linghu-btkbd.sock`，**JSON lines，一行一请求一行一响应**：

```json
{"id": 1, "method": "status"}
{"id": 1, "ok": true, "result": {"state": "off", "device": null, "remaining_s": 0, "allow_through": false}}
{"id": 2, "method": "start"}
{"id": 3, "method": "stop"}
{"id": 4, "method": "allow_through"}
```

响应固定：`{"id": <原样回显>, "ok": true, "result": {...}}` 或
`{"id": .., "ok": false, "error": "..."}`。

- `status`：`state` ∈ `"off"|"listening"|"connected"`；`device` 为对端地址（或 null）；
  `remaining_s` 仅 listening 时非 0（向上取整）；另有 `allow_through` 布尔。
- `start`：off → listening（已 listening/connected 幂等）。
- `stop`：任意状态 → off（断开连接、注销 LE 广告；GATT 应用保持注册以免主机 GATT
  缓存句柄失效）。
- `allow_through`：仅 connected 有效，**toggle**（对应 Windows 的
  `ChangeKeyboardMouseHookAllowThroughMode()`）；非 connected 返回
  `{"ok":false,"error":"not connected"}`。
- 扩展（PoC 验证用）：`send_key`（`params: {"key":"a","modifiers":["ctrl"],"hold_ms":15}`）、
  `send_report`（`params: {"modifiers":1,"keys":["b","c"]}`）；`--fake` 下还接受
  `simulate_connect {"device":"AA:BB:..."}` 与 `simulate_disconnect`。

### 状态机

```
off --start--> listening --(对端连接)--> connected
                 |  ^                        |
                 |  +----(对端断开)----------+
                 +--(60s 超时)--> off
任意 --stop--> off
```

断开后回到 listening 并重新计时 60s。`allow_through` 在断开/stop 时归零。

### Fn+F3 / linghud 接入建议（需主代理做，本目录未改这些文件）

`flake.nix` 增加：
```nix
bt-keyboard = pkgs.callPackage ./bt-keyboard { };
```
`nixos/system/linghud.nix`（或新模块）增加：
```nix
systemd.services.linghu-btkbd = {
  description = "Linglong Bluetooth keyboard (BLE HOGP) daemon";
  wantedBy = [ "multi-user.target" ];
  after = [ "bluetooth.service" ];
  serviceConfig = {
    ExecStart = "${btKeyboard}/bin/linghu-btkbd --listen-timeout 60";
    Restart = "on-failure";
    RestartSec = 2;
  };
};
```
`default.nix` 里也装了同样的 unit（`$out/lib/systemd/system/linghu-btkbd.service`），
也可通过 `systemd.packages = [ btKeyboard ]` 引入；两种方式二选一。

linghud 的 Fn+F3 处理：连接 `/run/linghu-btkbd.sock` 读 `status`：
- `off` → 发 `start`
- `listening` → 发 `stop`
- `connected` → 发 `allow_through`

（LED2 指示由 linghud 的 EC 0x4A1 负责；本 daemon 只负责蓝牙键盘这一面。）

## 设备上实测（2026-12-27）

在玲珑 <device-ip> 上（daemon 经 `systemd-run` 临时运行，测完已清理）：

- `linghu-btkbdctl start` → `state: listening, remaining_s: 60`；daemon 日志
  `BLE HOGP 已就绪：GATT 应用已注册、LE 广告已开始`；
  `bluetoothctl show` 的 `Advertising Features: ActiveInstances: 0x01 (1)`。
- 用宿主 HarukaX（MT7925，私有 D-Bus + 临时 `bluetoothd -E`，未改宿主配置）当对端：
  - `btmgmt find -l` 发现 `28:A4:4A:EE:24:28 type LE Public`，`name Linglong`，
    AD flags `0x06`；
  - `bluetoothctl` 发现 `Appearance: 0x03c1 (961)`、`Icon: input-keyboard`、
    `UUID: Human Interface Device (00001812-...)`；
  - `pair` + `yes` → `Pairing successful`；`connect` → `Connected: yes`；
  - 宿主内核生成 uhid 键盘：`N: Name="Linglong"`、
    `S: Sysfs=/devices/virtual/misc/uhid/0005:1D6B:0246.0021/input/input55`、
    `H: Handlers=sysrq kbd leds event2`；
  - 设备 `send-key z` / `send-key 7 --modifier shift` / `send-key q` / `send-key w` 后，
    宿主 `/dev/input/event2` 收到 `EV_KEY code=44 (KEY_Z)`、`code=42 (KEY_LEFTSHIFT)`、
    `code=8 (KEY_7)`、`code=16 (KEY_Q)`、`code=17 (KEY_W)` 的按下+释放；
  - `allow-through` 在 connected 下 toggle `true ↔ false` 正常；
  - `stop`（connected 下）→ `state: off`，宿主 `Connected: no`；`start` → 宿主直接重连成功
    （不重新配对），再次 `send-key w` 宿主收到 `KEY_W`。
- 以普通用户（kix，linglong 组）直接运行 `linghu-btkbdctl status` 成功（socket
  权限 `srw-rw---- root linglong`）。

## 已知限制 / 未验证项

- **只做键盘**：8 字节报告（modifier + 6 键 + LED 输出）；鼠标（Appearance/服务子类
  0x80、相对移动报告）未实现。
- **allow_through 目前只是状态位**：没有本机键盘转发、也没有 grab 本地输入，所以
  它不会改变按键行为（PoC 只负责向对端发 HID 报告）。如果后续做本机键盘转发，
  allow_through 决定是否放行本地。
- **未在手机上实测**：端到端验证用的是宿主 Linux（BlueZ hog 插件 + uhid 键盘）；
  Android/Windows/iOS 未由我验证（HOGP 标准服务，预期可用）。要她用手机试。
- **GATT 缓存 / daemon 重启**：GATT 应用只在 daemon 生命周期内注册一次（stop 不注销），
  因此 stop/start 期间主机的 GATT 句柄保持稳定（已实测重连成功）。但若 **daemon
  进程重启**，句柄会变，已配对主机若缓存了旧 GATT 表可能报 `Invalid handle`——实测在
  主机端 `remove` 设备后重新配对即恢复；建议 daemon 由 systemd 常驻。
- **配对**：设备端 agent 是 `NoInputNoOutput`（Just Works）。对端（如 Linux
  bluetoothctl 交互式）配对时需要确认；宿主端用 `--agent NoInputNoOutput` 或输入 `yes`。
- **超时语义**：connected 期间不计时；断开回到 listening 重新计时 60s。
- **设备上 systemd 单元未安装进系统配置**：本次用 `systemd-run` 临时 unit 实测；留下的
  systemd unit 文件在包内，由主代理按上面的片段接入 NixOS。
- **未测**：设备休眠/挂起后的行为、长时间连接稳定性、多主机切换。
- **NixOS 构建**：宿主 nixpkgs 的 python3 3.14 + dbus-next 0.2.3；构建时 `doCheck`
  已跑完测试。

## 待主代理同步的文档点

- `docs/` 若记述 Fn+F3 / 蓝牙键盘模式，请把「Linux 侧实现 = BLE HOGP（本目录）」、
  socket `/run/linghu-btkbd.sock` 协议与上面 Fn+F3 状态映射补进去。
- `README.md` / `ROADMAP.md` 的组件列表可加 `bt-keyboard`（可选、默认不 enable）。
- `nixos/system/linghud.nix` 增加 `linghu-btkbd` 服务与 `services.linghu.btKeyboard`
  开关（可选）。


## 本机键盘转发（2026-12-27 加）

`btkbd/forward.py`：connected 且 `allow_through=false` 时，daemon 以 root 打开本机键盘 evdev（`/sys/class/input/event*/device/name` 含 keyboard / AT Translated，排除 Linglong/Linghu），
`EVIOCGRAB` 抓取（本机不再收到这些键），把 EV_KEY 事件翻成 HID usage（8 位修饰键 + 6 键 rollover）经后端 send_report 发给对端。
`allow_through=true`（Fn+F3 在 connected 下切换）→ 放开抓取、停止转发，本机键盘恢复本地输入；断开蓝牙 / stop / 超时也会停止并放开。
环境变量 `LINGHU_BTKBD_FORWARD=0` 可关闭转发（默认开启，fake 模式不启用）。`status` 里有 `forwarding` 字段。
离线单测 `tests/test_forward.py`（8 例）；未知键、重复事件忽略；鼠标/滚轮未实现。
