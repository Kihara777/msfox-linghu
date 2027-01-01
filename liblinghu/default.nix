{ stdenv, lib, pkg-config, gst_all_1, openssl, ryzenadj, networkmanager, kmod, sunshine, pipewire, glib, ... }:
let
  gstPlugins = lib.makeSearchPath "lib/gstreamer-1.0" [
    gst_all_1.gstreamer.out
    gst_all_1.gst-plugins-base
    gst_all_1.gst-plugins-good
    gst_all_1.gst-plugins-bad
    gst_all_1.gst-plugins-ugly
    gst_all_1.gst-libav
    pipewire
  ];
in
stdenv.mkDerivation {
  pname = "liblinghu";
  version = "0.2.0";
  src = ./.;
  nativeBuildInputs = [ pkg-config ];
  buildInputs = [ gst_all_1.gstreamer gst_all_1.gst-plugins-base openssl glib ];
  NIX_CFLAGS_COMPILE = "-DGST_PLUGIN_PATH=\"${gstPlugins}\"";
  buildPhase = "make clean && make all";
  installPhase = "make install PREFIX=$out";
  # 运行时外部命令依赖挂在 liblinghu 上（linghud / Qt 前端经它来用）：下游只依赖本包即带齐闭包
  propagatedBuildInputs = [ ryzenadj networkmanager kmod sunshine ];
  meta = {
    description = "Linglong Host hardware control library (C ABI)";
    license = { shortName = "MITNC-1.1"; fullName = "MIT + No Capture License 1.1"; };
    platforms = lib.platforms.linux;
  };
}
