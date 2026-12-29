# Depot

![A robot arm lifting a crate off a conveyor, with a drone above](../../docs/images/depot.jpg)

A small automated warehouse for ROS 2. Crates come down a conveyor, a UR10e arm lifts them onto a rover, the rover drives them through a sliding gate and tips them into a bin, and a drone flies inspection rounds overhead. Everything runs by itself until another node takes over a robot. When the messages stop, the robot goes back to work.

Without ROS 2 it is just a scene to watch:

```
kiln run --project games/depot
```

Keys 1 to 4 choose a view, 0 cycles through them, and F11 fills the screen.

## With ROS 2

On Linux, `scripts/ros` runs any command in a container with ROS 2 Jazzy and a Kiln that is built for it, so only Docker is needed. Use one terminal for each:

```
scripts/ros kiln run --ros --project games/depot
scripts/ros rviz2 -d games/depot/ros/depot.rviz
scripts/ros python3 games/depot/ros/drive_by_lidar.py
```

Add `--headless` to run without a window. With ROS 2 Jazzy installed, build Kiln with `-DKILN_ENABLE_ROS2=ON` instead, and leave out `scripts/ros`.

| Example node | What it does |
|---|---|
| `ros/drive_by_lidar.py` | Drives the rover around using nothing but its laser scan |
| `ros/move_arm.py` | Lifts the waiting crate, shows it around, and puts it back |
| `ros/fly_drone.py` | Takes off, flies a circle, and lands |

To drive by hand:

```
scripts/ros ros2 run teleop_twist_keyboard teleop_twist_keyboard --ros-args -r cmd_vel:=/rover/cmd_vel
```

## From another computer

The simulation is an ordinary ROS 2 node named `/kiln`, so nodes on other computers find it as they find any other.

* Both computers need the same `ROS_DOMAIN_ID` (0 unless you set one) and the same network
* Discovery uses multicast, which many Wi-Fi and office networks block. If `ros2 topic list` shows nothing on the other computer, set `ROS_STATIC_PEERS` to the other one's address on both, and open UDP ports 7400 to 7500 in the firewall (for domain 0; every domain after it is 250 higher)
* `scripts/ros` passes `ROS_DOMAIN_ID`, `ROS_STATIC_PEERS`, `ROS_AUTOMATIC_DISCOVERY_RANGE`, and `RMW_IMPLEMENTATION` on, and uses the network of the computer itself
* Start nodes with `use_sim_time`, because `/clock` has the time of the simulation
* The sensors send reliably, so RViz and `ros2 topic echo` work with their defaults. Pictures are not compressed: the three image topics need about 370 Mbit/s when all are watched, so use a cable for those. Nothing is drawn or sent for a sensor that nobody listens to

Then copy `ros/depot.rviz` and the example nodes to the other computer, and run them there.

## Topics

| Topic | Type | |
|---|---|---|
| `/rover/cmd_vel` | `geometry_msgs/Twist` | In: drives the rover. It goes back to its round 3 seconds after the last message |
| `/rover/odom` | `nav_msgs/Odometry` | |
| `/rover/imu` | `sensor_msgs/Imu` | |
| `/rover/scan` | `sensor_msgs/LaserScan` | The low lidar at the front |
| `/rover/velodyne_points` | `sensor_msgs/PointCloud2` | The lidar on the mast |
| `/rover/camera/image_raw`, `/rover/camera/depth/image_raw`, `/rover/camera/camera_info` | `sensor_msgs/Image`, `CameraInfo` | The camera on the head, which pans and tilts |
| `/rover/joint_states`, `/rover/joint_command` | `sensor_msgs/JointState` | `head_pan`, `head_tilt`, and `bed_tilt` |
| `/arm/joint_states`, `/arm/joint_command` | `sensor_msgs/JointState` | The six joints, named as in the URDF file of the UR10e. The arm goes back to work 4 seconds after the last command |
| `/arm/suction` | `std_msgs/Bool` | In: the suction cup, which holds a crate that it touches |
| `/drone/cmd_vel` | `geometry_msgs/Twist` | In: flies the drone, with `linear.z` for climbing. It goes back to its rounds 3 seconds after the last message |
| `/drone/odom`, `/drone/imu` | `nav_msgs/Odometry`, `sensor_msgs/Imu` | |
| `/drone/camera/image_raw`, `/drone/camera/camera_info` | `sensor_msgs/Image`, `CameraInfo` | Looks ahead and down |
| `/gate/joint_states`, `/gate/joint_command` | `sensor_msgs/JointState` | `gate_slide`, in meters |
| `/conveyor/running` | `std_msgs/Bool` | False while a crate waits at the end, or while another node moves the arm |
| `/depot/delivered` | `std_msgs/Int32` | Crates in the bin |
| `/clock`, `/tf`, `/tf_static` | | The frames are named after the entities, such as `rover/velodyne`, below `world` |

The services of `simulation_interfaces` pause, step, and reset the simulation, and place or remove entities.

## Sensors

The sensors are modeled on real ones that have open descriptions in the ROS 2 world. They measure a perfect world, without noise.

| Sensor | Here | The real one |
|---|---|---|
| Velodyne VLP-16 | 16 rings from -15° to 15°, 900 points per turn, 10 turns per second, 0.4 to 100 m | The same rings, up to 100 m, with 1800 points per turn at that speed |
| ROBOTIS LDS-02 | 270 rays over the 270° that the rover's body leaves free, 10 scans per second, 0.16 to 8 m | 360° with one ray per degree |
| Intel RealSense D455 | Color and depth, 640 by 480, 15 pictures per second, 58° high | 87° by 58° for depth, up to 1280 by 720, best up to 6 m |

## Credits

The arm and the sensors are open models, converted to glTF with fewer triangles. `tools/models.sh` has the exact steps, and `licenses` has the license of each.

| Files | From | License |
|---|---|---|
| `meshes/ur10e`, `prefabs/ur10e.prefab.json` | [Universal_Robots_ROS2_Description](https://github.com/UniversalRobots/Universal_Robots_ROS2_Description) at `d2d53bb`, by Universal Robots A/S and the authors of `ur_description` | BSD-3-Clause |
| `meshes/sensors/vlp16.glb` | `velodyne_description` in [velodyne_simulator](https://bitbucket.org/DataspeedInc/velodyne_simulator) at `3d0a21f`, copyright 2015-2021 Dataspeed Inc. | BSD |
| `meshes/sensors/d455.glb` | `realsense2_description` in [realsense-ros](https://github.com/realsenseai/realsense-ros) at `9603068`, copyright RealSense, Inc. | Apache-2.0 |
| `meshes/sensors/lds.glb` | `turtlebot3_description` in [turtlebot3](https://github.com/ROBOTIS-GIT/turtlebot3) at `328f6c9`, by ROBOTIS | Apache-2.0 |

Changes to those files: the arm's visible parts went from Collada to glTF with 40% of their triangles, and its collision shapes are unchanged. The three parts of the VLP-16 became one file. The D455 keeps 12% and the LDS 55% of their triangles, in meters instead of millimeters.

Everything else was made for this demo, with [Sculta](https://github.com/wrong-nebula/sculta) for the meshes.

## How it is made

| Path | Contents |
|---|---|
| `scripts/conveyor.lua` | Moves the crates, stops while one waits or another node has the arm, and makes new ones |
| `scripts/arm.lua` | Works out the joint angles for a place, and picks and places |
| `scripts/rover.lua` | Drives the round, waits for the gate, and tips the bed |
| `scripts/gate.lua`, `drone.lua`, `depot.lua` | The gate, the drone, and the count, the text, and the views |
| `tests/depot.test.lua` | What must keep working, without ROS 2 |
| `tools/make_scene.py` | Writes the scene, the prefabs, and the materials |
| `tools/models.sh`, `lighter.py`, `sensor.py` | Fetch and convert the open models |
| `../../tests/ros/depot_launch_test.py` | Starts the depot, and talks to it as other nodes do |
