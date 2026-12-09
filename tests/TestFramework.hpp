#pragma once

#include <cmath>
#include <cstddef>
#include <functional>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace testing
{

struct TestCase
{
    std::string name;
    std::function<void()> body;
};

inline std::vector<TestCase>& registry()
{
    static std::vector<TestCase> cases;
    return cases;
}

struct Registrar
{
    Registrar(std::string name, std::function<void()> body)
    {
        registry().push_back(TestCase{.name = std::move(name), .body = std::move(body)});
    }
};

struct Failure : std::runtime_error
{
    using std::runtime_error::runtime_error;
};

[[noreturn]] inline void fail(const std::string& message)
{
    throw Failure(message);
}

inline int runAll()
{
    int failed = 0;
    for (const auto& testCase : registry())
    {
        try
        {
            testCase.body();
            std::cout << "[ PASS ] " << testCase.name << '\n';
        }
        catch (const std::exception& exception)
        {
            ++failed;
            std::cout << "[ FAIL ] " << testCase.name << ": " << exception.what() << '\n';
        }
    }
    std::cout << "\n" << registry().size() - static_cast<std::size_t>(failed) << " passed, " << failed << " failed\n";
    return failed == 0 ? 0 : 1;
}

}

#define TEST_CASE(name)                                                                                         \
    static void name##_body();                                                                                  \
    static ::testing::Registrar name##_registrar(#name, name##_body);                                           \
    static void name##_body()

#define CHECK_TRUE(condition)                                                                                   \
    do                                                                                                          \
    {                                                                                                           \
        if (!(condition))                                                                                       \
        {                                                                                                       \
            ::testing::fail(std::string(#condition) + " at " + __FILE__ + ":" + std::to_string(__LINE__));      \
        }                                                                                                       \
    } while (0)

#define CHECK_EQ(lhs, rhs)                                                                                      \
    do                                                                                                          \
    {                                                                                                           \
        const auto& lhsValue = (lhs);                                                                           \
        const auto& rhsValue = (rhs);                                                                           \
        if (!(lhsValue == rhsValue))                                                                            \
        {                                                                                                       \
            std::ostringstream message;                                                                         \
            message << #lhs << " == " << #rhs << " failed at " << __FILE__ << ":" << __LINE__;                  \
            ::testing::fail(message.str());                                                                     \
        }                                                                                                       \
    } while (0)

#define CHECK_NE(lhs, rhs)                                                                                      \
    do                                                                                                          \
    {                                                                                                           \
        const auto& lhsValue = (lhs);                                                                           \
        const auto& rhsValue = (rhs);                                                                           \
        if (lhsValue == rhsValue)                                                                               \
        {                                                                                                       \
            std::ostringstream message;                                                                         \
            message << #lhs << " != " << #rhs << " failed at " << __FILE__ << ":" << __LINE__;                  \
            ::testing::fail(message.str());                                                                     \
        }                                                                                                       \
    } while (0)

#define CHECK_NEAR(lhs, rhs, tolerance)                                                                         \
    do                                                                                                          \
    {                                                                                                           \
        const auto lhsValue = (lhs);                                                                            \
        const auto rhsValue = (rhs);                                                                            \
        if (std::abs(lhsValue - rhsValue) > (tolerance))                                                        \
        {                                                                                                       \
            std::ostringstream message;                                                                         \
            message << #lhs << " (" << lhsValue << ") ~= " << #rhs << " (" << rhsValue << ") failed at "         \
                    << __FILE__ << ":" << __LINE__;                                                             \
            ::testing::fail(message.str());                                                                     \
        }                                                                                                       \
    } while (0)

#define CHECK_THROWS(expression)                                                                                \
    do                                                                                                          \
    {                                                                                                           \
        bool threw = false;                                                                                     \
        try                                                                                                     \
        {                                                                                                       \
            static_cast<void>(expression);                                                                      \
        }                                                                                                       \
        catch (...)                                                                                             \
        {                                                                                                       \
            threw = true;                                                                                       \
        }                                                                                                       \
        if (!threw)                                                                                             \
        {                                                                                                       \
            ::testing::fail(std::string("expected an exception: " #expression " at ") + __FILE__ + ":"         \
                            + std::to_string(__LINE__));                                                        \
        }                                                                                                       \
    } while (0)

#define CHECK_THROWS_AS(expression, exceptionType)                                                              \
    do                                                                                                          \
    {                                                                                                           \
        bool caught = false;                                                                                    \
        try                                                                                                     \
        {                                                                                                       \
            static_cast<void>(expression);                                                                      \
        }                                                                                                       \
        catch (const exceptionType&)                                                                            \
        {                                                                                                       \
            caught = true;                                                                                      \
        }                                                                                                       \
        catch (...)                                                                                             \
        {                                                                                                       \
            ::testing::fail(std::string("wrong exception type for " #expression " at ") + __FILE__ + ":"       \
                            + std::to_string(__LINE__));                                                        \
        }                                                                                                       \
        if (!caught)                                                                                            \
        {                                                                                                       \
            ::testing::fail(std::string("expected " #exceptionType " from " #expression " at ") + __FILE__      \
                            + ":" + std::to_string(__LINE__));                                                  \
        }                                                                                                       \
    } while (0)
