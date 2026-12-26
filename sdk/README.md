# SDK side

The mod builds as part of [ZHMModSDK](https://github.com/OrfeasZ/ZHMModSDK). The source is in `Mods/` of this repo.
The few changes to the SDK itself are in `aimassist.patch`.

One-time setup, on Windows:

    git clone --recursive https://github.com/OrfeasZ/ZHMModSDK.git
    cd ZHMModSDK
    git checkout -b hitman-hack a3e3621f
    git submodule update --init --recursive
    git apply <this repo>\sdk\aimassist.patch

Build from this repo (never installs into the game folder):

    build-aim.bat [SDK folder]

Needs Visual Studio 2026 and Rust nightly (`rustup toolchain install nightly`).

After changing SDK files, commit them in the SDK clone and regenerate the patch:

    git diff a3e3621f HEAD --output=<this repo>\sdk\aimassist.patch
