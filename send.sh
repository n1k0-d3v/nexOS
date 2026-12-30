#!/bin/sh
# Собирает launcher.c и запускает на телефоне по USB, без перепрошивки.
set -e
D=wave-kernel-omni/initramfs
cp launcher.c $D/
docker build -q -t wave-cc - << 'EOF'
FROM ubuntu:14.04
RUN apt-get update && apt-get install -y gcc-arm-linux-gnueabi libc6-dev-armel-cross
EOF
docker run --rm -v "$PWD/$D:/src" -w /src wave-cc \
    arm-linux-gnueabi-gcc -static -O2 -Wall -o launcher launcher.c

# --- Wi-Fi: прошивка чипа, настройки, wpa_supplicant ---
W=wave-wifi
mkdir -p $W
G=https://raw.githubusercontent.com
get() { [ -s $W/$1 ] || { wget -q -O $W/$1.part $2 && mv $W/$1.part $W/$1; }; }
get fw.bin $G/AMD-Grifon/android_vendor_samsung_wave/android-5.0/proprietary/fw_bcm4329.bin
get nvram.txt $G/Badadroid/android_device_samsung_wave/android-5.1/prebuilt/nvram_net_s8500.txt

[ -f $W/nl80211.ok ] || docker run --rm -v "$PWD/$W:/out" ubuntu:14.04 sh -ec '
    sed -n "s/^deb /deb-src /p" /etc/apt/sources.list > /etc/apt/sources.list.d/src.list
    apt-get update -qq
    apt-get install -y -qq gcc-arm-linux-gnueabi libc6-dev-armel-cross make dpkg-dev flex bison >/dev/null
    cd /tmp; apt-get source -qq wpa libnl3 >/dev/null

    # libnl нужна для nl80211: только так этот драйвер умеет искать сети
    cd libnl3-*
    ./configure --host=arm-linux-gnueabi LDFLAGS=-static --prefix=/tmp/nl --disable-shared --enable-static --disable-cli >/dev/null
    make -s install >/dev/null

    cd ../wpa-*/wpa_supplicant
    printf "%s\n" CONFIG_DRIVER_NL80211=y CONFIG_LIBNL32=y CONFIG_CTRL_IFACE=y CONFIG_TLS=internal CONFIG_INTERNAL_LIBTOMMATH=y \
        "CFLAGS += -I/tmp/nl/include/libnl3" "LIBS += -L/tmp/nl/lib -lnl-genl-3 -lnl-3 -lm -lpthread" > .config
    make -s CC=arm-linux-gnueabi-gcc LDFLAGS="-static -L/tmp/nl/lib" wpa_supplicant wpa_cli
    cp wpa_supplicant wpa_cli /out/
    touch /out/nl80211.ok
'

cat > $W/wifi.sh << 'EOF'
#!/bin/sh
D=/tmp/wifi
start() {
    killall wpa_supplicant 2>/dev/null
    sleep 1
    $D/wpa_supplicant -B -Dnl80211 -iwlan0 -c/tmp/wpa.conf
}
case $1 in
on)
    pidof wpa_supplicant >/dev/null && exit 0
    mkdir -p /system/vendor/firmware
    cp $D/nvram.txt /system/vendor/firmware/nvram_net.txt
    echo $D/fw.bin > /sys/module/bcmdhd/parameters/firmware_path
    ifconfig wlan0 up || exit 1
    [ -f /tmp/wpa.conf ] || echo ctrl_interface=/tmp/wpa > /tmp/wpa.conf
    start ;;
connect)
    killall udhcpc 2>/dev/null
    start
    udhcpc -b -i wlan0 -s $D/dhcp.sh ;;
esac
EOF

cat > $W/dhcp.sh << 'EOF'
#!/bin/sh
[ "$1" = bound ] || [ "$1" = renew ] || exit 0
ifconfig $interface $ip netmask $subnet
[ -n "$router" ] && route add default gw ${router%% *} dev $interface
[ -n "$dns" ] && echo "nameserver ${dns%% *}" > /etc/resolv.conf
EOF

cp $D/launcher $W/
python3 -m http.server 8000 --bind 192.168.2.1 --directory $W >/dev/null &
SERVER=$!
trap 'kill $SERVER' EXIT
(sleep 1
 echo 'killall wpa_supplicant; mkdir -p /tmp/wifi; cd /tmp/wifi; for f in launcher fw.bin nvram.txt wpa_supplicant wpa_cli wifi.sh dhcp.sh; do wget -q -O $f http://192.168.2.1:8000/$f; done; chmod +x launcher wpa_* *.sh; cp launcher /tmp/launcher; cd /; killall launcher'
 sleep 15
 echo exit) | telnet 192.168.2.15 || true
