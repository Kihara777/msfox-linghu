# Skill: ComfyUI 图片编辑（Linux/NixOS 适配版）

## 前置条件
1. 本地有可读输入图；ComfyUI 正常（`/system_stats`）；编辑 workflowId 已配置。
   - NixOS（默认）：`services.linghu.comfyui = true;` → containerd + nerdctl 运行 `ghcr.io/utensils/comfyui-nix:latest-rocm`（ROCm 设备 `/dev/kfd`、`/dev/dri`，数据 `/var/lib/linghu/comfyui`）。
   - 非 NixOS：按 ComfyUI 上游安装指南（git clone + venv + ROCm/CUDA PyTorch；`python main.py --listen 127.0.0.1 --port 8188`）或 docker/podman 的 `latest-rocm` 镜像。

## 步骤
1. 上传：`POST http://127.0.0.1:8188/api/comfyui/upload-image`（`multipart/form-data`：`image` 文件、`host=127.0.0.1`、`port=8188`），返回 `filename`。
2. 触发：`POST http://127.0.0.1:8188/api/comfyui/<workflowId>/run`，JSON：
   `{"host":"127.0.0.1","port":8188,"prompt":"<编辑指令>","steps":4,"seed":-1,"batch_size":1,"image":"<uploaded filename>"}`
3. 轮询输出；失败时返回明确错误（HTTP 码 + 原因），不静默。

## NixOS 注意
- 图片路径用 Linux 绝对路径或 `~/`；不使用 PowerShell/`.exe`。
- 若 8188 不通，先检查 ComfyUI 服务是否已启用（`systemctl status`），而不是猜模型问题。
