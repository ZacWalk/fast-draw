#include "test_framework.h"
#include "libdesktop/core.h"
#include "libdesktop/platform.h"

#include <cstdio>

int main()
{
	core::set_app_name("fast-draw");
	// The tests measure and draw on this thread, as an application does on the one platform::run names.
	platform::set_ui_thread();

	auto& tests = testing::Registry();
	std::printf("running %zu tests\n", tests.size());

	for (const auto& test : tests)
	{
		testing::g_currentTest = test.name;
		const int before = testing::g_failures;
		try
		{
			test.run();
		}
		catch (const std::exception& error)
		{
			testing::ReportFailure(__FILE__, __LINE__, std::string("unexpected exception: ") + error.what());
		}
		if (testing::g_failures == before) std::printf("  ok   %s\n", test.name);
	}

	const auto cleanupErrors = testing::g_temps.delete_temps();
	if (!cleanupErrors.empty())
	{
		testing::g_currentTest = "temp cleanup";
		for (const auto& error : cleanupErrors) testing::ReportFailure(__FILE__, __LINE__, error);
	}

	std::printf("\n%d checks, %d failures\n", testing::g_checks, testing::g_failures);
	return testing::g_failures == 0 ? 0 : 1;
}
