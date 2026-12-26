#include "kiln/ros/messages.h"

#include <exception>
#include <rclcpp/serialization.hpp>
#include <rosidl_typesupport_introspection_cpp/field_types.hpp>
#include <rosidl_typesupport_introspection_cpp/identifier.hpp>
#include <rosidl_typesupport_introspection_cpp/service_introspection.hpp>
#include <stdexcept>

#include "kiln/core/text.h"

namespace kiln {
namespace {

namespace intro = rosidl_typesupport_introspection_cpp;
using Members = MessageTypes::Members;

constexpr const char* kSending = "rosidl_typesupport_cpp";
constexpr const char* kDescribing = "rosidl_typesupport_introspection_cpp";

const Members& members_of(const intro::MessageMember& member) {
    return *static_cast<const Members*>(member.members_->data);
}

// Calls a function with a null pointer of the C++ type of a field.
template <typename Function>
bool with_type(uint8_t type, Function&& function) {
    switch (type) {
        case intro::ROS_TYPE_FLOAT:
            return function(static_cast<float*>(nullptr));
        case intro::ROS_TYPE_DOUBLE:
            return function(static_cast<double*>(nullptr));
        case intro::ROS_TYPE_BOOLEAN:
            return function(static_cast<bool*>(nullptr));
        case intro::ROS_TYPE_CHAR:
        case intro::ROS_TYPE_OCTET:
        case intro::ROS_TYPE_UINT8:
            return function(static_cast<uint8_t*>(nullptr));
        case intro::ROS_TYPE_INT8:
            return function(static_cast<int8_t*>(nullptr));
        case intro::ROS_TYPE_UINT16:
            return function(static_cast<uint16_t*>(nullptr));
        case intro::ROS_TYPE_INT16:
            return function(static_cast<int16_t*>(nullptr));
        case intro::ROS_TYPE_UINT32:
            return function(static_cast<uint32_t*>(nullptr));
        case intro::ROS_TYPE_INT32:
            return function(static_cast<int32_t*>(nullptr));
        case intro::ROS_TYPE_UINT64:
            return function(static_cast<uint64_t*>(nullptr));
        case intro::ROS_TYPE_INT64:
            return function(static_cast<int64_t*>(nullptr));
        case intro::ROS_TYPE_STRING:
            return function(static_cast<std::string*>(nullptr));
        default:
            return false;
    }
}

template <typename T>
bool read_value(const Json& json, T& value) {
    if constexpr (std::is_same_v<T, bool>) {
        if (!json.is_boolean()) return false;
    } else if constexpr (std::is_same_v<T, std::string>) {
        if (!json.is_string()) return false;
    } else {
        if (!json.is_number()) return false;
    }
    value = json.get<T>();
    return true;
}

std::string read_members(const Members& members, const Json& json, void* message);

// These return what is wrong, or nothing.
std::string read_member(const intro::MessageMember& member, const Json& json, void* field) {
    const std::string name = member.name_;
    if (!member.is_array_) {
        if (member.type_id_ == intro::ROS_TYPE_MESSAGE) {
            const std::string wrong = read_members(members_of(member), json, field);
            return wrong.empty() ? "" : name + "." + wrong;
        }
        const bool good = with_type(member.type_id_, [&](auto* type) {
            return read_value(json, *static_cast<decltype(type)>(field));
        });
        return good ? "" : name + " has the wrong type";
    }
    // An empty table of a script does not know that it is a list.
    if (!json.is_array() && !(json.is_object() && json.empty())) return name + " must be a list";
    const bool growing = member.array_size_ == 0 || member.is_upper_bound_;
    const size_t most = member.array_size_ == 0 ? SIZE_MAX : member.array_size_;
    if (json.size() > most || (!growing && json.size() != most)) {
        return name + (growing ? " can have at most " : " must have ") +
               std::to_string(member.array_size_) + " values";
    }
    if (growing) member.resize_function(field, json.size());
    for (size_t i = 0; i < json.size(); ++i) {
        const std::string place = name + "[" + std::to_string(i + 1) + "]";
        if (member.type_id_ == intro::ROS_TYPE_MESSAGE) {
            const std::string wrong =
                read_members(members_of(member), json[i], member.get_function(field, i));
            if (!wrong.empty()) return place + "." + wrong;
            continue;
        }
        const bool good = with_type(member.type_id_, [&](auto* type) {
            std::remove_pointer_t<decltype(type)> value{};
            if (!read_value(json[i], value)) return false;
            member.assign_function(field, i, &value);
            return true;
        });
        if (!good) return place + " has the wrong type";
    }
    return {};
}

std::string read_members(const Members& members, const Json& json, void* message) {
    if (!json.is_object()) return std::string(members.message_name_) + " must be a table";
    std::vector<std::string> names;
    for (uint32_t i = 0; i < members.member_count_; ++i) names.push_back(members.members_[i].name_);
    for (const auto& item : json.items()) {
        const auto found = std::find(names.begin(), names.end(), item.key());
        if (found == names.end()) {
            return item.key() + " is not a field of " + members.message_name_ + " (" +
                   suggest(item.key(), names) + ")";
        }
        const intro::MessageMember& member = members.members_[found - names.begin()];
        const std::string wrong =
            read_member(member, item.value(), static_cast<std::byte*>(message) + member.offset_);
        if (!wrong.empty()) return wrong;
    }
    return {};
}

template <typename T>
Json write_value(const T& value) {
    if constexpr (std::is_same_v<T, float>) return static_cast<double>(value);
    return value;
}

}  // namespace

Json MessageTypes::to_json(const Members& members, const void* message) {
    Json json = Json::object();
    for (uint32_t i = 0; i < members.member_count_; ++i) {
        const intro::MessageMember& member = members.members_[i];
        const void* field = static_cast<const std::byte*>(message) + member.offset_;
        Json& out = json[member.name_];
        const bool nested = member.type_id_ == intro::ROS_TYPE_MESSAGE;
        if (!member.is_array_) {
            if (nested) {
                out = to_json(members_of(member), field);
            } else {
                with_type(member.type_id_, [&](auto* type) {
                    out = write_value(
                        *static_cast<const std::remove_pointer_t<decltype(type)>*>(field));
                    return true;
                });
            }
            continue;
        }
        out = Json::array();
        const size_t size =
            member.size_function != nullptr ? member.size_function(field) : member.array_size_;
        for (size_t j = 0; j < size; ++j) {
            if (nested) {
                out.push_back(to_json(members_of(member), member.get_const_function(field, j)));
                continue;
            }
            with_type(member.type_id_, [&](auto* type) {
                std::remove_pointer_t<decltype(type)> value{};
                member.fetch_function(field, j, &value);
                out.push_back(write_value(value));
                return true;
            });
        }
    }
    return json;
}

Result<std::shared_ptr<void>> MessageTypes::create(const Members& members, const Json& json) {
    void* memory = ::operator new(members.size_of_);
    members.init_function(memory, rosidl_runtime_cpp::MessageInitialization::ALL);
    std::shared_ptr<void> message(memory, [finish = members.fini_function](void* old) {
        finish(old);
        ::operator delete(old);
    });
    if (const std::string wrong = read_members(members, json, memory); !wrong.empty()) {
        return Error{wrong, "see `ros2 interface show` for the fields of " +
                                std::string(members.message_name_)};
    }
    return message;
}

Result<MessageTypes::Message> MessageTypes::message(const std::string& type) {
    if (const auto found = messages_.find(type); found != messages_.end()) return found->second;
    try {
        Message result;
        libraries_.push_back(rclcpp::get_typesupport_library(type, kSending));
        result.support = rclcpp::get_message_typesupport_handle(type, kSending, *libraries_.back());
        libraries_.push_back(rclcpp::get_typesupport_library(type, kDescribing));
        result.members = static_cast<const Members*>(
            rclcpp::get_message_typesupport_handle(type, kDescribing, *libraries_.back())->data);
        return messages_[type] = result;
    } catch (const std::exception&) {
        return Error{"there is no message type \"" + type + "\"",
                     "write it like std_msgs/msg/String, and source the workspace that has it"};
    }
}

Result<MessageTypes::Service> MessageTypes::service(const std::string& type) {
    if (const auto found = services_.find(type); found != services_.end()) return found->second;
    try {
        libraries_.push_back(rclcpp::get_typesupport_library(type, kDescribing));
        const auto* members = static_cast<const intro::ServiceMembers*>(
            rclcpp::get_service_typesupport_handle(type, kDescribing, *libraries_.back())->data);
        return services_[type] = {members->request_members_, members->response_members_};
    } catch (const std::exception&) {
        return Error{"there is no service type \"" + type + "\"",
                     "write it like std_srvs/srv/SetBool, and source the workspace that has it"};
    }
}

rclcpp::SerializedMessage MessageTypes::serialize(const Message& type, const void* message) {
    rclcpp::SerializedMessage data;
    rclcpp::SerializationBase(type.support).serialize_message(message, &data);
    return data;
}

Json MessageTypes::deserialize(const Message& type, const rclcpp::SerializedMessage& data) {
    const std::shared_ptr<void> message = create(*type.members, Json::object()).value();
    rclcpp::SerializationBase(type.support).deserialize_message(&data, message.get());
    return to_json(*type.members, message.get());
}

}  // namespace kiln
