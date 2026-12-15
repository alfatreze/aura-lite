#include "test_framework.h"
#include "host_fs.h"
#include <cstdio>
#include <filesystem>
#include <unistd.h>

int main(int argc, char** argv)
{
    std::string filter = (argc > 1) ? argv[1] : "";
    auto tempRoot = std::filesystem::temp_directory_path() / ("sakura_test_" + std::to_string(getpid()));
    std::error_code ec;
    std::filesystem::remove_all(tempRoot, ec);
    std::filesystem::create_directories(tempRoot, ec);
    HostFs::SetRoot(tempRoot.string());

    int total = 0;
    int passed = 0;
    int failed = 0;

    printf("=== Sakura Infinite Host Test Harness ===\n");
    for (const auto& tc : TestHarness::GetRegistry())
    {
        std::string fullName = tc.suite + "." + tc.name;
        if (!filter.empty() && fullName.find(filter) == std::string::npos)
            continue;

        total++;
        int before = TestHarness::FailureCount();
        size_t msgBefore = TestHarness::FailureMessages().size();

        tc.fn();

        int after = TestHarness::FailureCount();
        if (after == before)
        {
            passed++;
            printf("[PASS] %s\n", fullName.c_str());
        }
        else
        {
            failed++;
            printf("[FAIL] %s\n", fullName.c_str());
            for (size_t i = msgBefore; i < TestHarness::FailureMessages().size(); i++)
            {
                printf("       -> %s\n", TestHarness::FailureMessages()[i].c_str());
            }
        }
    }

    std::filesystem::remove_all(tempRoot, ec);
    printf("\nSummary: %d passed, %d failed (total %d)\n", passed, failed, total);
    if (total == 0)
    {
        printf("ERROR: No tests matched filter '%s'\n", filter.c_str());
        return 1;
    }
    return failed == 0 ? 0 : 1;
}
