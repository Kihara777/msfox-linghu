# linghu-suite：把 liblinghu.so / linghud / llctl / linghu-qt 打成一个可搬运的包
{ stdenvNoCC, lib, liblinghu, linghud, linglongQt }:
stdenvNoCC.mkDerivation {
  pname = "linghu-suite";
  version = "0.2.0";
  src = lib.cleanSource ../.;
  dontBuild = true;
  installPhase = ''
    mkdir -p $out/bin $out/lib $out/include $out/share/linglong $out/libexec
    cp ${liblinghu}/lib/liblinghu.so $out/lib/
    cp ${liblinghu}/include/linghu.h $out/include/
    cp ${linghud}/libexec/linghud $out/libexec/linghud
    cp ${linghud}/bin/llctl $out/bin/llctl
    cp ${linglongQt}/bin/linghu-qt $out/bin/linghu-qt
    cp LICENSE $out/share/linglong/LICENSE
    cp docs/*.md $out/share/linglong/
    cp liblinghu/README.md $out/share/linglong/README-liblinghu.md
    cp linghud/README.md $out/share/linglong/README-linghud.md
  '';
  postFixup = ''
    for f in $out/libexec/linghud $out/bin/linghu-qt; do
      patchelf --set-rpath "$out/lib:${lib.makeLibraryPath [ liblinghu ]}" $f || true
    done
  '';
  meta = {
    description = "Linglong Host suite bundle (liblinghu + linghud + llctl + linghu-qt)";
    license = { shortName = "MITNC-1.1"; fullName = "MIT + No Capture License 1.1"; };
    platforms = lib.platforms.linux;
  };
}
