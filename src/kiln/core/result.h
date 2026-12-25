#pragma once

#include <string>
#include <utility>
#include <variant>

namespace kiln {

// A failure an agent can act on: what went wrong, and how to fix it.
struct Error {
    std::string message;
    std::string hint;
};

// Holds either a value or an Error. Check ok() before calling value() or error().
template <typename T>
class [[nodiscard]] Result {
public:
    Result(T value) : data_(std::in_place_index<0>, std::move(value)) {}
    Result(Error error) : data_(std::in_place_index<1>, std::move(error)) {}

    bool ok() const { return data_.index() == 0; }
    T& value() { return std::get<0>(data_); }
    const T& value() const { return std::get<0>(data_); }
    const Error& error() const { return std::get<1>(data_); }

private:
    std::variant<T, Error> data_;
};

}  // namespace kiln
