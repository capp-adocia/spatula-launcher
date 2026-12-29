# spatula-launcher
> 非官方启动器

## 使用

在[GitHub Releases](https://github.com/capp-adocia/spatula-launcher/releases)下载与你的系统版本对应的DEB。deb包含以下五个`amd64`目标。

| 系统 | <Version>安装包 |
| --- | --- |
| Ubuntu 22.04 | `spatula-launcher_ubuntu-22.04_amd64.deb` |
| Ubuntu 24.04 | `spatula-launcher_ubuntu-24.04_amd64.deb` |
| Ubuntu 26.04 | `spatula-launcher_ubuntu-26.04_amd64.deb` |
| Debian 12 | `spatula-launcher_debian-12_amd64.deb` |
| Debian 13 | `spatula-launcher_debian-13_amd64.deb` |

在下载目录中用`apt`安装。例如Ubuntu 24.04用户执行：

```bash
sudo apt install ./spatula-launcher_ubuntu-24.04_amd64.deb
```

## 本地构建运行

```bash
# 更新并安装开发依赖
sudo apt update
sudo apt install -y build-essential cmake git pkg-config autoconf automake libtool autopoint
sudo apt install -y libgl1-mesa-dev libglu1-mesa-dev
sudo apt install -y libssl-dev
sudo apt install -y libarchive-dev zlib1g-dev
sudo apt install -y libc6-i386
sudo apt install -y \
    libasound2-dev libpulse-dev libaudio-dev libfribidi-dev \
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


> 运行截图：
![启动器截图](assets/image/spatula-launcher.png)

![ubuntu22.04虚拟机运行时截图](assets/image/ubuntu22.04_vm_runtime.png)

## 关于

有什么问题可以在通过2636427505@qq.com联系我
