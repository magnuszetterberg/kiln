"""Starts Kiln without a window, and talks to it as other ROS 2 programs do.

Run with `launch_test tests/ros/kiln_launch_test.py`, with the path of the program in KILN_PROGRAM.
"""

import math
import os
import struct
import time
import unittest
from pathlib import Path

import launch
import launch_testing.actions
import launch_testing.asserts
import rclpy
from geometry_msgs.msg import PoseStamped, Twist
from nav_msgs.msg import Odometry
from rclpy.qos import DurabilityPolicy, QoSProfile, qos_profile_sensor_data
from rosgraph_msgs.msg import Clock
from sensor_msgs.msg import CameraInfo, Image, Imu, JointState, LaserScan, PointCloud2
from simulation_interfaces.msg import Result, SimulationState
from simulation_interfaces.srv import (DeleteEntity, GetEntities, GetEntityState, GetSimulationState,
                                       GetSimulatorFeatures, ResetSimulation, SetEntityState,
                                       SetSimulationState, SpawnEntity, StepSimulation)
from std_msgs.msg import Bool, String
from std_srvs.srv import SetBool
from tf2_msgs.msg import TFMessage

GAME = Path(__file__).resolve().parent / "game"


def generate_test_description():
    kiln = launch.actions.ExecuteProcess(
        cmd=[os.environ["KILN_PROGRAM"], "run", "--ros", "--headless", "--project", str(GAME)],
        output="screen")
    return launch.LaunchDescription([kiln, launch_testing.actions.ReadyToTest()]), {"kiln": kiln}


class TestKiln(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        rclpy.init()
        cls.node = rclpy.create_node("kiln_test")

    @classmethod
    def tearDownClass(cls):
        cls.node.destroy_node()
        rclpy.shutdown()

    def setUp(self):
        self.subscriptions = []
        # Every test begins with a fresh, running game.
        self.assertEqual(self.ask(ResetSimulation, "reset_simulation").result.result, Result.RESULT_OK)
        self.set_state(SimulationState.STATE_PLAYING)

    def tearDown(self):
        for subscription in self.subscriptions:
            self.node.destroy_subscription(subscription)

    def wait_until(self, condition, what, seconds=20):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            rclpy.spin_once(self.node, timeout_sec=0.05)
            if condition():
                return
        self.fail(f"waited {seconds} s for {what}")

    def listen(self, message_type, topic, qos=qos_profile_sensor_data):
        """Returns a list that gets all messages of a topic."""
        messages = []
        self.subscriptions.append(
            self.node.create_subscription(message_type, topic, messages.append, qos))
        return messages

    def receive(self, message_type, topic, condition=lambda message: True,
                qos=qos_profile_sensor_data):
        """Waits for a message for which the condition holds."""
        messages = self.listen(message_type, topic, qos)
        found = []

        def check():
            found.extend(message for message in messages if condition(message))
            messages.clear()
            return bool(found)

        self.wait_until(check, topic)
        return found[0]

    def ask(self, service_type, service, **fields):
        client = self.node.create_client(service_type, service)
        self.assertTrue(client.wait_for_service(timeout_sec=30), f"no service {service}")
        future = client.call_async(service_type.Request(**fields))
        self.wait_until(future.done, service)
        self.node.destroy_client(client)
        return future.result()

    def set_state(self, state):
        return self.ask(SetSimulationState, "set_simulation_state", state=SimulationState(state=state))

    def position(self, name):
        answer = self.ask(GetEntityState, "get_entity_state", entity=name)
        self.assertEqual(answer.result.result, Result.RESULT_OK, answer.result.error_message)
        return answer.state.pose.position

    def test_clock_follows_the_ticks(self):
        times = self.listen(Clock, "/clock")
        self.wait_until(lambda: len(times) >= 30, "/clock")
        seconds = [t.clock.sec + t.clock.nanosec * 1e-9 for t in times]
        for before, after in zip(seconds, seconds[1:]):
            ticks = (after - before) * 60
            self.assertAlmostEqual(ticks, round(ticks), places=4)
            self.assertGreater(ticks, 0)

    def test_frames_form_a_tree(self):
        latched = QoSProfile(depth=1, durability=DurabilityPolicy.TRANSIENT_LOCAL)
        fixed = self.receive(TFMessage, "/tf_static", qos=latched)
        parents = {t.child_frame_id: t for t in fixed.transforms}
        self.assertEqual(parents["wall"].header.frame_id, "world")
        # 5.5 meters ahead is X in ROS.
        self.assertAlmostEqual(parents["wall"].transform.translation.x, 5.5, places=4)
        self.assertAlmostEqual(parents["wall"].transform.translation.z, 1.0, places=4)
        self.assertEqual(parents["robot/scanner"].header.frame_id, "robot")
        self.assertEqual(parents["robot/eye_optical"].header.frame_id, "robot/eye")
        self.assertEqual(parents["odom"].header.frame_id, "world")
        moving = self.receive(TFMessage, "/tf")
        self.assertEqual({t.child_frame_id for t in moving.transforms}, {"robot", "robot/arm"})

    def test_twist_drives_ahead_and_stops_without_messages(self):
        twists = self.node.create_publisher(Twist, "cmd_vel", 10)
        odometry = self.listen(Odometry, "odom")
        command = Twist()
        command.linear.x = 1.0

        def moving():
            twists.publish(command)
            return bool(odometry) and odometry[-1].pose.pose.position.x > 0.5

        self.wait_until(moving, "the robot to drive")
        last = odometry[-1]
        self.assertEqual(last.header.frame_id, "odom")
        self.assertEqual(last.child_frame_id, "robot")
        self.assertAlmostEqual(last.twist.twist.linear.x, 1.0, delta=0.1)
        self.assertAlmostEqual(last.pose.pose.position.y, 0.0, delta=0.05)
        self.wait_until(lambda: abs(odometry[-1].twist.twist.linear.x) < 0.01, "the robot to stop")

        # Counterclockwise is positive.
        command.linear.x, command.angular.z = 0.0, 1.0

        def turning():
            twists.publish(command)
            return odometry[-1].pose.pose.orientation.z > 0.2

        self.wait_until(turning, "the robot to turn left")

    def test_imu_feels_gravity(self):
        imu = self.receive(Imu, "imu", lambda m: abs(m.linear_acceleration.z - 9.81) < 0.2)
        self.assertEqual(imu.header.frame_id, "robot")
        self.assertAlmostEqual(imu.orientation.w, 1.0, places=2)

    def test_lidar_sees_the_wall(self):
        scan = self.receive(LaserScan, "scan")
        self.assertEqual(scan.header.frame_id, "robot/scanner")
        self.assertEqual(len(scan.ranges), 8)
        # Ray 4 of 8 looks ahead. The wall begins 5 meters away.
        self.assertAlmostEqual(scan.angle_min + 4 * scan.angle_increment, 0.0, places=4)
        self.assertAlmostEqual(scan.ranges[4], 5.0, delta=0.02)
        self.assertTrue(math.isinf(scan.ranges[0]))

    def test_point_cloud_has_the_wall_and_the_floor(self):
        cloud = self.receive(PointCloud2, "points")
        points = [struct.unpack_from("<3f", bytes(cloud.data), i * cloud.point_step)
                  for i in range(cloud.width)]
        self.assertTrue(any(abs(x - 5.0) < 0.05 and z > -1.0 for x, _, z in points))
        self.assertTrue(all(z > -1.3 for _, _, z in points))
        self.assertTrue(any(z < -1.2 for _, _, z in points))

    def test_camera_sends_pictures_depth_and_calibration(self):
        info = self.receive(CameraInfo, "camera/camera_info")
        self.assertEqual((info.width, info.height), (160, 120))
        self.assertAlmostEqual(info.k[0], 60.0, places=3)
        picture = self.receive(Image, "camera/image_raw")
        self.assertEqual(picture.encoding, "rgb8")
        self.assertEqual(len(picture.data), 160 * 120 * 3)
        self.assertGreater(len(set(bytes(picture.data))), 3)
        self.assertEqual(picture.header.frame_id, "robot/eye_optical")
        depth = self.receive(Image, "camera/depth/image_raw")
        middle = struct.unpack_from("<f", bytes(depth.data), 60 * depth.step + 80 * 4)[0]
        self.assertAlmostEqual(middle, 5.0, delta=0.05)

    def test_joints_follow_commands(self):
        commands = self.node.create_publisher(JointState, "joint_command", 10)
        states = self.listen(JointState, "joint_states")

        def there():
            commands.publish(JointState(name=["arm_joint"], position=[0.5]))
            return bool(states) and abs(states[-1].position[0] - 0.5) < 0.03

        self.wait_until(there, "the arm to turn")
        self.assertEqual(states[-1].name, ["arm_joint"])

    def test_pause_step_and_reset(self):
        self.assertEqual(self.set_state(SimulationState.STATE_PAUSED).result.result, Result.RESULT_OK)
        self.assertEqual(self.set_state(SimulationState.STATE_PAUSED).result.result,
                         SetSimulationState.Response.ALREADY_IN_TARGET_STATE)
        times = self.listen(Clock, "/clock")
        self.wait_until(lambda: self.node.count_publishers("/clock") == 1, "the clock")
        self.ask(StepSimulation, "step_simulation", steps=1)
        self.wait_until(lambda: len(times) >= 1, "the first step")
        self.ask(StepSimulation, "step_simulation", steps=60)

        # The clock only keeps its newest message, so some of these steps may be missing.
        def passed():
            first, last = times[0].clock, times[-1].clock
            return last.sec - first.sec + (last.nanosec - first.nanosec) * 1e-9

        self.wait_until(lambda: passed() > 1.0 - 1e-6, "60 more steps")
        time.sleep(0.2)
        rclpy.spin_once(self.node, timeout_sec=0.05)
        self.assertAlmostEqual(passed(), 1.0, places=6)

        self.assertEqual(self.set_state(SimulationState.STATE_STOPPED).result.result, Result.RESULT_OK)
        state = self.ask(GetSimulationState, "get_simulation_state")
        self.assertEqual(state.state.state, SimulationState.STATE_STOPPED)
        self.assertEqual(self.ask(StepSimulation, "step_simulation", steps=1).result.result,
                         Result.RESULT_INCORRECT_STATE)

    def test_entities_can_be_spawned_moved_and_deleted(self):
        pose = PoseStamped()
        pose.header.frame_id = "wall"
        pose.pose.position.z = 5.0
        answer = self.ask(SpawnEntity, "spawn_entity", name="box", uri="prefabs/box.prefab.json",
                          initial_pose=pose)
        self.assertEqual(answer.result.result, Result.RESULT_OK, answer.result.error_message)
        self.assertAlmostEqual(self.position("box").x, 5.5, delta=0.1)
        again = self.ask(SpawnEntity, "spawn_entity", name="box", uri="prefabs/box.prefab.json")
        self.assertEqual(again.result.result, SpawnEntity.Response.NAME_NOT_UNIQUE)
        other = self.ask(SpawnEntity, "spawn_entity", name="box", allow_renaming=True,
                         uri="prefabs/box.prefab.json", initial_pose=pose)
        self.assertEqual(other.entity_name, "box_2")
        entities = self.ask(GetEntities, "get_entities").entities
        self.assertTrue({"box", "box_2", "robot", "robot/arm"} <= set(entities))
        missing = self.ask(SpawnEntity, "spawn_entity", name="x", uri="prefabs/none.prefab.json")
        self.assertEqual(missing.result.result, SpawnEntity.Response.RESOURCE_PARSE_ERROR)

        self.set_state(SimulationState.STATE_PAUSED)
        change = SetEntityState.Request(entity="box")
        change.state.pose.position.x = -3.0
        change.state.pose.position.y = 2.0
        change.state.pose.position.z = 4.0
        self.assertEqual(self.ask(SetEntityState, "set_entity_state", entity=change.entity,
                                  state=change.state).result.result, Result.RESULT_OK)
        moved = self.position("box")
        self.assertAlmostEqual(moved.x, -3.0, places=4)
        self.assertAlmostEqual(moved.y, 2.0, places=4)
        self.assertAlmostEqual(moved.z, 4.0, places=4)

        self.assertEqual(self.ask(DeleteEntity, "delete_entity", entity="box").result.result,
                         Result.RESULT_OK)
        self.assertEqual(self.ask(DeleteEntity, "delete_entity", entity="box").result.result,
                         Result.RESULT_NOT_FOUND)
        self.assertIn(0, self.ask(GetSimulatorFeatures, "get_simulator_features").features.features)

    def test_scripts_talk_to_other_programs(self):
        sender = self.node.create_publisher(PoseStamped, "script/in", 10)
        replies = self.listen(PoseStamped, "script/out", 10)
        message = PoseStamped()
        message.header.frame_id = "hello"
        message.pose.position.x = 21.0

        def replied():
            sender.publish(message)
            return bool(replies)

        self.wait_until(replied, "the reply of the script")
        self.assertEqual(replies[0].header.frame_id, "hello!")
        self.assertEqual(replies[0].pose.position.x, 42.0)
        self.assertEqual(replies[0].pose.orientation.w, 1.0)

        def serve(request, response):
            response.message = f"got {request.data}"
            return response

        service = self.node.create_service(SetBool, "script/service", serve)
        asker = self.node.create_publisher(Bool, "script/ask", 10)
        answers = self.listen(String, "script/answer", 10)

        def answered():
            if asker.get_subscription_count() > 0:
                asker.publish(Bool(data=True))
            return bool(answers)

        self.wait_until(answered, "the script to call a service")
        self.assertEqual(answers[0].data, "got True")
        self.node.destroy_service(service)


@launch_testing.post_shutdown_test()
class TestShutdown(unittest.TestCase):
    def test_ends_without_an_error(self, proc_info, kiln):
        launch_testing.asserts.assertExitCodes(proc_info, process=kiln)
