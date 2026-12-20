#include "dd_test.h"
#include "fd.h"

static void rect_dimensions(dd_test* t)
{
	const ld_rect rect = {10, 20, 40, 60};
	DD_EXPECT_EQ_I64(t, 30, rect.right - rect.left);
	DD_EXPECT_EQ_I64(t, 40, rect.bottom - rect.top);
	DD_EXPECT_EQ_I64(t, 10, rect.left);
	DD_EXPECT_EQ_I64(t, 20, rect.top);
	DD_EXPECT_EQ_I64(t, 40, rect.right);
	DD_EXPECT_EQ_I64(t, 60, rect.bottom);
}

static void rect_normalize_swaps_inverted_edges(dd_test* t)
{
	/* Document rectangles have y pointing up, so top > bottom is normal. */
	const ld_rect original = {40, 60, 10, 20};
	const ld_rect norm = fd_rect_normalized(original);
	DD_EXPECT_EQ_I64(t, 10, norm.left);
	DD_EXPECT_EQ_I64(t, 20, norm.top);
	DD_EXPECT_EQ_I64(t, 40, norm.right);
	DD_EXPECT_EQ_I64(t, 60, norm.bottom);
	DD_EXPECT_EQ_I64(t, 40, original.left);
}

static void rect_emptiness(dd_test* t)
{
	const ld_rect zero = {0, 0, 0, 0};
	const ld_rect inverted = {10, 10, 5, 20};
	const ld_rect unit = {0, 0, 1, 1};
	DD_EXPECT(t, ld_rect_is_empty(zero));
	DD_EXPECT(t, ld_rect_is_empty(inverted));
	DD_EXPECT(t, !ld_rect_is_empty(unit));
}

static void rect_intersect_and_union(dd_test* t)
{
	const ld_rect a = {0, 0, 10, 10};
	const ld_rect b = {5, 5, 20, 20};
	const ld_rect far = {50, 50, 60, 60};

	const ld_rect inter = ld_rect_intersect(a, b);
	const ld_rect uni = ld_rect_union(a, b);
	DD_EXPECT(t, fd_rect_equal(inter, (ld_rect){5, 5, 10, 10}));
	DD_EXPECT(t, fd_rect_equal(uni, (ld_rect){0, 0, 20, 20}));
	DD_EXPECT(t, ld_rect_is_empty(ld_rect_intersect(a, far)));
}

static void rect_inflate_and_offset(dd_test* t)
{
	ld_rect rect = {10, 10, 20, 20};
	rect = fd_rect_inflate(rect, 5, 2);
	DD_EXPECT(t, fd_rect_equal(rect, (ld_rect){5, 8, 25, 22}));

	rect = fd_rect_offset(rect, -5, -8);
	DD_EXPECT(t, fd_rect_equal(rect, (ld_rect){0, 0, 20, 14}));

	rect = ld_rect_offset(rect, (ld_point){1, 2});
	DD_EXPECT(t, fd_rect_equal(rect, (ld_rect){1, 2, 21, 16}));
}

static void rect_from_point_and_size(dd_test* t)
{
	const ld_point origin = {10, 20};
	const ld_size size = {30, -40};
	const ld_rect rect = {origin.x, origin.y, origin.x + size.width, origin.y + size.height};
	DD_EXPECT(t, fd_rect_equal(rect, (ld_rect){10, 20, 40, -20}));
}

static void point_arithmetic(dd_test* t)
{
	const ld_point a = {10, 20};
	const ld_point b = {3, 4};

	const ld_point plus = ld_point_offset(a, (ld_size){1, 2});
	const ld_point minus = ld_point_offset(a, (ld_size){-1, -2});
	const ld_size diff = {a.x - b.x, a.y - b.y};
	const ld_point moved = ld_point_offset(a, (ld_size){5, 5});

	DD_EXPECT(t, plus.x == 11 && plus.y == 22);
	DD_EXPECT(t, minus.x == 9 && minus.y == 18);
	DD_EXPECT(t, diff.width == 7 && diff.height == 16);
	DD_EXPECT(t, moved.x == 15 && moved.y == 25);
}

static const dd_test_case geometry_cases[] = {
	{"rect_dimensions", rect_dimensions},
	{"rect_normalize_swaps_inverted_edges", rect_normalize_swaps_inverted_edges},
	{"rect_emptiness", rect_emptiness},
	{"rect_intersect_and_union", rect_intersect_and_union},
	{"rect_inflate_and_offset", rect_inflate_and_offset},
	{"rect_from_point_and_size", rect_from_point_and_size},
	{"point_arithmetic", point_arithmetic},
};

const dd_test_suite fd_geometry_suite = {
	"geometry",
	geometry_cases,
	sizeof geometry_cases / sizeof geometry_cases[0],
};
