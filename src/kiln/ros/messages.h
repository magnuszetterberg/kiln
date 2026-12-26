#pragma once

#include <map>
#include <memory>
#include <rclcpp/serialized_message.hpp>
#include <rclcpp/typesupport_helpers.hpp>
#include <rosidl_typesupport_introspection_cpp/message_introspection.hpp>
#include <string>

#include "kiln/core/json.h"
#include "kiln/core/result.h"

namespace kiln {

// Turns messages of any installed type into JSON and back, with the descriptions that every ROS
// package brings along. Keeps the libraries that it has loaded.
class MessageTypes {
public:
    using Members = rosidl_typesupport_introspection_cpp::MessageMembers;
    struct Message {
        const Members* members = nullptr;
        const rosidl_message_type_support_t* support = nullptr;  // for sending and receiving
    };
    struct Service {
        const Members* request = nullptr;
        const Members* response = nullptr;
    };

    // The name of a type is like std_msgs/msg/String, or std_srvs/srv/SetBool.
    Result<Message> message(const std::string& type);
    Result<Service> service(const std::string& type);

    // Fields that are not in the JSON have their default. Fails on fields that the type lacks.
    static Result<std::shared_ptr<void>> create(const Members& members, const Json& json);
    static Json to_json(const Members& members, const void* message);

    static rclcpp::SerializedMessage serialize(const Message& type, const void* message);
    static Json deserialize(const Message& type, const rclcpp::SerializedMessage& data);

private:
    std::map<std::string, Message> messages_;
    std::map<std::string, Service> services_;
    std::vector<std::shared_ptr<rcpputils::SharedLibrary>> libraries_;
};

}  // namespace kiln
