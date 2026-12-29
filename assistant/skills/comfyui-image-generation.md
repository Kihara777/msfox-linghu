# Skill: ComfyUI 图片生成（Linux/NixOS 适配版）

适用于 Linux；源自官方 NovaStarter 技能文档（Windows 版）的改写，接口不变、去掉 `.exe`/PowerShell 步骤。

## 前置条件
1. ComfyUI 可用：`curl -s http://127.0.0.1:8188/system_stats` 返回 JSON。
   - **NixOS（默认，GPU/ROCm）**：`services.linghu.comfyui = true;`（默认已开）→ `virtualisation.containerd.enable` + `nerdctl` 运行 `ghcr.io/utensils/comfyui-nix:latest-rocm` 容器（宿主网络、`--device /dev/kfd --device /dev/dri`、数据挂载 `/var/lib/linghu/comfyui:/data`、`--disable-xformers --use-pytorch-cross-attention`）；镜像由 systemd 预拉取。不再使用 comfyui-nix/nixkits 的 NixOS 模块；nixpkgs 自带 `pkgs.comfyui` 的 torch 不带 GPU，不要用它。
   - **非 NixOS Linux**：按 ComfyUI 上游安装指南 <https://github.com/comfyanonymous/ComfyUI>（git clone + 独立 venv + 安装对应 ROCm/CUDA 版 PyTorch，AMD ROCm 用 `--index-url https://download.pytorch.org/whl/rocmX.Y`，然后 `python main.py --listen 127.0.0.1 --port 8188`）；或用 comfyui-nix 文档的 docker/podman 镜像 `ghcr.io/utensils/comfyui-nix:latest-rocm`。
2. 目标 workflowId 已配置；NovaMax API 在 `/api/comfyui/*`（若运行 NovaMax）。

## 步骤
1. 触发生成：`POST http://127.0.0.1:8188/api/comfyui/<workflowId>/run`，JSON：
   `{"host":"127.0.0.1","port":8188,"prompt":"<提示词>","steps":4,"seed":-1,"batch_size":1}`
2. 轮询任务状态/输出（按返回的 prompt_id / history 查结果）。
3. 下载图片到 `~/Pictures/linghu/`（不要用 `C:\` 路径）。

## NixOS 注意
- 自定义节点/模型放用户可写目录；不要把 `/nix/store` 路径写进配置（GC 后失效）。
- GPU 推理走 Vulkan/ROCm 由 nixpkgs 包决定；NPU（XDNA1）仅适合小算子，别承诺加速。
