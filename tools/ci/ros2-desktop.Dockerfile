# What `scripts/ros` runs in: the ROS 2 environment of the tests, with RViz and a keyboard to drive robots.
FROM kiln-ros2:local

RUN apt-get update && apt-get install -y --no-install-recommends \
        ros-jazzy-rviz2 ros-jazzy-teleop-twist-keyboard libgl1-mesa-dri \
    && rm -rf /var/lib/apt/lists/*
