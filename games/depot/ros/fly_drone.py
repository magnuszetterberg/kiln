#!/usr/bin/env python3
"""Flies the drone of the depot from another program: up, ahead, and twice around in a circle. Afterwards
the drone goes on with its own round.

    python3 fly_drone.py
"""

import math

import rclpy
from geometry_msgs.msg import Twist
from nav_msgs.msg import Odometry
from rclpy.executors import ExternalShutdownException
from rclpy.node import Node

HEIGHT = 2.0  # meters above the floor
RATE = 10  # messages per second


class Pilot(Node):
    def __init__(self):
        super().__init__("fly_drone")
        self.stick = self.create_publisher(Twist, "drone/cmd_vel", 10)
        self.create_subscription(Odometry, "drone/odom", self.on_odometry, 10)
        self.height = None
        self.leg, self.ticks = "up", 0
        self.create_timer(1.0 / RATE, self.on_timer)

    def on_odometry(self, odometry):
        self.height = odometry.pose.pose.position.z

    def on_timer(self):
        if self.height is None:
            return  # the depot does not run yet
        command = Twist()
        self.ticks += 1
        if self.leg == "up":
            command.linear.z = max(0.2, min(0.8, 2 * (HEIGHT - self.height)))
            if self.height > HEIGHT - 0.05:
                self.leg, self.ticks = "ahead", 0
        elif self.leg == "ahead":
            command.linear.x = 1.0
            if self.ticks >= 2 * RATE:
                self.leg, self.ticks = "circle", 0
        elif self.leg == "circle":
            # To the right, away from the wall beside the pad. 0.8 m/s at 0.6 rad/s is a circle of 1.3 m.
            command.linear.x, command.angular.z = 0.8, -0.6
            if self.ticks >= 2 * 2 * math.pi / 0.6 * RATE:
                raise SystemExit
        self.stick.publish(command)


def main():
    rclpy.init()
    try:
        rclpy.spin(Pilot())
    except (KeyboardInterrupt, ExternalShutdownException, SystemExit):
        pass


if __name__ == "__main__":
    main()
