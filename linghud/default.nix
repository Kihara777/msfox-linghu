{ stdenv, lib, liblinghu }:
stdenv.mkDerivation {
  pname = "linghud";
  version = "0.1.0";
  src = ./.;
  buildInputs = [ liblinghu ];
  buildPhase = "make clean && make all LIBDIR=${liblinghu}/lib LINGHU_INC=${liblinghu}/include RPATH=";
  installPhase = "make install PREFIX=$out";
  postFixup = ''
    patchelf --set-rpath ${lib.makeLibraryPath [ liblinghu ]} $out/libexec/linghud
  '';
  meta = {
    description = "Linglong Host shared daemon (privileged, state holder)";
    license = { shortName = "MITNC-1.1"; fullName = "MIT + No Capture License 1.1"; };
    platforms = lib.platforms.linux;
  };
}
