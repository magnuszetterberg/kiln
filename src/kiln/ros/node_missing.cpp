#include "kiln/ros/node.h"

namespace kiln {

Result<std::unique_ptr<RosNode>> RosNode::open(std::filesystem::path, const ProjectSettings&,
                                               std::string, Simulation&) {
    return Error{"this kiln was built without ROS 2",
                 "source /opt/ros/jazzy/setup.bash, and build with -DKILN_ENABLE_ROS2=ON"};
}

}  // namespace kiln
