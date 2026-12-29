# 通用软件包：把 linghu-suite 打成可搬运的 tar.xz（非 NixOS 也能解包用）
{ stdenvNoCC, xz, linghu-suite }:
stdenvNoCC.mkDerivation {
  pname = "linghu-suite-tarball";
  version = "0.2.0";
  dontUnpack = true;
  nativeBuildInputs = [ xz ];
  buildCommand = ''
    mkdir -p $out
    tar -C ${linghu-suite} -cJf $out/linghu-suite-0.2.0-x86_64-linux.tar.xz .
  '';
  meta = {
    description = "Portable tarball of the Linglong suite";
    license = { shortName = "MITNC-1.1"; fullName = "MIT + No Capture License 1.1"; };
    platforms = [ "x86_64-linux" ];
  };
}
