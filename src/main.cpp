#include "main_window.h"

#include "libdesktop/core.h"
#include "libdesktop/platform.h"

#include <utility>
#include <vector>

int main(int argc, char* argv[])
{
	core::set_app_name("fast-draw");

	// Every argument but the agent mode's switches is a drawing to open.
	ui::agent_command_line agent;
	std::vector<core::file_path> paths;
	for (int i = 1; i < argc; ++i)
		if (argv[i] && *argv[i] && !agent.read(argv[i])) paths.emplace_back(argv[i]);

	MainWindow app(std::move(paths));
	return platform::run(app, argc, argv);
}
