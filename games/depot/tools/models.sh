#!/bin/bash
# Gets the open models of the arm and the sensors, and turns them into files that Kiln reads.
# usage: tools/models.sh <empty folder for the downloads>
# Needs Blender, Docker with the image that `scripts/ci` builds for ROS 2, and a built build/local/kiln.
set -e
GAME=$(cd "$(dirname "$0")/.." && pwd)
TOOLS=$GAME/tools
KILN=$GAME/../../build/local/kiln
WORK=$(mkdir -p "$1" && cd "$1" && pwd)
RAW=https://raw.githubusercontent.com
blend() { blender -b --factory-startup --disable-autoexec --python "$@" > /dev/null; }

# The versions that the files in meshes/ were made from.
UR=d2d53bb3dd80ff343852c01464474fd2aee18453
VELODYNE=3d0a21fa87c5bbfe3a6692e6fbe1176220989319
REALSENSE=960306819f45006ca3f903aa046bed32c509679a
TURTLEBOT3=328f6c97d369e60ee237a49ee5362946e169954b

mkdir -p "$WORK/ur" "$WORK/velodyne" "$WORK/realsense" "$WORK/turtlebot3" "$WORK/out"
git -C "$WORK/ur" init -q
git -C "$WORK/ur" fetch -q --depth 1 https://github.com/UniversalRobots/Universal_Robots_ROS2_Description.git $UR
git -C "$WORK/ur" checkout -q FETCH_HEAD
[ -d "$WORK/velodyne/.git" ] || git clone -q https://bitbucket.org/DataspeedInc/velodyne_simulator.git "$WORK/velodyne"
git -C "$WORK/velodyne" checkout -q $VELODYNE
curl -sfL -o "$WORK/realsense/d455.stl" $RAW/realsenseai/realsense-ros/$REALSENSE/realsense2_description/meshes/d455.stl
curl -sfL -o "$WORK/turtlebot3/lds.stl" $RAW/ROBOTIS-GIT/turtlebot3/$TURTLEBOT3/turtlebot3_description/meshes/sensors/lds.stl

# In the container: the URDF file of the UR10e from its xacro files, and glTF files from the Collada files,
# which neither Kiln nor Blender 5 reads.
docker run --rm -v "$WORK:/work" kiln-ros2:local bash -c '
    set -e
    source /opt/ros/jazzy/setup.bash
    apt-get update -qq > /dev/null && apt-get install -y -qq assimp-utils ros-jazzy-xacro > /dev/null 2>&1
    mkdir -p /tmp/ws/src && cp -r /work/ur /tmp/ws/src/ur_description
    cd /tmp/ws && colcon build --packages-select ur_description > /dev/null && source install/setup.bash
    mkdir -p /work/out/ur10e /work/out/vlp16
    xacro src/ur_description/urdf/ur.urdf.xacro ur_type:=ur10e name:=ur10e > /work/out/ur10e.urdf
    for part in base shoulder upperarm forearm wrist1 wrist2 wrist3; do
        assimp export /work/ur/meshes/ur10e/visual/$part.dae /work/out/ur10e/$part.glb -fglb2 -jiv -tri -gsn > /dev/null
    done
    for part in VLP16_base_1 VLP16_base_2 VLP16_scan; do
        assimp export /work/velodyne/velodyne_description/meshes/$part.dae /work/out/vlp16/$part.glb -fglb2 -jiv -tri -gsn > /dev/null
    done
    chown -R '"$(id -u):$(id -g)"' /work/out'

# The arm: 40% of the triangles of what people see, the collision shapes as they are, and a prefab from the URDF.
URDF=$WORK/urdf/ur_description/meshes/ur10e
rm -rf "$WORK/urdf" && mkdir -p "$URDF/visual" "$URDF/collision"
for part in base shoulder upperarm forearm wrist1 wrist2 wrist3; do
    blend "$TOOLS/lighter.py" -- "$WORK/out/ur10e/$part.glb" "$URDF/visual/$part.glb" 0.4 zup
done
cp "$WORK"/ur/meshes/ur10e/collision/*.stl "$URDF/collision/"
sed 's#visual/\([a-z0-9]*\)\.dae#visual/\1.glb#' "$WORK/out/ur10e.urdf" > "$WORK/urdf/ur10e.urdf"
rm -f "$GAME"/prefabs/ur10e.prefab.json "$GAME"/meshes/ur10e/*.glb "$GAME"/meshes/ur10e/*.stl
(cd "$GAME" && "$KILN" import "$WORK/urdf/ur10e.urdf" prefabs/ur10e.prefab.json --fixed)

# The sensors, placed as their URDF files place them. The origin of each is where it measures from.
SENSORS=$GAME/meshes/sensors
VLP=$WORK/out/vlp16
blend "$TOOLS/sensor.py" -- "$SENSORS/vlp16.glb" 1 "$VLP/VLP16_base_1.glb" 1 0 0 -0.0377 -1.5707963 0 0 \
    "$VLP/VLP16_base_2.glb" 1 0 0 -0.0377 -1.5707963 0 0 "$VLP/VLP16_scan.glb" 1 0 0 -0.0377 -1.5707963 0 0
blend "$TOOLS/sensor.py" -- "$SENSORS/lds.glb" 0.55 "$WORK/turtlebot3/lds.stl" 0.001 0 0 0 0 0 0
blend "$TOOLS/sensor.py" -- "$SENSORS/d455.glb" 0.12 "$WORK/realsense/d455.stl" 0.001 0.00465 0 0 1.5707963 0 1.5707963
