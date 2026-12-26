#include "kiln/runtime/benchmark.h"

#include <doctest/doctest.h>

#include "kiln/runtime/work_meter.h"

namespace {

kiln::Json result(double cpu, double gpu, double shadows) {
    const auto time = [](double value) {
        return kiln::Json{{"median", value}, {"p95", value * 2}};
    };
    return {{"scene", "a.scene.json"}, {"device", "GPU"},
            {"size", {640, 360}},      {"cpu", time(cpu)},
            {"gpu", time(gpu)},        {"passes", {{"shadows", {{"gpu", time(shadows)}}}}}};
}

}  // namespace

TEST_CASE("a benchmark fails when the slowest frames are over the budget") {
    kiln::Errors errors;
    kiln::check_budget(result(5, 8, 1), 16.6, errors);
    CHECK(errors.empty());
    kiln::check_budget(result(5, 9, 1), 16.6, errors);
    REQUIRE(errors.size() == 1);
    CHECK(errors[0].message ==
          "the slowest frames need 18.00 ms of the gpu, but the budget is 16.60 ms");
}

TEST_CASE("a benchmark fails when something is slower than in the baseline") {
    kiln::Errors errors;
    const kiln::Json baseline = result(1, 4, 0.02);
    kiln::check_baseline(result(1.2, 3, 0.1), baseline, 0.25, errors);
    CHECK(errors.empty());  // five times 0.02 ms is noise
    kiln::check_baseline(result(1, 6, 2), baseline, 0.25, errors);
    REQUIRE(errors.size() == 2);
    CHECK(errors[0].message == "the GPU takes 6.00 ms, up from 4.00 ms");
    CHECK(errors[1].message == "the GPU pass shadows takes 2.00 ms, up from 0.02 ms");

    errors.clear();
    kiln::Json other = baseline;
    other["device"] = "another";
    kiln::check_baseline(result(9, 9, 9), other, 0.25, errors);
    REQUIRE(errors.size() == 1);
    CHECK(errors[0].message == "the baseline has a different device");
    errors.clear();
    kiln::check_baseline(result(9, 9, 9), kiln::Json::object(), 0.25, errors);
    CHECK(errors.size() == 1);
}

TEST_CASE("large numbers get commas") {
    CHECK(kiln::with_commas(0) == "0");
    CHECK(kiln::with_commas(999) == "999");
    CHECK(kiln::with_commas(1000) == "1,000");
    CHECK(kiln::with_commas(12345678) == "12,345,678");
}
