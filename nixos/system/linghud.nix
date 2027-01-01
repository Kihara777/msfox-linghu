# 玲狐（Linglong Host）系统服务与套件声明式配置：services.linghu.*
#   linghud（root 服务）/ linglong-qt（含同捆 Plasma 小组件）/ linghu-btkbd（可选）/ autostart
{ config, lib, pkgs, hostUser ? "kix", ... }:
let
  cfg = config.services.linghu;
  liblinghu = pkgs.callPackage ../../liblinghu { };
  linghud = pkgs.callPackage ../../linghud { inherit liblinghu; };
  qtApp = pkgs.callPackage ../../qt-app { inherit liblinghu; };
  btKeyboard = pkgs.callPackage ../../bt-keyboard { };
  hostlink = pkgs.callPackage ../../hostlink { };
  wpaCast = pkgs.callPackage ../../linghucast/nix/wpa-supplicant-cast.nix { };
  nixosSkills = pkgs.callPackage ../../assistant/nixos-skills { };
  assistantModelPaths = lib.mapAttrs (_: m: pkgs.fetchurl {
    name = m.fileName;
    url = m.url;
    hash = m.hash;
  }) config.services.linghu.assistantModels;
  # alive: 动态参数文件存在时按它启动（assistant.apply 写入，非 router），否则退回 --models-preset router
  assistantRun = pkgs.writeShellScript "linghu-assistant-run" ''
    # 运行时动态参数（「本地模型」页 assistant.apply → /var/lib/linghu/assistant/args）优先，模型调整无需 nixos-rebuild；
    # 其次声明式默认（services.linghu.assistantArgs → /etc/linghu/assistant/args）；都没有则 router 模式。
    ARGS=/var/lib/linghu/assistant/args
    if [ -s "$ARGS" ]; then
      mapfile -t a < "$ARGS"
      exec llama-server "''${a[@]}"
    fi
    DECL=/etc/linghu/assistant/args
    if [ -s "$DECL" ]; then
      mapfile -t a < "$DECL"
      exec llama-server "''${a[@]}"
    fi
    # router 模式也扫模型目录（「本地模型」页下载的模型会出现在「模型」下拉）
    MDO=/home/${hostUser}/.local/share/linghu/models
    if [ -d "$MDO" ]; then
      exec llama-server --models-preset ${assistantPresetFile} --models-dir "$MDO" --host 127.0.0.1 --port 8080
    fi
    exec llama-server --models-preset ${assistantPresetFile} --host 127.0.0.1 --port 8080
  '';
  assistantPresetFile = pkgs.writeText "linghu-assistant-model-presets.ini" (builtins.replaceStrings
    (lib.concatMap (id: [ "@MODEL_${id}@" ]) (lib.attrNames config.services.linghu.assistantModels))
    (lib.map (id: "${assistantModelPaths.${id}}") (lib.attrNames config.services.linghu.assistantModels))
    (builtins.readFile ../../assistant/model-presets.ini));
in
{
  options.services.linghu = {
    enable = lib.mkEnableOption "Linghu (Linglong Host) 套件：linghud 服务 + linghu-qt 前端（同捆 Plasma 小组件）";
    qtApp = lib.mkOption {
      type = lib.types.bool;
      default = true;
      description = "安装 linghu-qt 控制面板（同捆 Plasma 小组件 org.kde.linghu.host；plasma5support 同时安装）。";
    };
    btKeyboard = lib.mkOption {
      type = lib.types.bool;
      default = false;
      description = "启用蓝牙键盘（BLE HOGP 外设）服务 linghu-btkbd（需 bluetoothd；Fn+F3 经 btkeyboard.set 控制）。";
    };
    hostlink = lib.mkOption {
      type = lib.types.bool;
      default = false;
      description = "启用主机互联文件传输服务 linghu-hostlinkd（USB4 host-to-host / thunderbolt0 上的 HTTP 文件共享，MTP 服务的软件替代）。";
    };
    hostlinkPort = lib.mkOption {
      type = lib.types.port;
      default = 8787;
      description = "主机互联文件服务监听端口（双栈；防火墙只放行 thunderbolt0 等受信接口）。";
    };
    tcp = lib.mkOption {
      type = lib.types.str;
      default = "";
      description = "linghud 的 TCP 监听（host:port，例如 \"0.0.0.0:1053\"）；默认关闭。协议是无鉴权的 JSON-lines，只应在受信接口（USB4 的 thunderbolt0 等 trustedInterfaces）上开放。";
    };
    testTcp = lib.mkOption {
      type = lib.types.str;
      default = "";
      description = "已弃用：请改用 services.linghu.tcp（仍会读取，tcp 非空时忽略本项）。";
    };
    autostart = lib.mkOption {
      type = lib.types.bool;
      default = false;
      description = "登录后自启动 linghu-qt 到托盘（Qt OSD 与 Fn+F1 依赖它常驻；需要 qtApp = true）。";
    };
    sunshine = lib.mkOption {
      type = lib.types.bool;
      default = true;
      description = "安装 Sunshine 串流服务端（虚拟屏幕页的检测项；/run/current-system/sw/bin/sunshine）。";
    };
    assistant = lib.mkOption {
      type = lib.types.bool;
      default = true;
      description = "启用本地「玲狐小姐」助手（llama.cpp server，OpenAI 兼容接口 127.0.0.1:8080；社区版，非玲珑官方助手）。";
    };
    assistantArgs = lib.mkOption {
      type = lib.types.listOf lib.types.str;
      default = [ ];
      description = "声明式 llama-server 默认参数（与「本地模型」页 apply 的 argv 同形，不含命令名）：写 /etc/linghu/assistant/args，只在没有运行时参数时作为默认启动参数；「本地模型」页的 assistant.apply 写 /var/lib/linghu/assistant/args 并优先覆盖它（动态切换无需 nixos-rebuild）。";
    };
    webSearch = lib.mkOption {
      type = lib.types.bool;
      default = true;
      description = "同捆本机 SearXNG 元搜索服务（127.0.0.1:webSearchPort，json 格式），并把 web_search / web_fetch 工具交给「玲狐小姐」；设 false 声明式禁用（服务不启动、Qt 侧工具不出现）。";
    };
    webSearchPort = lib.mkOption {
      type = lib.types.port;
      default = 8888;
      description = "SearXNG 本地监听端口（仅 127.0.0.1）。";
    };
    assistantModels = lib.mkOption {
      type = lib.types.attrsOf (lib.types.submodule {
        options = {
          fileName = lib.mkOption { type = lib.types.str; description = "GGUF 文件名"; };
          url = lib.mkOption { type = lib.types.str; description = "模型下载地址（ModelScope 直链等）"; };
          hash = lib.mkOption { type = lib.types.str; description = "fetchurl 的 SRI 哈希"; };
          parameters = lib.mkOption {
            type = lib.types.attrsOf lib.types.str;
            default = { };
            description = "该模型的 INI 覆盖参数（llama-server 长参数名，去 --）";
          };
        };
      });
      default = {
        "deepseek-r1-distill-qwen-1.5b-q4_k_m" = {
          fileName = "DeepSeek-R1-Distill-Qwen-1.5B-Q4_K_M.gguf";
          url = "https://www.modelscope.cn/models/unsloth/DeepSeek-R1-Distill-Qwen-1.5B-GGUF/resolve/master/DeepSeek-R1-Distill-Qwen-1.5B-Q4_K_M.gguf";
          hash = "sha256-8735zzHe5LV65ORVocsNAbXCwbUNctMRIUHBlVBsKEA=";
        };
        "qwen3.5-9b-q4_k_m" = {
          fileName = "Qwen3.5-9B-Q4_K_M.gguf";
          url = "https://www.modelscope.cn/models/unsloth/Qwen3.5-9B-GGUF/resolve/master/Qwen3.5-9B-Q4_K_M.gguf";
          hash = "sha256-A7dHJ6hgpWM44ELEQguz8Esv7Fc0F19MufqFPa9St+g=";
        };
      };
      description = "「玲狐小姐」llama.cpp router 的模型表（键 = router 的模型 id，也是 Qt 下拉显示的 id）。构建时 fetchurl 下载进 store，并填入 assistant/model-presets.ini 的 @MODEL_<id>@ 占位符。";
    };
    nixosSkills = lib.mkOption {
      type = lib.types.bool;
      default = false;
      description = "安装 NixOS 专属技能（/etc/linghu/nixos-skills，默认不提供不激活；只经 Nix 包安装）。";
    };
    comfyui = lib.mkOption {
      type = lib.types.bool;
      default = true;
      description = "启用 ComfyUI ROCm 容器（containerd + nerdctl 跑 ghcr.io/utensils/comfyui-nix:latest-rocm，宿主网络 127.0.0.1:8188，--disable-xformers；数据 /var/lib/linghu/comfyui）。非 NixOS 用户按 ComfyUI 上游安装指南。";
    };
  };

  config = lib.mkIf cfg.enable {
    users.groups.linghu = { };
    users.users.${hostUser}.extraGroups = [ "linghu" ];

    # 零配置：把依赖检测（deps.get）需要的内核模块由服务模块自己声明
    boot.kernelModules = [ "amdgpu" "k10temp" "hid_multitouch" "ryzen_smu" ];
    boot.extraModulePackages = [ config.boot.kernelPackages.ryzen-smu ];

    environment.systemPackages =
      [ linghud ]
      ++ lib.optional cfg.qtApp qtApp
      ++ lib.optional cfg.qtApp pkgs.kdePackages.plasma5support
      ++ lib.optional cfg.btKeyboard btKeyboard
      ++ lib.optional cfg.hostlink hostlink
      ++ [ pkgs.ryzenadj pkgs.kmod pkgs.aria2 ]
      ++ lib.optional cfg.sunshine pkgs.sunshine
      ++ lib.optional cfg.comfyui pkgs.nerdctl;

    # 登录后自启动 linghu-qt（/etc/xdg/autostart）
    environment.etc = lib.mkMerge [
      (lib.mkIf (cfg.assistant && cfg.assistantArgs != [ ]) {
        "linghu/assistant/args".text = lib.concatStringsSep "\n" cfg.assistantArgs + "\n";
      })
      {
        "linghu/web-search.json".text = builtins.toJSON {
          enabled = cfg.webSearch;
          url = "http://127.0.0.1:${toString cfg.webSearchPort}";
        };
      }
      {
        # hostlink 连接信息（端口可配）：Qt 从这里读，不再写死 8787
        "linghu/hostlink.json".text = builtins.toJSON {
          port = cfg.hostlinkPort;
          enabled = cfg.hostlink;
        };
      }
      {
        # 声明式组件状态（2026-12-29）：给 linghu-qt 的「声明式禁用」通用页用。
        # 文件存在 = NixOS 声明式部署；组件值 = services.linghu.* 的求值结果。
        "linghu/components.json".text = builtins.toJSON {
          schema = 1;
          system = "nixos";
          components = {
            assistant = cfg.assistant;
            sunshine = cfg.sunshine;
            comfyui = cfg.comfyui;
            btKeyboard = cfg.btKeyboard;
            nixosSkills = cfg.nixosSkills;
            webSearch = cfg.webSearch;
          };
        };
      }
      (lib.mkIf (cfg.qtApp && cfg.autostart) {
        # 登录自启动：--tray，最小化到托盘、不弹出主窗口
        "xdg/autostart/linglong-qt.desktop".text = ''
          [Desktop Entry]
          Type=Application
          Name=玲狐
          Name[zh_CN]=玲狐
          Comment=玲狐 — Linglong Host control panel (linghud client)
          Exec=${qtApp}/bin/linghu-qt --tray
          Icon=linghu
          Terminal=false
          Categories=System;
          X-GNOME-Autostart-enabled=true
        '';
      })
      (lib.mkIf cfg.assistant {
        "linghu/assistant/SOUL.md".source = ../../assistant/md_files/zh/SOUL.md;
        "linghu/assistant/PROFILE.md".source = ../../assistant/md_files/zh/PROFILE.md;
        "linghu/assistant/AGENTS.md".source = ../../assistant/md_files/zh/AGENTS.md;
        "linghu/assistant/MEMORY.md".source = ../../assistant/md_files/zh/MEMORY.md;
        "linghu/assistant/ENVIRONMENT.md".source = ../../assistant/md_files/zh/ENVIRONMENT.md;
        "linghu/skills".source = ../../assistant/skills;
        "linghu/assistant/model-presets.ini".source = assistantPresetFile;
      })
      (lib.mkIf (cfg.assistant && cfg.nixosSkills) {
        "linghu/nixos-skills".source = "${nixosSkills}/share/linghu/nixos-skills";
      })
    ];

    systemd.services.linghu-hostlinkd = lib.mkIf cfg.hostlink {
      description = "Linghu host-link file transfer (USB4 host-to-host)";
      wantedBy = [ "multi-user.target" ];
      after = [ "network.target" ];
      serviceConfig = {
        ExecStart = "${hostlink}/bin/linghu-hostlinkd --port ${toString cfg.hostlinkPort} --root /var/lib/linghu/hostlink";
        StateDirectory = "linghu/hostlink";
        Restart = "on-failure";
        RestartSec = 2;
      };
    };

    systemd.services.linghu-btkbd = lib.mkIf cfg.btKeyboard {
      description = "Linglong Bluetooth keyboard (BLE HOGP) daemon";
      wantedBy = [ "multi-user.target" ];
      after = [ "bluetooth.service" ];
      serviceConfig = {
        ExecStart = "${btKeyboard}/bin/linghu-btkbd --listen-timeout 60";
        Restart = "on-failure";
        RestartSec = 2;
      };
    };

    systemd.services.linghu-assistant = lib.mkIf cfg.assistant {
      description = "玲狐小姐本地助手（llama.cpp server）";
      wantedBy = [ "multi-user.target" ];
      after = [ "local-fs.target" ];
      path = [ pkgs.llama-cpp-rocm ];
      serviceConfig = {
        ExecStart = "${assistantRun}";
        Restart = "on-failure";
        RestartSec = 3;
      };
    };

    # 联网搜索：同捆本机 SearXNG（json 输出），Qt 侧 web_search/web_fetch 读 /etc/linghu/web-search.json。
    services.searx = lib.mkIf cfg.webSearch {
      enable = true;
      settings = {
        server = {
          bind_address = "127.0.0.1";
          port = cfg.webSearchPort;
          secret_key = "linghu-local-searxng-secret-key";
        };
        search = {
          formats = [ "html" "json" ];
        };
      };
    };

    # ComfyUI：containerd + nerdctl 跑官方 ROCm 镜像（不用 comfyui-nix/nixkits 的 NixOS 模块）
    virtualisation.containerd.enable = lib.mkIf cfg.comfyui true;
    systemd.services.linghu-comfyui = lib.mkIf cfg.comfyui {
      description = "ComfyUI ROCm (containerd/nerdctl)";
      wantedBy = [ "multi-user.target" ];
      after = [ "containerd.service" "network-online.target" ];
      wants = [ "containerd.service" "network-online.target" ];
      path = [ pkgs.nerdctl pkgs.containerd pkgs.runc pkgs.coreutils ];
      serviceConfig = {
        # 不阻塞 switch：pull 放进服务主进程（Type=simple 立即算 started；nerdctl run 缺镜像会自动拉取）
        # 注意：不能传 --use-pytorch-cross-attention —— ComfyUI 的 aotriton_supported() 探测在 gfx1103 上 segfault
        # （model_management.py:524 在 device 上 torch.zeros），它只在 split/quad 都未开启时才会被调用。
        # --use-split-cross-attention 跳过该探测；2026-12-29 实测 8188 正常监听。
        ExecStart = "${pkgs.bash}/bin/bash -c 'mkdir -p /var/lib/linghu/comfyui; exec ${pkgs.nerdctl}/bin/nerdctl run --rm --name linghu-comfyui --net host --device /dev/kfd --device /dev/dri -v /var/lib/linghu/comfyui:/data:rw -v /etc/passwd:/etc/passwd:ro ghcr.io/utensils/comfyui-nix:latest-rocm --listen 127.0.0.1 --port 8188 --disable-xformers --use-split-cross-attention'";
        ExecStop = "${pkgs.nerdctl}/bin/nerdctl rm -f linghu-comfyui";
        Restart = "on-failure";
        RestartSec = 5;
        TimeoutStartSec = 1800;
      };
    };

    systemd.services.linghud = {
      description = "Linglong Host shared daemon";
      wantedBy = [ "multi-user.target" ];
      after = [ "systemd-udevd.service" ];
      # cast 的无线接管要用 iw / ip（wlan0 不存在时 iw phy 建接口、ip addr 配 GO）
      path = [ pkgs.ryzenadj pkgs.kmod pkgs.networkmanager pkgs.aria2 pkgs.systemd pkgs.iproute2 pkgs.iw ];
      serviceConfig = {
        ExecStart = "${linghud}/libexec/linghud";
        # socket 属组用专用组 linghu（上面 users.users.${hostUser}.extraGroups 已加入）；
        # 旧写法 LINGHUD_GROUP=users 会让 users 组成员都能访问 socket（多用户机上范围过大）
        Environment = [ "LINGHUD_GROUP=linghu" "LINGHU_CAST_WPA=${wpaCast}/bin/wpa_supplicant" "LINGHU_CAST_HDCP_DIR=/var/lib/linghu/cast/hdcp" ]
          ++ lib.optional ((if cfg.tcp != "" then cfg.tcp else cfg.testTcp) != "")
               ("LINGHUD_TCP=" + (if cfg.tcp != "" then cfg.tcp else cfg.testTcp));
        StateDirectory = "linghud";
        Restart = "on-failure";
        RestartSec = 2;
      };
    };
  };
}
