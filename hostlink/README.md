# hostlink —— 主机互联 · 文件传输（MTP 服务的软件替代）

玲珑的 USB 口没有 device 控制器（UDC），做不了真正的 USB MTP 外设。
这个服务改用 **USB4 host-to-host（thunderbolt0，见 `nixos/system/usb4-host.nix`）或受信网络**
上的 HTTP 文件共享，让另一台主机能读写玲珑上的文件。

## 用法

```sh
linghu-hostlinkd --port 8787 --root /var/lib/linghu/hostlink   # 启动服务
linghu-hostlinkd --token                                       # 打印访问 token
linghu-hostlinkd --status                                      # 询问本机状态
```

- 网页：`http://<玲珑地址>:8787/?token=<token>`（自包含 HTML：列表 + 上传 + 下载）
- API：`GET /api/list?token=…`、`GET /files/<name>?token=…`、`POST /upload?token=…&name=…`（原始字节）
- 探针：`GET /healthz`（无鉴权）
- 直接记：`curl -T file.txt "http://[fe80::…%thunderbolt0]:8787/upload?token=$TOKEN&name=file.txt"`

## 安全与边界

- token 由服务首次启动生成在 `<root>/token`（0644）；服务只经防火墙受信接口（`thunderbolt0`）可达。
- 上传上限 8 GiB，写临时文件后原子落盘；重名自动加 ` (1)` 后缀；文件名只取 basename。
- 目录即 `<root>/files`（默认 `/var/lib/linghu/hostlink/files`）。

## NixOS

`services.linghu.hostlink = true;`（端口 `services.linghu.hostlinkPort`，默认 8787）。
`nixos/system/linghud.nix` 里的 `linghu-hostlinkd` 服务以 root 运行、`StateDirectory = "linghu/hostlink"`。

## 限制

USB4 链路需要 USB4 全功能线直连（先玲珑侧、再主机侧）。链路起来前服务也照常在本机
（127.0.0.1）工作，但另一台主机访问不到。

## 自测

```sh
python3 hostlink/tests/test_hostlinkd.py
```

6 项：healthz、鉴权（无 token/坏 token 401）、上传/列表/下载（含中文名）、重名后缀、`../` 取 basename、空文件 400。
2026-12-30 在 NixOS（Python 3.14）跑通；设备上 `linghu-hostlinkd` active，经 SSH 端口转发
从另一台主机（HarukaX）`curl http://127.0.0.1:18787/...` 上传 `from-host.txt`、列表、下载回显一致。
**USB4 直连（thunderbolt0）端到端尚未验证**——两端当前没有 XDomain。

## USB4 端到端（2026-12-30 12:20）

- 物理：玲珑 USB4 ↔ HarukaX USB4，先玲珑侧、再主机侧；XDomain `0-2: host HarukaX`，`thunderbolt0`
  carrier=1 speed=20000；设备侧 udev 固定 `169.254.20.3/16`（主机侧自动 `169.254.20.2/16`）。
- 障碍：玲珑上的 mihomo（TUN 模式）的 nft 表 `inet mihomo` 把所有 IPv4 TCP redirect 到 37249、
  IPv6 全部 reject（日志 `[TCP] 169.254.20.2 → 169.254.20.3:8787 match Match using…`）。
  已在 `nixos/system/usb4-host.nix` 加声明式修复：`usb4-policy`（ip rule 8900… 走 main）、
  nft `inet mihomo prerouting iifname "thunderbolt0" return`（`mihomo.postStart` 每次重插）、
  udev `thunderbolt0` up + 169.254.20.3/16。
- 验证（经 `thunderbolt0`）：`http://169.254.20.3:8787/healthz` 200；POST `/upload` →
  `usb4-from-host.txt` 35 B；`/api/list` 列出；`/files/...` 回显一致；坏 token 401；
  `ssh kix@169.254.20.3`（经 USB4）→ hostname Linglong。IPv6 link-local 端到端未通：
  主机侧 mihomo `ip -6 rule 9000 unreachable` 把 IPv6 禁了（不在本仓配置里，未改）。
