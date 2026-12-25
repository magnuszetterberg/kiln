# Reference Linux environment for Kiln: Ubuntu 24.04 with a software Vulkan driver.
FROM ubuntu:24.04

RUN apt-get update && apt-get install -y --no-install-recommends \
        ca-certificates git python3 \
        cmake ninja-build ccache gcc g++ clang clang-format \
        glslang-tools \
        libvulkan1 mesa-vulkan-drivers vulkan-tools vulkan-validationlayers \
        libwayland-dev libxkbcommon-dev xorg-dev \
    && rm -rf /var/lib/apt/lists/*

# A virtual display, for the window tests.
RUN apt-get update && apt-get install -y --no-install-recommends xvfb xauth \
        libgl1 libxcursor1 libxi6 libxinerama1 libxrandr2 \
    && rm -rf /var/lib/apt/lists/*

# Only the software driver is used, so results do not depend on the host GPU.
ENV VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.json
WORKDIR /kiln
