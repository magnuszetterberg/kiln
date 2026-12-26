# What the computer of somebody who gets Kiln has at least.
FROM ubuntu:24.04

RUN apt-get update && apt-get install -y --no-install-recommends libvulkan1 mesa-vulkan-drivers \
    && rm -rf /var/lib/apt/lists/*

ENV VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.json
