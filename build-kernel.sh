#!/bin/sh
# Ядро Linux 3.0 + мини-система BusyBox для Samsung Wave GT-S8500.
# Нужны git, wget и Docker. Телефон этот скрипт не трогает.
set -e

K=wave-kernel-omni
[ -f launcher.c ] || { echo "Положите launcher.c рядом со скриптом"; exit 1; }
[ -d $K ] || git clone --depth 1 -b android-5.1 \
    https://github.com/AMD-Grifon/android_kernel_samsung_aries.git $K

# Мини-система, которая вшивается внутрь ядра
mkdir -p $K/initramfs
wget -q -O $K/initramfs/busybox \
    https://busybox.net/downloads/binaries/1.31.0-defconfig-multiarch-musl/busybox-armv7l
echo "cd04052b8b6885f75f50b2a280bfcbf849d8710c8e61d369c533acf307eda064  $K/initramfs/busybox" | sha256sum -c -

# Экран и шрифт (шрифт берём из самого ядра)
cp launcher.c $K/initramfs/
sed -n '/fontdata_8x8\[/,/^};/p' $K/drivers/video/console/font_8x8.c |
    sed 's/fontdata_8x8\[[A-Z]*\]/fontdata_8x8[]/' > $K/initramfs/font8.h

# Первая программа, которую запустит ядро
cat > $K/initramfs/init << 'EOF'
#!/bin/sh
/bin/busybox --install -s /bin
mount -t proc proc /proc
mount -t sysfs sysfs /sys
mount -t devtmpfs devtmpfs /dev
mkdir -p /dev/pts /tmp /etc
mount -t devpts devpts /dev/pts
exec > /dev/tty0 2>&1
echo 0 > /sys/class/graphics/fb0/blank

# Сеть по USB-кабелю: телефон 192.168.2.15, компьютеру адрес выдаётся сам
A=/sys/class/android_usb/android0
echo 0 > $A/enable
echo 18d1 > $A/idVendor
echo 0a01 > $A/idProduct
echo rndis > $A/functions
echo 1 > $A/enable
sleep 1
ifconfig rndis0 192.168.2.15 netmask 255.255.255.0 up
cat > /etc/udhcpd.conf << E
interface rndis0
start 192.168.2.1
end 192.168.2.1
max_leases 1
option subnet 255.255.255.0
lease_file /tmp/leases
E
touch /tmp/leases
udhcpd /etc/udhcpd.conf
telnetd -b 192.168.2.15 -l /bin/sh

# Новую версию можно положить в /tmp/launcher без перепрошивки
while true; do
    P=/bin/launcher
    [ -x /tmp/launcher ] && P=/tmp/launcher
    $P
    sleep 3
done
EOF

cat > $K/initramfs/list << 'EOF'
dir /dev 755 0 0
nod /dev/console 600 0 0 c 5 1
dir /proc 755 0 0
dir /sys 755 0 0
dir /bin 755 0 0
file /bin/busybox /src/initramfs/busybox 755 0 0
slink /bin/sh busybox 777 0 0
file /init /src/initramfs/init 755 0 0
file /bin/launcher /src/initramfs/launcher 755 0 0
EOF

# Старому ядру нужен старый компилятор (GCC 4.7), он есть в Ubuntu 14.04
docker run --rm -v "$PWD/$K:/src" -w /src ubuntu:14.04 sh -ec '
    apt-get update -qq
    apt-get install -y -qq gcc libc6-dev gcc-arm-linux-gnueabi make bc perl xz-utils libc6-dev-armel-cross >/dev/null
    export ARCH=arm CROSS_COMPILE=arm-linux-gnueabi-
    [ -d out ] || { make mrproper; mkdir out; }
    make O=out omni_wave_defconfig; cd out

    # Переделываем настройки Android под обычный Linux
    ../scripts/config --enable DEVTMPFS --enable BLK_DEV_INITRD \
        --enable VT --enable VT_CONSOLE --enable FRAMEBUFFER_CONSOLE \
        --disable ANDROID_PARANOID_NETWORK \
        --set-str INITRAMFS_SOURCE /src/initramfs/list \
        --set-str CMDLINE "console=tty0"
    cd ..; yes "" | make O=out oldconfig

    ${CROSS_COMPILE}gcc -static -O2 -Wall -o initramfs/launcher initramfs/launcher.c
    make O=out -j$(nproc) zImage
'

Z=$K/out/arch/arm/boot/zImage
SIZE=$(stat -c %s $Z)
echo "Готово: $Z, размер $SIZE байт (в раздел boot влезает до 7864320)"
[ $SIZE -le 7864320 ] || echo "ВНИМАНИЕ: ядро слишком большое"
echo "Пока не прошивайте."
