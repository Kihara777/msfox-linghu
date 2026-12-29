{ stdenv, lib, ryzenadj, networkmanager, kmod, sunshine, ... }:
stdenv.mkDerivation {
  pname = "liblinghu";
  version = "0.2.0";
  src = ./.;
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
