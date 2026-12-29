#!/bin/sh
# Ядро Linux 3.0 + мини-система BusyBox для Samsung Wave GT-S8500.
# Нужны git, wget и Docker. Телефон этот скрипт не трогает.
set -e

K=wave-kernel-omni
[ -d $K ] || git clone --depth 1 -b android-5.1 \
    https://github.com/AMD-Grifon/android_kernel_samsung_aries.git $K

# Мини-система, которая вшивается внутрь ядра
mkdir -p $K/initramfs
wget -q -O $K/initramfs/busybox \
    https://busybox.net/downloads/binaries/1.31.0-defconfig-multiarch-musl/busybox-armv7l
echo "cd04052b8b6885f75f50b2a280bfcbf849d8710c8e61d369c533acf307eda064  $K/initramfs/busybox" | sha256sum -c -

# Первая программа, которую запустит ядро (консоль не умеет кириллицу)
cat > $K/initramfs/init << 'EOF'
#!/bin/sh
/bin/busybox --install -s /bin
mount -t proc proc /proc
mount -t sysfs sysfs /sys
mount -t devtmpfs devtmpfs /dev
exec > /dev/tty0 2>&1
echo 0 > /sys/class/graphics/fb0/blank
clear
echo "Linux is running on Wave!"
uname -r
echo "Input devices:"
grep Name /proc/bus/input/devices
while true; do
    echo "uptime: $(cut -d. -f1 /proc/uptime) s"
    sleep 5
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
EOF

# Старому ядру нужен старый компилятор (GCC 4.7), он есть в Ubuntu 14.04
docker run --rm -v "$PWD/$K:/src" -w /src ubuntu:14.04 sh -ec '
    apt-get update -qq
    apt-get install -y -qq gcc libc6-dev gcc-arm-linux-gnueabi make bc perl xz-utils >/dev/null
    export ARCH=arm CROSS_COMPILE=arm-linux-gnueabi-
    make omni_wave_defconfig

    # Переделываем настройки Android под обычный Linux
    ./scripts/config --enable DEVTMPFS --enable BLK_DEV_INITRD \
        --enable VT --enable VT_CONSOLE --enable FRAMEBUFFER_CONSOLE \
        --disable ANDROID_PARANOID_NETWORK \
        --set-str INITRAMFS_SOURCE /src/initramfs/list \
        --set-str CMDLINE "console=tty0"
    yes "" | make oldconfig

    make -j$(nproc) zImage
'

Z=$K/arch/arm/boot/zImage
SIZE=$(stat -c %s $Z)
echo "Готово: $Z, размер $SIZE байт (в раздел boot влезает до 7864320)"
[ $SIZE -le 7864320 ] || echo "ВНИМАНИЕ: ядро слишком большое"
echo "Пока не прошивайте."
