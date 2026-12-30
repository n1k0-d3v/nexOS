Supports Linux and Mac OS(not tested) 
(you can download the code but in code the first alpha version)

Instalation:1. install bada 2.0 (needs a windows pc) 
2.enter *#7465625# and check network lock status,if you have on lock status you can't install the kernel,if it off you can install this
3. download the .sh file and run it in terminal with sudo (if error with docker instal it (sudo apt install docker.io))
4.install twrp 

5. sudo apt install adb
cd ~/wave/wave-kernel-omni/out/arch/arm/boot
sudo adb devices
sudo adb push zImage /tmp/zImage
sudo adb shell ls -l /tmp/zImage

or use this: sudo adb shell flash_image boot /tmp/zImage
sudo adb reboot
