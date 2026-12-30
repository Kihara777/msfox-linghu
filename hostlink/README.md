# hostlink —— 主机互联 · 文件传输（MTP 服务的软件替代）

玲珑的 USB 口没有 device 控制器（UDC），做不了真正的 USB MTP 外设。
这个服务改用 **USB4 host-to-host（thunderbolt0）或受信网络**上的 HTTP 文件共享，
让另一台主机能读写玲珑上的文件。

## 用法

```sh
linghu-hostlinkd --port 8787 --root /var/lib/linghu/hostlink   # 启动服务
linghu-hostlinkd --token                                       # 打印访问 token
linghu-hostlinkd --status                                      # 询问本机状态
```

- 网页：`http://<玲珑地址>:8787/?token=<token>`（自包含 HTML：列表 + 上传 + 下载）
- API：`GET /api/list`、`GET /files/<name>`、`POST /upload?name=…`（原始字节）；
  鉴权用 `?token=` 或请求头 `X-Linghu-Token`
- 探针：`GET /healthz`（无鉴权）
- 上传示例（POST，**不是** `curl -T` 的 PUT）：

  ```sh
  curl --fail-with-body -H "X-Linghu-Token: $TOKEN" \
    --data-binary @file.txt "http://$HOST:$PORT/upload?name=file.txt"
  ```

- 下载示例：`curl -H "X-Linghu-Token: $TOKEN" -o file.txt "http://$HOST:$PORT/files/file.txt"`

## 安全与边界

- token 由服务首次启动生成在 `<root>/token`（0600）。`GET /?token=…` 会换成 HttpOnly 会话 cookie
  后 302 到 `/`——页面与后续请求不再携带 token，日志也不记录查询串。
- 上传上限 8 GiB，先写临时文件再做不会覆盖既有目标的发布（同名时加 ` (1)` 后缀；并发同名上传各自拿到
  不同名字）；文件名只取 basename。
- 目录即 `<root>/files`（默认 `/var/lib/linghu/hostlink/files`）。
- 服务监听 `[::]:<port>`（双栈通配）。**公开模块不带防火墙规则**：要另一台主机访问，部署方需要
  把端口限制在受信接口（例如把 `thunderbolt0` 加进 `networking.firewall.trustedInterfaces`，
  或按接口放行）；不要为了连通把端口全局开放。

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

7 项：healthz、鉴权（无 token/坏 token 401）、上传/列表/下载（含中文名）、重名后缀、`../` 取 basename、
空文件 400、并发同名上传（两边都 200、名字不同、内容各自正确）。
2026-12-30 在 NixOS（Python 3.14）跑通；设备上 `linghu-hostlinkd` active，经 SSH 端口转发
从另一台主机（HarukaX）`curl http://127.0.0.1:18787/...` 上传 `from-host.txt`、列表、下载回显一致。

## USB4 端到端（2026-12-30 更新）

- 物理：玲珑 USB4 ↔ HarukaX USB4，先玲珑侧、再主机侧；XDomain `0-2: host HarukaX`，`thunderbolt0`
  carrier=1 speed=20000；设备侧 udev 固定 `169.254.20.3/16`（主机侧自动 `169.254.20.2/16`）。
- mihomo（TUN 模式）的例外**用 mihomo 自己的规则**：订阅 `tun.route-exclude-address` 含
  `10.0.0.0/8, 100.64.0.0/10, 169.254.0.0/16, 172.16.0.0/12, 192.168.0.0/16, fc00::/7, fe80::/10`
  → mihomo 自生成的 nft 出现 `ip daddr {…} return` / `ip6 daddr {…} return`；
  不再有外挂的 `nft iifname "thunderbolt0" return` 或 `ip rule` 例外。
- 验证（经 `thunderbolt0`）：`http://169.254.20.3:8787/healthz` 200；POST `/upload` → 列表 → 下载回显一致；
  坏 token 401；`ssh kix@169.254.20.3`（经 USB4）→ hostname Linglong；
  IPv6 link-local `http://[fe80::74:1eff:feb8:9fa3%25thunderbolt0]:8787/healthz` 200。
