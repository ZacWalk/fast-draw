/* Runs fast-draw's C17 test suites: the cases the command line names, or all of them, each with a tally of its
   own (dd_test.h). */

#include "dd_test.h"

extern const dd_test_suite fd_geometry_suite;
extern const dd_test_suite fd_json_suite;
extern const dd_test_suite fd_document_suite;
extern const dd_test_suite fd_render_suite;
extern const dd_test_suite fd_png_suite;
extern const dd_test_suite fd_view_suite;
extern const dd_test_suite fd_style_panel_suite;
extern const dd_test_suite fd_tab_bar_suite;
extern const dd_test_suite fd_reactor_suite;

int main(int argc, char** argv)
{
	static const dd_test_suite* const suites[] = {
		&fd_geometry_suite, &fd_json_suite,        &fd_document_suite, &fd_render_suite,  &fd_png_suite,
		&fd_view_suite,     &fd_style_panel_suite, &fd_tab_bar_suite,  &fd_reactor_suite,
	};
	return dd_test_main(argc, argv, suites, sizeof suites / sizeof suites[0]);
}

/* The crash handlers, which need the system's headers. */
#define DD_TEST_MAIN 1
#include "dd_test.h"
