#pragma once
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

namespace TestHarness
{
    struct TestCaseEntry
    {
        std::string suite;
        std::string name;
        std::function<void()> fn;
    };

    inline std::vector<TestCaseEntry>& GetRegistry()
    {
        static std::vector<TestCaseEntry> reg;
        return reg;
    }

    inline int& FailureCount()
    {
        static int count = 0;
        return count;
    }

    inline std::vector<std::string>& FailureMessages()
    {
        static std::vector<std::string> msgs;
        return msgs;
    }

    struct AutoRegistrar
    {
        AutoRegistrar(const char* suite, const char* name, std::function<void()> fn)
        {
            GetRegistry().push_back({ suite, name, std::move(fn) });
        }
    };

    inline void RecordFailure(const char* file, int line, const std::string& detail)
    {
        FailureCount()++;
        std::ostringstream oss;
        oss << file << ":" << line << ": " << detail;
        FailureMessages().push_back(oss.str());
    }
}

#define TEST_CASE(suite, name) \
    static void test_fn_##suite##_##name(); \
    static ::TestHarness::AutoRegistrar test_reg_##suite##_##name(#suite, #name, test_fn_##suite##_##name); \
    static void test_fn_##suite##_##name()

#define EXPECT_TRUE(cond) \
    do { \
        if (!(cond)) { \
            ::TestHarness::RecordFailure(__FILE__, __LINE__, std::string("EXPECT_TRUE failed: ") + #cond); \
        } \
    } while (0)

#define EXPECT_FALSE(cond) \
    do { \
        if ((cond)) { \
            ::TestHarness::RecordFailure(__FILE__, __LINE__, std::string("EXPECT_FALSE failed: ") + #cond); \
        } \
    } while (0)

#define EXPECT_EQ(a, b) \
    do { \
        auto _va = (a); \
        auto _vb = (b); \
        if (!(_va == _vb)) { \
            std::ostringstream _oss; \
            _oss << "EXPECT_EQ(" << #a << ", " << #b << ") got [" << _va << "] vs [" << _vb << "]"; \
            ::TestHarness::RecordFailure(__FILE__, __LINE__, _oss.str()); \
        } \
    } while (0)

#define EXPECT_NE(a, b) \
    do { \
        auto _va = (a); \
        auto _vb = (b); \
        if ((_va == _vb)) { \
            std::ostringstream _oss; \
            _oss << "EXPECT_NE(" << #a << ", " << #b << ") both equal [" << _va << "]"; \
            ::TestHarness::RecordFailure(__FILE__, __LINE__, _oss.str()); \
        } \
    } while (0)

#define EXPECT_STREQ(a, b) \
    do { \
        const char* _sa = (a); \
        const char* _sb = (b); \
        if (!_sa || !_sb || strcmp(_sa, _sb) != 0) { \
            std::ostringstream _oss; \
            _oss << "EXPECT_STREQ(" << #a << ", " << #b << ") got [\"" << (_sa ? _sa : "(null)") << "\"] vs [\"" << (_sb ? _sb : "(null)") << "\"]"; \
            ::TestHarness::RecordFailure(__FILE__, __LINE__, _oss.str()); \
        } \
    } while (0)

#define EXPECT_NEAR(a, b, eps) \
    do { \
        double _da = static_cast<double>(a); \
        double _db = static_cast<double>(b); \
        if (std::fabs(_da - _db) > static_cast<double>(eps)) { \
            std::ostringstream _oss; \
            _oss << "EXPECT_NEAR(" << #a << ", " << #b << ", " << #eps << ") got " << _da << " vs " << _db; \
            ::TestHarness::RecordFailure(__FILE__, __LINE__, _oss.str()); \
        } \
    } while (0)
