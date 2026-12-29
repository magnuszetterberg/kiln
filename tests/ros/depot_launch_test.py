"""Starts the depot of `games/depot` without a window, and uses it as nodes on another computer do.

Run with `launch_test tests/ros/depot_launch_test.py`, with the path of the program in KILN_PROGRAM.
"""

import math
import os
import time
import unittest
from pathlib import Path

import launch
import launch_testing.actions
import launch_testing.asserts
import rclpy
from geometry_msgs.msg import Twist
from nav_msgs.msg import Odometry
from rclpy.qos import QoSProfile
from sensor_msgs.msg import Image, JointState, LaserScan, PointCloud2
from simulation_interfaces.msg import Result
from simulation_interfaces.srv import ResetSimulation
from std_msgs.msg import Int32

GAME = Path(__file__).resolve().parents[2] / "games" / "depot"
ARM_JOINTS = {"shoulder_pan_joint", "shoulder_lift_joint", "elbow_joint", "wrist_1_joint", "wrist_2_joint",
              "wrist_3_joint"}
# RViz and most other programs ask for every message, which the sensors of the depot offer.
EVERY_MESSAGE = QoSProfile(depth=2)


def generate_test_description():
    kiln = launch.actions.ExecuteProcess(
        cmd=[os.environ["KILN_PROGRAM"], "run", "--ros", "--headless", "--project", str(GAME)],
        output="screen")
    return launch.LaunchDescription([kiln, launch_testing.actions.ReadyToTest()]), {"kiln": kiln}


class TestDepot(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        rclpy.init()
        cls.node = rclpy.create_node("depot_test")

    @classmethod
    def tearDownClass(cls):
        cls.node.destroy_node()
        rclpy.shutdown()

    def setUp(self):
        self.subscriptions = []
        # Every test begins with the depot as it is at the start.
        client = self.node.create_client(ResetSimulation, "reset_simulation")
        self.assertTrue(client.wait_for_service(timeout_sec=30), "no service reset_simulation")
        future = client.call_async(ResetSimulation.Request())
        self.wait_until(future.done, "reset_simulation")
        self.assertEqual(future.result().result.result, Result.RESULT_OK)
        self.node.destroy_client(client)

    def tearDown(self):
        for subscription in self.subscriptions:
            self.node.destroy_subscription(subscription)

    def wait_until(self, condition, what, seconds=30):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            rclpy.spin_once(self.node, timeout_sec=0.05)
            if condition():
                return
        self.fail(f"waited {seconds} s for {what}")

    def listen(self, message_type, topic):
        """Returns a list that gets all messages of a topic."""
        messages = []
        self.subscriptions.append(
            self.node.create_subscription(message_type, topic, messages.append, EVERY_MESSAGE))
        return messages

    def receive(self, message_type, topic, condition=lambda message: True):
        """Waits for a message for which the condition holds."""
        messages = self.listen(message_type, topic)
        self.wait_until(lambda: any(condition(message) for message in messages), topic)
        return next(message for message in messages if condition(message))

    def test_every_robot_has_its_topics(self):
        wanted = {
            "/rover/cmd_vel": "geometry_msgs/msg/Twist", "/rover/odom": "nav_msgs/msg/Odometry",
            "/rover/imu": "sensor_msgs/msg/Imu", "/rover/scan": "sensor_msgs/msg/LaserScan",
            "/rover/velodyne_points": "sensor_msgs/msg/PointCloud2",
            "/rover/camera/image_raw": "sensor_msgs/msg/Image",
            "/rover/camera/depth/image_raw": "sensor_msgs/msg/Image",
            "/rover/camera/camera_info": "sensor_msgs/msg/CameraInfo",
            "/rover/joint_states": "sensor_msgs/msg/JointState",
            "/rover/joint_command": "sensor_msgs/msg/JointState",
            "/arm/joint_states": "sensor_msgs/msg/JointState", "/arm/joint_command": "sensor_msgs/msg/JointState",
            "/arm/suction": "std_msgs/msg/Bool", "/gate/joint_states": "sensor_msgs/msg/JointState",
            "/drone/cmd_vel": "geometry_msgs/msg/Twist", "/drone/odom": "nav_msgs/msg/Odometry",
            "/drone/imu": "sensor_msgs/msg/Imu", "/drone/camera/image_raw": "sensor_msgs/msg/Image",
            "/conveyor/running": "std_msgs/msg/Bool", "/depot/delivered": "std_msgs/msg/Int32",
        }

        def missing():
            found = dict(self.node.get_topic_names_and_types())
            return {topic for topic, kind in wanted.items() if found.get(topic) != [kind]}

        self.wait_until(lambda: not missing(), "the topics of the depot")
        self.assertEqual(self.receive(Int32, "depot/delivered").data, 0)

    def test_the_lidars_see_the_hall(self):
        scan = self.receive(LaserScan, "rover/scan")
        self.assertEqual(scan.header.frame_id, "rover/base_scan")
        self.assertEqual(len(scan.ranges), 270)
        self.assertAlmostEqual(scan.angle_min, math.radians(-135), places=3)
        near = [distance for distance in scan.ranges if math.isfinite(distance)]
        self.assertGreater(len(near), 100)
        self.assertGreater(min(near), 0.16)
        self.assertLess(max(near), 8.0)
        cloud = self.receive(PointCloud2, "rover/velodyne_points")
        self.assertEqual(cloud.header.frame_id, "rover/velodyne")
        # Sixteen rings of 900 rays, less those that hit nothing.
        self.assertGreater(cloud.width * cloud.height, 5000)
        self.assertLessEqual(cloud.width * cloud.height, 16 * 900)

    def test_the_cameras_send_pictures(self):
        for topic, encoding in (("rover/camera/image_raw", "rgb8"), ("rover/camera/depth/image_raw", "32FC1"),
                                ("drone/camera/image_raw", "rgb8")):
            image = self.receive(Image, topic)
            self.assertEqual((image.width, image.height, image.encoding), (640, 480, encoding), topic)
        # Not one color: the camera of the rover looks at the hall.
        picture = self.receive(Image, "rover/camera/image_raw")
        self.assertGreater(len(set(bytes(picture.data[::997]))), 8)

    def test_a_twist_takes_the_wheel_until_it_stops_coming(self):
        twists = self.node.create_publisher(Twist, "rover/cmd_vel", 10)
        odometry = self.listen(Odometry, "rover/odom")
        command = Twist()
        command.angular.z = 0.8
        turned = []

        def turning_on_the_spot():
            twists.publish(command)
            if odometry:
                twist = odometry[-1].twist.twist
                turned.append(abs(twist.angular.z - 0.8) < 0.05 and abs(twist.linear.x) < 0.05)
            # Half a second without a break.
            return len(turned) > 15 and all(turned[-15:])

        self.wait_until(turning_on_the_spot, "the rover to turn as told")
        # Left alone, it drives its lap again after three seconds.
        self.wait_until(lambda: odometry[-1].twist.twist.linear.x > 0.5, "the rover to go on by itself")
        self.node.destroy_publisher(twists)

    def test_another_node_moves_the_arm(self):
        first = self.receive(JointState, "arm/joint_states")
        self.assertEqual(set(first.name), ARM_JOINTS)
        motors = self.node.create_publisher(JointState, "arm/joint_command", 10)
        states = self.listen(JointState, "arm/joint_states")
        command = JointState(name=["shoulder_pan_joint", "wrist_3_joint"], position=[0.6, -1.0])

        def there():
            motors.publish(command)
            if not states:
                return False
            angles = dict(zip(states[-1].name, states[-1].position))
            return abs(angles["shoulder_pan_joint"] - 0.6) < 0.02 and abs(angles["wrist_3_joint"] + 1.0) < 0.02

        self.wait_until(there, "the arm to follow the command")
        self.node.destroy_publisher(motors)


@launch_testing.post_shutdown_test()
class TestShutdown(unittest.TestCase):
    def test_ends_without_an_error(self, proc_info, kiln):
        launch_testing.asserts.assertExitCodes(proc_info, process=kiln)
