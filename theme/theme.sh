#!/usr/bin/env bash
# Only prepare the skin in a new, private temporary tree.
set -eu -o pipefail
test "$(id -u)" != 0
test "$(stat -f -c %T /tmp)" = tmpfs
(cd /prior && sha256sum -c - <<'PINS'
4d9c09b8c09f153737cd77fdd4c73299dcaf987c3ea3d918450372dad86c0c92  Ui/App.c
4b8b5875ce80008c757c15f7c320ba0efc97e5e14a83a474f3220912fba8a183  Ui/DeveloperOptions.c
5630cc2eefdb37a7cd0f6b22a0471c427dec363c826926fadbf45b6a233b82f8  Ui/Lang/ZhHans.c
80a1cee5d5514dc9c3f3c1d5587272de62b0d851a57006c77ab2d7218cd87ca4  Efi/MenuHost.c
13aa497c8871b66ecc2ac97dc77fe48eacc0b6d915dd17c4688d25df52f0629a  Efi/Input.c
49c8f5007f258644540ca7d2d0adc4db0666dd4e5cb142dd11a6f0957b62716c  Core/Settings.c
3308e15688195cd9d849489d970d7452c5938d57c6772402aced43fe0d138b64  Menu/Menu.c
201e6dab3758014465c5d1b21317d56812acba69dc18e1a4900db9f79a610db9  Menu/Main.c
8f03598622511f57fc8c54b54c6bf1b2a7decc47309575ed1445b9a9eaacb550  View/View.c
6c74fcbea259c174dc44fd69b456428b7f140892194351a1aa2c3998dc6751a5  Scripts/mkfont.py
77cea532f922c8c6c754b290a09aff29d2ebe25830b9ef14af7f2252ddc8cf64  Makefile
043ba18f4b9469768f591358e092e89344a2ca7703070d297655258faf6e5608  Ui/Ui.h
4efc64c88f8c1b69e4514f8d861c2227569abdab6641f7492a8377357be042e9  Ui/Lang.h
8fb082517a5bba20c0b149e22b956722f17d27f747e86c5412058a9bff8a33fe  Ui/Lang.c
1a4814250cc0e6d24a89c50e13ef2d32fac9f2673ae02f82bb6ccc371aade867  Ui/Lang/En.c
5ac3b309c29180777ddcfea2b66772bf90a4ce18a13cf34a363a00d426ce4f98  Sim/Main.c
d6cdca8ca9d5db7038f62ae59c8387480346286422141261964182c494456de2  Core/SysInfoText.c
8d03417ed1678bd4af5cfa005ba48dab3d5a598329119e3d7002cd098eb56ac9  Efi/SysInfo.c
a696d29122b4b76ea4ec42b3a137e7590ed17567a9be98f3d9ee39a057f8cf02  Core/Soc.c
3c30dc0a66c41289918055f28cf310c5b49802bd7dc47fb0e0ffdd548baca005  Gfx/Font.c
febe34b60b5511fa232c49edbd51e708ad5b0d8acd1af477f8bd94b75b87565e  Gfx/Gfx.h
2dbb443c3842a07052b7bf45eb9441e1ef19047ab623268113b52594d0c657f7  View/Frame.c
PINS
)
set -eu; cd /tmp;umask 077
test ! -e /tmp/star-menu
mkdir -p /tmp/star-menu/{build,Assets}
cd /prior
cp -R Base Core Gfx Efi Ui Menu Boot Host Rt View Scripts Sim VERSION Makefile /tmp/star-menu/
cd /tmp/star-menu
ln -s /microui build/microui
if [[ ${1:-} != preview ]]; then
    # FABL extends the upstream menu protocol with battery status.
    cp -R "$EDK" build/edk2
    cp -R "$OABL/Abl/QcomModulePkg/Include/." build/edk2/QcomModulePkg/Include/
    cp /prior/Abl/QcomModulePkg/Include/Protocol/OpenAblMenuHost.h build/edk2/QcomModulePkg/Include/Protocol/
fi
cp /star/StarChart.h View/
patch --batch -F0 -p1 < /star/star.patch
echo '39ad71264b588165b469e35e6afb162a378dacd1f95348160240ba9038ac3009  /fonts/WenKai.ttf'|sha256sum -c -
echo 'e567c26ee6b576ab1d94e439ff42979492a4e0b29bab4f0c2713c9e0b27b05d2  /tiny/stb_truetype_htcw.h'|sha256sum -c -
cp /tiny/stb_truetype_htcw.h Gfx/
cp /star/typeface.py Scripts/
patch --batch -F0 -p1 < /star/font.patch
cp /star/Sails.h View/
cp /star/Appearance.h Ui/
patch --batch -F0 -p1 < /star/denial.patch
cp /fonts/WenKai.ttf Assets/LXGWWenKai-Regular.ttf
cp /star/VERSION VERSION
test "$(cat VERSION)" = 0.1
python3 -B /device/dual_menu.py
if [[ ${1:-} == preview ]]; then
    exec python3 -B /device/check_layout.py --preview
fi
make -s -j4 FEATURES=diagnostic-menu sim all >/tmp/star-menu/build.log 2>&1 || { tail -15 /tmp/star-menu/build.log|cut -c1-200; exit 1; }
cat VERSION;ls -lh build/menu/*.efi;sha256sum build/menu/*.efi; ls -d build/obj/[0-9]*
