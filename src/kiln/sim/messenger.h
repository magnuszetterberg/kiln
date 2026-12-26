#pragma once

#include <optional>
#include <string>

#include "kiln/core/json.h"
#include "kiln/core/result.h"

namespace kiln {

// Lets scripts talk to other programs, with messages that are written as JSON. Answers come later,
// through Scripts::receive with the same number.
class Messenger {
public:
    virtual ~Messenger() = default;

    virtual std::optional<Error> publish(const std::string& topic, const std::string& type,
                                         const Json& message) = 0;
    virtual std::optional<Error> subscribe(const std::string& topic, const std::string& type,
                                           int number) = 0;
    // Gets one answer, or none if nobody offers the service.
    virtual std::optional<Error> call(const std::string& service, const std::string& type,
                                      const Json& request, int number) = 0;
    // Ends all subscriptions and forgets open calls.
    virtual void forget() = 0;
};

}  // namespace kiln
