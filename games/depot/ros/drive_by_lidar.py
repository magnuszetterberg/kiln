#!/usr/bin/env python3
"""Drives the rover of the depot by what its lidar sees: ahead while the way is free, and toward
the more open side when something is close. Stop it with Ctrl+C, and the rover goes back to its lap.

    python3 drive_by_lidar.py
"""

import math

import rclpy
from geometry_msgs.msg import Twist
from rclpy.executors import ExternalShutdownException
from rclpy.node import Node
from sensor_msgs.msg import LaserScan

AHEAD = math.radians(25)  # half of what counts as ahead
SIDE = math.radians(100)  # how far to each side it looks
NEAR = 1.1  # meters to an obstacle at which it turns away
FASTEST = 0.6  # meters per second
TURNING = 1.0  # radians per second


class Driver(Node):
    def __init__(self):
        super().__init__("drive_by_lidar")
        self.wheel = self.create_publisher(Twist, "rover/cmd_vel", 10)
        self.create_subscription(LaserScan, "rover/scan", self.on_scan, 10)
        self.turn = 0.0

    def on_scan(self, scan):
        ahead, left, right = [scan.range_max], [scan.range_max], [scan.range_max]
        for i, distance in enumerate(scan.ranges):
            if not scan.range_min < distance < scan.range_max:
                continue  # nothing in reach
            angle = scan.angle_min + i * scan.angle_increment
            if abs(angle) < AHEAD:
                ahead.append(distance)
            elif abs(angle) < SIDE:
                (left if angle > 0 else right).append(distance)
        command = Twist()
        free = min(ahead)
        if free > NEAR:
            command.linear.x = min(FASTEST, 0.2 + 0.5 * (free - NEAR))
            # Stay away from what is beside it.
            command.angular.z = max(-0.5, min(0.5, 0.4 * (1 / min(right) - 1 / min(left))))
            self.turn = 0.0
        else:
            # In a corner it would swing left and right forever, so it keeps turning the way it began.
            if self.turn == 0.0:
                self.turn = TURNING if sum(left) / len(left) > sum(right) / len(right) else -TURNING
            command.angular.z = self.turn
        self.wheel.publish(command)


def main():
    rclpy.init()
    try:
        rclpy.spin(Driver())
    except (KeyboardInterrupt, ExternalShutdownException):
        pass


if __name__ == "__main__":
    main()
