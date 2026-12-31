# 给 LinghuCast 用的 wpa_supplicant：非持久邀请时，若本端已在跑该组 GO，
# 直接接受并带 group BSSID（wpa_supplicant/p2p_supplicant.c 的 wpas_invitation_process）。
{ pkgs }:
pkgs.wpa_supplicant.overrideAttrs (old: {
  postPatch = (old.postPatch or "") + ''
    patch -p1 < ${./wpa-invite.patch}
  '';
})
