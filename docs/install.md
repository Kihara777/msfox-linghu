# 安装指南

中文 | [English](install.en.md) | [日本語](install.ja.md) | [偽中国語](install.pcn.md)

## NixOS（声明式）

1. 把本仓库加为 flake input（或 `path:/path/to/msfox-linghu`）
2. 在系统配置里引入模块并打开可选组件：

```nix
nixpkgs.lib.nixosSystem {
  system = "x86_64-linux";
  specialArgs = { hostUser = "alice"; };  # 本机登录名（模块参数，不是 NixOS 选项）
  modules = [
    inputs.linghu.nixosModules.linghu
    ({ config, ... }: {
      services.linghu = {
        enable = true;     # linghud 服务 + linglong 组 + <user> 入组
        # qtApp 同捆 Plasma 6 小组件（无独立 plasmoid 开关）
        qtApp = true;      # linghu-qt 控制面板（带托盘图标 + .desktop）
        autostart = false; # 登录后自启动 linghu-qt 到托盘
        btKeyboard = false; # 蓝牙键盘（BLE HOGP 外设）服务 linghu-btkbd（Fn+F3 控制；需 bluetoothd）
        webSearch = true;  # 同捆本机 SearXNG（127.0.0.1:8888，json）供「玲狐小姐」的 web_search/web_fetch；设 false 声明式禁用
        webSearchPort = 8888; # SearXNG 本地端口（仅 127.0.0.1）
        assistantArgs = []; # 可选：声明式 llama-server 默认参数（仅在没有运行时参数时生效；「本地模型」页 apply 会写运行时参数并优先覆盖，无需 rebuild）
      };
      # 玲狐小姐（本地助手）默认包含 DeepSeek-R1-Distill-Qwen-1.5B Q4_K_M（构建时下载模型 + modelPresets）；
      # 要加更多模型：services.linghu.assistantModels.<id> = { fileName; url; hash; parameters?; }，详见 docs/linghu-assistant.md。
      # 设备依赖：ryzen_smu 模块 + ryzenadj（玲珑的 hosts/linglong.nix 已含）
      boot.extraModulePackages = [ config.boot.kernelPackages.ryzen-smu ];
      boot.kernelModules = [ "ryzen_smu" ];
    })
  ];
}
```

3. `nixos-rebuild switch`，然后 `systemctl status linghud`；`llctl state.get` 验证。

组件源码路径：`liblinghu/`（C 库）、`linghud/`（服务）、`plasma-plugin/`、`qt-app/`、`dsh-plugin/`；
都可通过根 flake 的 `packages.x86_64-linux.*` 单独构建：`liblinghu`, `linghud`, `linghu-qt`,
`linghu-plasmoid`, `linghu-suite`, `linghu-tarball`。

## 其它系统（非 NixOS）

**AppImage（推荐，前端）**：`nix build github:Kihara777/msfox-linghu#linghu-qt-appimage`
→ `linghu-qt-0.2.0-x86_64.AppImage`（自包含：Qt 平台插件、字体、glibc、liblinghu.so 都在包内，不依赖 /nix/store）。
NixOS / FUSE 受限环境用 `APPIMAGE_EXTRACT_AND_RUN=1 ./linghu-qt-0.2.0-x86_64.AppImage`。
**注意它是 linghu-qt 前端**：需要 `linghud` 服务（root）在跑才有数据；NixOS 用户用 `services.linghu.enable`，
其它系统按 `linghud/README.md` 自行构建运行。

**可搬运目录**：`nix build <项目根>#linghu-suite` 得到一个目录（`bin/llctl`, `bin/linghu-qt`, `libexec/linghud`,
`lib/liblinghu.so`, `include/linghu.h`, `share/linglong/docs…`）。它仍依赖 /nix/store（Qt、glibc 等），
只能在 NixOS 或装了 Nix store 的环境跑。

systemd 单元示例：

```ini
[Unit]
Description=Linglong Host shared daemon
After=systemd-udevd.service

[Service]
ExecStart=/opt/linglong/libexec/linghud
Environment=LINGHUD_GROUP=linglong
Restart=on-failure

[Install]
WantedBy=multi-user.target
```

依赖清单见 `llctl deps.get` / `liblinghu` 的 `ll_dependencies()`（缺依赖会明确报错，不静默通过）。

**联网搜索（可选，需要 SearXNG）**：`web_search` / `web_fetch` 需要本机或可访问的 SearXNG 实例（JSON API）。NixOS 用户由 `services.linghu.webSearch` 同捆；非 NixOS 用户自建，例如用上游 Docker 镜像：

```sh
docker run -d --name searxng -p 127.0.0.1:8888:8080 \
  -v searxng:/etc/searxng searxng/searxng
```

在 SearXNG 的 `settings.yml` 里让 `search.formats` 包含 `json`（例如 `formats: [html, json]`），确认 `curl 'http://127.0.0.1:8888/search?q=test&format=json'` 返回 JSON；再让 linghu-qt 找到它——设置环境变量 `LINGHU_WEB_SEARCH_URL=http://127.0.0.1:8888`，或写 `/etc/linghu/web-search.json`：`{"enabled":true,"url":"http://127.0.0.1:8888"}`。没有 SearXNG 时联网工具不出现（其它功能不受影响）。
