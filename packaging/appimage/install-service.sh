#!/bin/sh
# SPDX-License-Identifier: LicenseRef-MITNC-1.1
# 玲狐（Linghu）后台服务安装脚本。
#
# 由 AppImage 内的「安装服务」按钮经 pkexec 以 root 调用：
#   pkexec <AppImage> --install-service
# 或以 root 直接运行：sudo <AppImage> --install-service
#
# 做的事情：把当前 AppDir 复制到 /opt/linghu，建 linghu 组、写 linghud.service、
# 启用并启动服务，把调用用户（PKEXEC_UID）加入 linghu 组。
set -eu

APPDIR="${1:-}"
if [ -z "$APPDIR" ]; then
  # 兜底：从脚本自身位置推（.../usr/libexec/install-service.sh → AppDir）
  SCRIPT="$0"
  [ -e "$SCRIPT" ] && SCRIPT=$(readlink -f "$SCRIPT" 2>/dev/null || echo "$SCRIPT")
  APPDIR=$(cd "$(dirname "$SCRIPT")/../.." && pwd)
fi

PREFIX=/opt/linghu
UNIT=/etc/systemd/system/linghud.service
GROUP=linghu
SOCK=/run/linghud.sock

say() { printf 'linghu-install: %s\n' "$*"; }
die() { printf 'linghu-install: error: %s\n' "$*" >&2; exit 1; }

[ -x "$APPDIR/usr/libexec/linghud" ] || die "$APPDIR/usr/libexec/linghud 不存在（请从 linghu AppImage 运行）"
[ "$(id -u)" -eq 0 ] || die "需要 root 权限：请在玲狐应用内点「安装服务」，或 sudo 运行"

if [ -e /etc/NIXOS ] && [ -z "${LINGHU_ALLOW_NIXOS_INSTALL:-}" ]; then
  say "检测到 NixOS：请用 NixOS 模块安装服务（services.linghu.enable = true; nixos-rebuild switch），"
  say "不要用 AppImage 的安装脚本。如确需覆盖，设置 LINGHU_ALLOW_NIXOS_INSTALL=1。"
  exit 3
fi

if [ ! -d /run/systemd/system ]; then
  say "未检测到 systemd（PID 1 不是 systemd）；无法安装系统服务。"
  exit 2
fi

# 1) 复制 AppDir 到固定路径（AppImage 的挂载点随机会变，不能直接把服务指过去）
rm -rf "$PREFIX.new" "$PREFIX.old"
mkdir -p "$PREFIX.new"
cp -a "$APPDIR/." "$PREFIX.new/"
[ -d "$PREFIX" ] && mv "$PREFIX" "$PREFIX.old" || true
mv "$PREFIX.new" "$PREFIX"
rm -rf "$PREFIX.old"
chmod 755 "$PREFIX/AppRun" "$PREFIX/usr/libexec/linghud" "$PREFIX/usr/libexec/install-service.sh" 2>/dev/null || true
say "copied AppDir to $PREFIX"

# 2) linghu 组（socket 属组）
if ! getent group "$GROUP" >/dev/null 2>&1; then
  groupadd --system "$GROUP" || die "groupadd $GROUP 失败"
  say "created group $GROUP"
fi

# 3) 把调用用户加入 linghu 组（重新登录后生效；setfacl 可用时立刻生效）
CALLER_USER=""
if [ -n "${PKEXEC_UID:-}" ]; then
  CALLER_USER=$(getent passwd "$PKEXEC_UID" 2>/dev/null | cut -d: -f1 || true)
fi
if [ -n "$CALLER_USER" ]; then
  if id -nG "$CALLER_USER" 2>/dev/null | tr ' ' '\n' | grep -qx "$GROUP"; then
    say "user $CALLER_USER already in group $GROUP"
  else
    usermod -aG "$GROUP" "$CALLER_USER" || say "usermod -aG $GROUP $CALLER_USER 失败（忽略）"
    say "added user $CALLER_USER to group $GROUP (re-login to take effect)"
  fi
fi

# 4) systemd 单元
cat > "$UNIT" <<EOF
[Unit]
Description=Linglong Host shared daemon (linghud, AppImage install)
After=systemd-udevd.service

[Service]
ExecStart=$PREFIX/AppRun --linghud
Environment=LINGHUD_GROUP=$GROUP
Environment=PATH=$PREFIX/bin:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
StateDirectory=linghud
Restart=on-failure
RestartSec=2

[Install]
WantedBy=multi-user.target
EOF
say "wrote $UNIT"

# 5) 启用并启动
systemctl daemon-reload || die "systemctl daemon-reload 失败"
systemctl enable linghud.service >/dev/null 2>&1 || die "systemctl enable linghud.service 失败"
systemctl restart linghud.service || die "systemctl restart linghud.service 失败"

# 6) 等 socket；有 setfacl 的话立刻给调用用户授权（否则重新登录后靠 linghu 组访问）
i=0
while [ ! -s "$SOCK" ] && [ "$i" -lt 25 ]; do sleep 0.2; i=$((i + 1)); done
if [ -S "$SOCK" ] && [ -n "$CALLER_USER" ] && command -v setfacl >/dev/null 2>&1; then
  setfacl -m "u:$CALLER_USER:rw" "$SOCK" 2>/dev/null || true
fi

if systemctl is-active --quiet linghud.service; then
  say "linghud.service is active"
  [ -S "$SOCK" ] || say "warning: $SOCK 未出现（查看 journalctl -u linghud）"
  exit 0
fi
say "linghud.service 未处于 active，请查看：journalctl -u linghud.service -n 50 --no-pager"
exit 4
