# spatula-launcher
> 非官方启动器

## 使用

目前仅打包了debian13和ubuntu22.04的deb，deb包在Release链接

## 本地构建运行

```bash
# 更新并安装开发依赖
sudo apt update
sudo apt install build-essential cmake git pkg-config
sudo apt install libgl1-mesa-dev libglu1-mesa-dev
sudo apt install libssl-dev
sudo apt install libarchive-dev zlib1g-dev
sudo apt install libc6-i386
sudo apt install libasound2-dev libpulse-dev libaudio-dev libfribidi-dev \
    libjack-dev libsndio-dev libx11-dev libxext-dev libxrandr-dev libxcursor-dev \
    libxfixes-dev libxi-dev libxss-dev libxtst-dev libxkbcommon-dev libdrm-dev libgbm-dev \
    libgles2-mesa-dev libegl1-mesa-dev libdbus-1-dev libibus-1.0-dev libudev-dev libthai-dev \
    libusb-1.0-0-dev libpipewire-0.3-dev libwayland-dev libdecor-0-dev liburing-dev
```

```bash
# 执行start.sh
chmod +x start.sh
# 构建并编译，默认是RelWithDebInfo
./start.sh
# 运行
./start.sh run
```

运行截图：
![ubuntu22.04虚拟机运行时截图](assets/image/ubuntu22.04_vm_runtime.png)

## 关于

有什么问题可以在通过2636427505@qq.com联系我
