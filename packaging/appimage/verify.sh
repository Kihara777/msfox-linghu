#!/usr/bin/env bash
# verify.sh — 对 linghu-qt AppImage 做判据：结构 / 动态引用 / 隔离运行。
#
# 用法：bash packaging/appimage/verify.sh /path/to/linghu-qt-*-x86_64.AppImage
# 依赖：bash readelf patchelf od find mktemp cp env timeout unshare mount head tr basename grep
#   （NixOS 上：nix shell nixpkgs#patchelf nixpkgs#binutils --command bash packaging/appimage/verify.sh ...）
# 退出码：0 = 全过；1 = 有 FAIL；2 = 没能验到（缺工具 / unshare 不可用）—— 2 不是通过。
set -u

say() { printf '%s\n' "$*"; }
fail=0
unverified=0
fail_msg() { fail=1; say "FAIL: $*"; }
unver_msg() { unverified=1; say "UNVERIFIED: $*"; }

img=${1:-}
if [ -z "$img" ] || [ ! -f "$img" ]; then
  say "usage: $0 <linghu-qt-*-x86_64.AppImage>"
  exit 2
fi
img=$(readlink -f "$img")

missing=""
for t in readelf patchelf od find mktemp cp env timeout unshare mount head tr basename grep; do
  command -v "$t" >/dev/null 2>&1 || missing="$missing $t"
done
if [ -n "$missing" ]; then
  say "UNVERIFIED: 缺工具:$missing"
  say "  提示：nix shell nixpkgs#patchelf nixpkgs#binutils --command bash $0 $img"
  exit 2
fi

work=$(mktemp -d /tmp/linghu-verify.XXXXXX) || { say "UNVERIFIED: mktemp 失败"; exit 2; }
trap 'rm -rf "$work"' EXIT

# 复制到 /tmp：隔离测试要把 /nix/store 遮掉，img 本身不能放在 /nix/store 下
cp "$img" "$work/img.AppImage" || { say "UNVERIFIED: 复制 AppImage 失败"; exit 2; }
chmod 755 "$work/img.AppImage"

# --- 1. type2 runtime 自报身份 ---
if offset=$("$work/img.AppImage" --appimage-offset 2>/dev/null) && [ -n "$offset" ]; then
  say "PASS: AppImage runtime offset = $offset ($("$work/img.AppImage" --appimage-version 2>&1 | head -1))"
else
  fail_msg "--appimage-offset 失败（不是 type2 AppImage？）"
fi

# --- 2. 解包 + 结构 ---
mkdir -p "$work/extract"
if ! (cd "$work/extract" && "$work/img.AppImage" --appimage-extract >/dev/null 2>"$work/extract.err"); then
  fail_msg "appimage-extract 失败：$(head -2 "$work/extract.err" | tr '\n' ' ')"
  say "RESULT: FAIL"; exit 1
fi
appdir="$work/extract/squashfs-root"

missing_files=""
for rel in \
  AppRun linghu.desktop linghu.png \
  usr/bin/linghu-qt usr/bin/qt.conf lib/ld-linux-x86-64.so.2 \
  usr/lib/qt6/plugins/platforms/libqoffscreen.so \
  usr/lib/qt6/plugins/platforms/libqxcb.so \
  usr/lib/qt6/plugins/platforms/libqwayland.so \
  usr/share/fonts/truetype/wqy-zenhei.ttc \
  usr/share/applications/linghu.desktop
do
  [ -e "$appdir/$rel" ] || missing_files="$missing_files $rel"
done
if [ -z "$missing_files" ] && [ -x "$appdir/AppRun" ]; then
  say "PASS: AppDir 结构齐全（AppRun/desktop/icon/loader/Qt 平台插件/字体）"
else
  fail_msg "AppDir 缺:$missing_files$( [ -x "$appdir/AppRun" ] || echo ' AppRun(不可执行)')"
fi

if grep -q '^Name=玲狐' "$appdir/linghu.desktop" 2>/dev/null && grep -q '^Icon=linghu' "$appdir/linghu.desktop" 2>/dev/null; then
  say "PASS: desktop 为 linghu.desktop（Name=玲狐, Icon=linghu）"
else
  fail_msg "desktop 内容不对"
fi

# --- 3. 所有 ELF 的动态引用里没有 /nix/store ---
total=0
bad=0
while IFS= read -r f; do
  [ "$(head -c4 "$f" | od -An -tx1 | tr -d ' \n')" = "7f454c46" ] || continue
  total=$((total + 1))
  [ "$(basename "$f")" = "AppRun" ] && continue # 静态 musl ELF（无 .dynamic/.interp）
  dyn=$(readelf -d "$f" 2>/dev/null | grep -E 'NEEDED|RPATH|RUNPATH' || true)
  interp=""
  if readelf -lW "$f" 2>/dev/null | grep -q INTERP; then
    interp=$(patchelf --print-interpreter "$f" 2>/dev/null || true)
  fi
  if printf '%s\n%s\n' "$dyn" "$interp" | grep -q /nix/store; then
    bad=$((bad + 1))
    say "  NIXREF: ${f#"$appdir"}"
  fi
done < <(find "$appdir" -type f)

if [ "$total" -gt 0 ] && [ "$bad" -eq 0 ]; then
  say "PASS: $total 个 ELF 的 NEEDED/RPATH/RUNPATH/INTERP 里没有 /nix/store"
else
  fail_msg "$total 个 ELF 里 $bad 个含 /nix/store 动态引用"
fi

# 信息性：编译期路径字符串（glibc 的 gconv/locale 路径等）会残留，不是动态引用
hits=$(grep -rl /nix/store "$appdir" 2>/dev/null | wc -l)
say "INFO: $hits 个文件仍含编译期字面串 /nix/store（不代表动态加载会读它；隔离运行判据在下）"

# --- 4. 隔离运行：user+mount namespace 里用 tmpfs 遮住 /nix/store，env -i，offscreen ---
mount_bin=$(command -v mount)
bash_bin=$(command -v bash)
if unshare -r -m "$bash_bin" -c : >/dev/null 2>&1; then
  run_iso() { # $1=label  $2...=command
    local label=$1; shift
    local out="$work/iso.out" err="$work/iso.err"
    env -i HOME="$work/home" PATH="$PATH" timeout 8 unshare -r -m "$bash_bin" -c \
      'm=$1; shift; "$m" -t tmpfs -o size=1m tmpfs /nix/store || exit 90; export HOME=/tmp QT_QPA_PLATFORM=offscreen; exec "$@"' \
      _ "$mount_bin" "$@" >"$out" 2>"$err"
    local rc=$?
    if [ "$rc" = 124 ]; then
      say "PASS: 隔离运行（/nix/store 遮空 + env -i + offscreen）存活 8s：$label"
    else
      fail_msg "隔离运行失败（exit=$rc）$label：$(head -2 "$err" | tr '\n' ' ')"
    fi
  }
  run_iso "解包的 AppRun" "$appdir/AppRun"
  run_iso "AppImage --appimage-extract-and-run" "$work/img.AppImage" --appimage-extract-and-run
else
  unver_msg "unshare -r -m 不可用：无法做遮住 /nix/store 的隔离运行"
fi

if [ "$fail" = 1 ]; then
  say "RESULT: FAIL"
  exit 1
fi
if [ "$unverified" = 1 ]; then
  say "RESULT: 部分未验证（不是通过）"
  exit 2
fi
say "RESULT: PASS"
exit 0
