<p align="center">
  <img src="assets/logo/linghu-mark-app-256.png" width="128" alt="玲狐 Linghu">
</p>

<h1 align="center">玲狐 Linghu</h1>

<p align="center">中文 | <a href="README.en.md">English</a> | <a href="README.ja.md">日本語</a> | <a href="README.pcn.md">偽中国語</a></p>

<p align="center">
  <strong>口袋玲珑的 Linux 控制面板</strong>
</p>

<p align="center">
  <a href="https://github.com/Kihara777/msfox-linghu/releases/tag/v0.2.0"><img src="https://img.shields.io/badge/release-v0.2.0-7C40F2?style=flat-square" alt="发布版本 v0.2.0"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MITNC--1.1-6354B8?style=flat-square" alt="许可 MITNC-1.1，源码可见"></a>
  <br>
  <img src="https://img.shields.io/badge/platform-NixOS%20%2F%20Linux-3979AC?style=flat-square" alt="目标平台 NixOS / Linux">
  <img src="https://img.shields.io/badge/desktop-Qt%206%20%C2%B7%20KDE%20Plasma%206-087EAA?style=flat-square" alt="桌面组件 Qt 6 与 KDE Plasma 6">
</p>

玲狐为 **口袋玲珑（Linglong Host，AMD Ryzen 7 8840U 折叠键盘主机）** 提供 Qt 控制面板和 KDE Plasma 6 小组件。你可以查看功耗、温度和风扇转速，在系统、智能和专家模式之间切换，也可以为不同性能档单独设置核显。

这是社区项目，非玲珑（Linglong）官方产品。

- **首次在 NixOS 上安装** → [用 flake 模块安装服务和桌面组件](#nixos-安装)
- **本机已有 `linghud`** → [下载 Qt 前端 AppImage（v0.2.0，x86_64）](https://github.com/Kihara777/msfox-linghu/releases/download/v0.2.0/linghu-qt-0.2.0-x86_64.AppImage)

> [!IMPORTANT]
> [v0.2.0 发布页](https://github.com/Kihara777/msfox-linghu/releases/tag/v0.2.0) 只提供 Qt 前端，不含后台服务。
> **没有运行中的 `linghud`，面板就没有硬件数据。** 其他 Linux 发行版请先[配置后台服务](docs/install.md)。

![玲狐首页：服务已连接，系统状态卡显示 CPU 和 GPU 温度、功耗、风扇转速、性能模式与电源状态；右侧是口袋玲珑设备线稿，下方有七个功能入口。](docs/screenshots/qt-breezeblack/design-p0-home.png)

<p align="center">
  <sub>实机截图摄于 <strong>NixKits 的 BreezeBlack 主题</strong>下（KDE Plasma 6，<code>breeze-black</code> 配色与风格）。</sub>
</p>

<p align="center">
  <a href="docs/screenshots/qt-breezeblack/design-p2-gpu.png">核显调校</a>
  ·
  <a href="docs/screenshots/qt-breezeblack/design-p6-chat.png">本地助手「玲狐小姐」</a>
</p>

## NixOS 安装

在现有 `flake.nix` 顶层添加输入：

```nix
inputs.linghu.url = "github:Kihara777/msfox-linghu";
```

在 `outputs` 参数中接收 `linghu`，将下面的设置合入目标主机的 `nixpkgs.lib.nixosSystem`。把 `alice` 换成本机登录名，保留原有模块和参数。

```nix
specialArgs.hostUser = "alice";
modules = [
  # 保留原有主机模块
  linghu.nixosModules.linghu
  {
    services.linghu.enable = true;
    services.linghu.sunshine = false;
    services.linghu.assistant = false;
    services.linghu.comfyui = false;
    services.linghu.webSearch = false;
  }
];
```

这份示例安装 `linghud` 和 Qt 面板（`qtApp` 默认开启，含 Plasma 6 小组件），显式关闭默认启用的 Sunshine、本地助手和 ComfyUI。蓝牙键盘服务 `btKeyboard` 和登录自启动 `autostart` 可按需开启。详见[模块选项](nixos/system/linghud.nix)。

按原有方式重建并切换系统后，检查服务是否运行、能否读到设备状态，以及还缺哪些依赖：

```sh
systemctl status linghud
llctl state.get
llctl deps.get
```

## 组件与文档

Qt 面板、Plasma 小组件和 DSH 插件共用同一个 `linghud`。它以 root 身份运行，通过 `liblinghu` 访问硬件。前端通过本机套接字 `/run/linghud.sock` 与它通信。

| 用途 | 组件与源码 |
| --- | --- |
| 桌面控制 | [linghu-qt](qt-app/) 管理性能、核显、无线热点、键盘模式和虚拟屏幕；[linghu-plasmoid](plasma-plugin/) 在 Plasma 面板上显示主机状态、切换模式 |
| 服务与硬件 | [linghud](linghud/) 提供后台服务和 `llctl` 命令行客户端；[liblinghu](liblinghu/) 提供 C 接口 |
| 蓝牙键盘 | [bt-keyboard](bt-keyboard/) 让口袋玲珑作为蓝牙键盘外设使用 |
| 助手与集成 | [assistant](assistant/) 提供「玲狐小姐」的角色、技能和模型配置；[dsh-plugin](dsh-plugin/) 让 DeepSeek Harness 调用 `linghud` |
| 本地模型 | [linghu-qt](qt-app/) 的「本地模型」页：schema 驱动的模型配置（Qwen4-35B-A3B 等），HF/ModelScope 下载源、资产清单与下载门控、黑名单；应用时按组合拼参数重启 `llama-server`（非 router）。适配清单 `assistant/models-catalog.json` |
| 打包与素材 | [packaging](packaging/) 构建 AppImage、tarball 和 `linghu-suite`；[assets](assets/) 收录图标和设备线稿 |

[安装指南](docs/install.md) · [组件架构](docs/architecture.md) · [linghud 通信协议](docs/linghud-protocol.md) · [liblinghu C ABI](docs/liblinghu-api.md) · [界面设计规范](docs/design/visual-language.md)

## 适用范围

仅在口袋玲珑硬件、NixOS 与 KDE Wayland 的组合上做过实机验证。其他环境及 Orca 读屏体验尚未验证。

本仓库提供的是组件和 NixOS 模块，不是完整的主机配置。整机 NixOS 配置、逆向分析与采集记录、验收记录保留在私有仓库。

## 许可与素材

[MIT + No Capture License（MITNC-1.1）](LICENSE) 是源码可见许可（Source-Available），**不是 OSI 认证的开源许可**。

自有设计素材随本仓库许可发布。截图中的玲珑 OEM 壁纸、KDE BreezeBlack 主题等第三方素材归原权利人所有，详见[资产声明](ASSETS.md)。
