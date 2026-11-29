# Building Binote on Linux

**Not tested yet**: the Linux build was written on Windows and has not been compiled on a Linux system.

## Debian package

On Ubuntu 24.04, Linux Mint 22 or a derivative, one command installs the packages of the build, compiles and makes the package:

```bash
sh binote-app/linux/build-deb.sh
```

The package is then in `binote-app/build-linux`:

```bash
sudo apt install ./binote-app/build-linux/binote_*.deb
```

The script clones [grammar-engine](https://github.com/rebisway/grammar-engine) into the folder `grammar-engine` when it is not there, and the build downloads the dictionaries (a network is needed).

## By hand

```bash
sudo apt install build-essential cmake pkg-config git patchelf \
    libglfw3-dev libgl1-mesa-dev libx11-dev libstb-dev python3-dev zenity curl
cmake -S binote-app -B binote-app/build-linux -DCMAKE_BUILD_TYPE=Release
cmake --build binote-app/build-linux -j$(nproc)
./binote-app/build-linux/binote
```

The folder of the third party libraries of the Windows build is not needed: GLFW, OpenGL, the stb headers and Python come from the system.

## The package

It installs the program and its resources in `/usr/lib/binote` (a link in `/usr/bin`), the menu entry (Office) and the icons. The dependencies are computed from the libraries of the build, plus `python3 (>= 3.12)`; `zenity` or `kdialog` (file dialogs), `curl` (update check) and `xdg-utils` are recommended, `git`, `subversion` and `fonts-noto-cjk` suggested. Build it on the oldest system you want to support. With `patchelf`, the script `linux/portable-python.sh` makes the package independent of the version of Python: `postinst` links `libpython3.so` to the newest `libpython3.X.so.1.0` of the system (3.12 to 3.15). Without `patchelf` the package is tied to the Python of the build system.

Debian 12 has Python 3.11 only: the package does not install there.

User data (settings, history) are in `~/.config/binote`.
