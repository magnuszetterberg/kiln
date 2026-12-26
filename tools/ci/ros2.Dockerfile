# Environment for the optional ROS 2 module: Ubuntu 24.04 with ROS 2 Jazzy and a software Vulkan
# driver.
FROM ros:jazzy-ros-base

RUN apt-get update && apt-get install -y --no-install-recommends \
        cmake ninja-build ccache g++ glslang-tools \
        libvulkan1 mesa-vulkan-drivers vulkan-validationlayers \
        libwayland-dev libxkbcommon-dev xorg-dev \
        xvfb xauth libgl1 libxcursor1 libxi6 libxinerama1 libxrandr2 \
        ros-jazzy-simulation-interfaces ros-jazzy-nav-msgs ros-jazzy-sensor-msgs ros-jazzy-tf2-msgs \
    && rm -rf /var/lib/apt/lists/*

ENV VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.json
WORKDIR /kiln
