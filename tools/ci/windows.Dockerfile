# Builds Kiln for Windows on Linux, and runs it with Wine and a software Vulkan driver. Debian 13,
# because the MinGW of Ubuntu 24.04 only has a C library that Windows keeps for old programs.
FROM debian:trixie-slim

RUN apt-get update && apt-get install -y --no-install-recommends \
        python3 cmake ninja-build glslang-tools g++-mingw-w64-ucrt64 \
        wine wine64 libvulkan1 mesa-vulkan-drivers xvfb xauth \
    && rm -rf /var/lib/apt/lists/*

# Without questions about programs for .NET and websites, which Kiln does not need.
ENV WINEPREFIX=/tmp/home/wine WINEDEBUG=-all WINEDLLOVERRIDES=mscoree,mshtml=
ENV VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.json
# Programs for Windows cannot load the layers of Linux. The other containers have them.
ENV KILN_TEST_VALIDATION=0
WORKDIR /kiln
