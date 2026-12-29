#!/usr/bin/env python3
"""Takes over the arm of the depot: it lifts the crate that waits at the end of the conveyor, shows it
around, and puts it back. Afterwards the arm goes on with its own work.

    python3 move_arm.py
"""

import rclpy
from rclpy.executors import ExternalShutdownException
from rclpy.node import Node
from sensor_msgs.msg import JointState
from std_msgs.msg import Bool

JOINTS = ["shoulder_pan_joint", "shoulder_lift_joint", "elbow_joint", "wrist_1_joint", "wrist_2_joint",
          "wrist_3_joint"]
# Angles in radians. With these, the suction cup points straight down.
OVER_THE_CRATE = [-1.755, -1.142, 0.932, -1.362, -1.571, -1.755]
ON_THE_CRATE = [-1.755, -1.125, 1.403, -1.849, -1.571, -1.755]
HELD_HIGH = [-0.3, -1.45, 1.1, -1.221, -1.571, -0.3]
TO_THE_LEFT = [0.5, -1.2, 1.3, -1.671, -1.571, 0.5]
# What it does: a pose and the seconds to get there, or the suction cup on or off.
PLAN = [(OVER_THE_CRATE, 3.0), (ON_THE_CRATE, 1.5), True, (OVER_THE_CRATE, 1.5), (HELD_HIGH, 3.0),
        (TO_THE_LEFT, 2.0), (HELD_HIGH, 2.0), (OVER_THE_CRATE, 3.0), (ON_THE_CRATE, 1.5), False,
        (OVER_THE_CRATE, 1.5)]
RATE = 30  # messages per second


class Mover(Node):
    def __init__(self):
        super().__init__("move_arm")
        self.motors = self.create_publisher(JointState, "arm/joint_command", 10)
        self.suction = self.create_publisher(Bool, "arm/suction", 10)
        self.create_subscription(JointState, "arm/joint_states", self.on_state, 10)
        self.now = None  # where the arm is
        self.start = None  # where the current move began
        self.step, self.ticks = 0, 0
        self.create_timer(1.0 / RATE, self.on_timer)

    def on_state(self, state):
        angles = dict(zip(state.name, state.position))
        if all(joint in angles for joint in JOINTS):
            self.now = [angles[joint] for joint in JOINTS]

    def send(self, pose):
        command = JointState()
        command.header.stamp = self.get_clock().now().to_msg()
        command.name = JOINTS
        command.position = [float(angle) for angle in pose]
        self.motors.publish(command)

    def on_timer(self):
        if self.now is None:
            return  # the depot does not run yet
        if self.step == len(PLAN):
            raise SystemExit
        what = PLAN[self.step]
        if isinstance(what, bool):
            self.suction.publish(Bool(data=what))
            # Give the cup a moment, and keep the arm where it is meanwhile.
            self.send(self.start_pose())
            self.ticks += 1
            if self.ticks >= RATE // 2:
                self.step, self.ticks, self.start = self.step + 1, 0, None
            return
        pose, seconds = what
        if self.start is None:
            self.start = self.start_pose()
        share = min(1.0, self.ticks / (seconds * RATE))
        share = share * share * (3 - 2 * share)  # starts and stops gently
        self.send([a + (b - a) * share for a, b in zip(self.start, pose)])
        self.ticks += 1
        if self.ticks > seconds * RATE:
            self.step, self.ticks, self.start = self.step + 1, 0, None

    def start_pose(self):
        """The pose that was last asked for, or where the arm is if this is the first move."""
        for earlier in reversed(PLAN[:self.step]):
            if not isinstance(earlier, bool):
                return earlier[0]
        return self.now


def main():
    rclpy.init()
    try:
        rclpy.spin(Mover())
    except (KeyboardInterrupt, ExternalShutdownException, SystemExit):
        pass


if __name__ == "__main__":
    main()
