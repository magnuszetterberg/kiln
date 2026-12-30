# Stands in for a computer with Windows: Wine, and a software Vulkan driver.
FROM debian:trixie-slim

RUN apt-get update && apt-get install -y --no-install-recommends \
        python3 wine wine64 libvulkan1 mesa-vulkan-drivers \
    && rm -rf /var/lib/apt/lists/*

ENV WINEPREFIX=/tmp/wine WINEDEBUG=-all WINEDLLOVERRIDES=mscoree,mshtml=
ENV VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.json
