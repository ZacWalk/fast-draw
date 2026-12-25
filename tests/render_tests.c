#include "dd_test.h"
#include "fd.h"

#include "libdesktop/draw/test_host.h"

#include <math.h>
#include <string.h>

static fd_transform test_transform(void)
{
	const fd_transform t = {1.0f, 200.0f, 100.0f};
	return t;
}

static fd_object box_with(fd_style style)
{
	return fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){-100, 50, 100, -50}, style);
}

static bool near_point(ld_pointf actual, double x, double y)
{
	return fabs((double)actual.x - x) < 0.01 && fabs((double)actual.y - y) < 0.01;
}

static bool near_colour(draw_color actual, draw_color expected)
{
	return fabs((double)actual.r - (double)expected.r) < 0.005 && fabs((double)actual.g - (double)expected.g) < 0.005 &&
	       fabs((double)actual.b - (double)expected.b) < 0.005 && fabs((double)actual.a - (double)expected.a) < 0.005;
}

static fd_rectf points_extent(draw_pointf_view pts)
{
	fd_rectf extent = {1e9f, 1e9f, -1e9f, -1e9f};
	for (size_t i = 0; i < pts.len; ++i)
	{
		if (pts.p[i].x < extent.left)
		{
			extent.left = pts.p[i].x;
		}
		if (pts.p[i].y < extent.top)
		{
			extent.top = pts.p[i].y;
		}
		if (pts.p[i].x > extent.right)
		{
			extent.right = pts.p[i].x;
		}
		if (pts.p[i].y > extent.bottom)
		{
			extent.bottom = pts.p[i].y;
		}
	}
	return extent;
}

static void transform_maps_document_space_with_y_up(dd_test* t)
{
	const fd_transform tr = {2.0f, 100.0f, 50.0f};
	const ld_pointf device = fd_to_device(tr, (ld_point){10, 10});
	DD_EXPECT_NEAR(t, 120.0, (double)device.x, 0.01);
	DD_EXPECT_NEAR(t, 30.0, (double)device.y, 0.01);
	const ld_point back = fd_to_doc(tr, device);
	DD_EXPECT(t, back.x == 10 && back.y == 10);
}

static void transform_normalizes_an_inverted_rect(dd_test* t)
{
	const fd_transform tr = {1.0f, 0.0f, 0.0f};
	const fd_rectf device = fd_to_device_rect(tr, (ld_rect){-10, 20, 30, -40});
	DD_EXPECT(t, device.left < device.right);
	DD_EXPECT(t, device.top < device.bottom);
}

static void path_containment_uses_the_outline(dd_test* t)
{
	fd_path rect;
	fd_path_clear(&rect);
	fd_path_add_rect(&rect, (fd_rectf){10.0f, 10.0f, 50.0f, 30.0f});
	DD_EXPECT(t, fd_path_contains(&rect, (ld_pointf){30.0f, 20.0f}));
	DD_EXPECT(t, !fd_path_contains(&rect, (ld_pointf){5.0f, 20.0f}));

	fd_path ellipse;
	fd_path_clear(&ellipse);
	fd_path_add_ellipse(&ellipse, (fd_rectf){0.0f, 0.0f, 100.0f, 100.0f});
	DD_EXPECT(t, fd_path_contains(&ellipse, (ld_pointf){50.0f, 50.0f}));
	DD_EXPECT(t, !fd_path_contains(&ellipse, (ld_pointf){4.0f, 4.0f}));
}

static void open_contours_are_not_treated_as_areas(dd_test* t)
{
	const ld_pointf points[3] = {{0.0f, 0.0f}, {50.0f, 0.0f}, {50.0f, 50.0f}};
	fd_path line;
	fd_path_clear(&line);
	fd_path_add_polyline(&line, points, 3);

	DD_EXPECT(t, !fd_path_contains(&line, (ld_pointf){40.0f, 10.0f}));
	DD_EXPECT(t, fd_path_near_edge(&line, (ld_pointf){25.0f, 1.0f}, 2.0f));
	DD_EXPECT(t, !fd_path_near_edge(&line, (ld_pointf){25.0f, 20.0f}, 2.0f));
}

static void a_filled_shape_is_one_polygon_with_its_border(dd_test* t)
{
	const fd_style s = fd_style_default();
	const fd_object obj = box_with(s);

	dd_arena arena;
	dd_arena_init_growable(&arena, t->alloc, 64 * 1024);
	draw_list list;
	memset(&list, 0, sizeof list);
	draw_recorder rec = draw_list_begin(&list, &arena);
	fd_draw_object(&rec, &obj, test_transform());
	DD_EXPECT_OK(t, draw_list_end(&rec));

	DD_EXPECT_EQ_U64(t, 1, list.commands.len);
	if (list.commands.len == 1)
	{
		const draw_cmd* cmd = &list.commands.p[0];
		DD_EXPECT_EQ_U64(t, DRAW_OP_POLYGON, cmd->op);
		const draw_pointf_view pts = draw_list_points(&list, cmd);
		const draw_polygon_style* ps = draw_list_polygon_style(&list, cmd);
		DD_EXPECT_EQ_U64(t, 4, pts.len);
		DD_EXPECT(t, near_point(pts.p[0], 100.0, 50.0));
		DD_EXPECT(t, near_point(pts.p[2], 300.0, 150.0));
		DD_EXPECT(t, ps->fill.kind == DRAW_PAINT_SOLID);
		DD_EXPECT(t, near_colour(ps->fill.from_colour, fd_draw_colour(s.fill, 255)));
		DD_EXPECT(t, near_colour(ps->border, fd_draw_colour(s.line, 255)));
		DD_EXPECT_NEAR(t, 2.0, (double)ps->border_width, 0.001);
	}
	dd_arena_free(&arena);
}

static void a_gradient_fill_reaches_the_polygon_as_a_linear_paint(dd_test* t)
{
	fd_style s = fd_style_default();
	s.gradient = true;
	s.fill = fd_rgb(0xFF, 0x00, 0x00);
	s.fill_end = fd_rgb(0x00, 0x00, 0xFF);
	fd_object obj = box_with(s);

	dd_arena arena;
	dd_arena_init_growable(&arena, t->alloc, 64 * 1024);
	draw_list list;
	memset(&list, 0, sizeof list);
	draw_recorder rec = draw_list_begin(&list, &arena);
	fd_draw_object(&rec, &obj, test_transform());
	DD_EXPECT_OK(t, draw_list_end(&rec));
	DD_EXPECT_EQ_U64(t, 1, list.commands.len);
	if (list.commands.len == 1)
	{
		const draw_polygon_style* ps = draw_list_polygon_style(&list, &list.commands.p[0]);
		DD_EXPECT(t, ps->fill.kind == DRAW_PAINT_LINEAR);
		DD_EXPECT(t, near_colour(ps->fill.from_colour, fd_draw_colour(s.fill, 255)));
		DD_EXPECT(t, near_colour(ps->fill.to_colour, fd_draw_colour(s.fill_end, 255)));
		DD_EXPECT(t, near_point(ps->fill.from, 100.0, 50.0));
		DD_EXPECT(t, near_point(ps->fill.to, 100.0, 150.0));
	}

	obj.style.direction = FD_GRADIENT_RIGHT;
	memset(&list, 0, sizeof list);
	rec = draw_list_begin(&list, &arena);
	fd_draw_object(&rec, &obj, test_transform());
	DD_EXPECT_OK(t, draw_list_end(&rec));
	if (list.commands.len == 1)
	{
		const draw_polygon_style* ps = draw_list_polygon_style(&list, &list.commands.p[0]);
		DD_EXPECT(t, ps->fill.kind == DRAW_PAINT_LINEAR);
		DD_EXPECT(t, near_point(ps->fill.from, 100.0, 50.0));
		DD_EXPECT(t, near_point(ps->fill.to, 300.0, 50.0));
	}
	dd_arena_free(&arena);
}

static void a_shape_without_fill_or_line_leaves_them_out(dd_test* t)
{
	dd_arena arena;
	dd_arena_init_growable(&arena, t->alloc, 64 * 1024);
	draw_list list;

	fd_style outline = fd_style_default();
	outline.has_fill = false;
	const fd_object obj_outline = box_with(outline);
	memset(&list, 0, sizeof list);
	draw_recorder rec = draw_list_begin(&list, &arena);
	fd_draw_object(&rec, &obj_outline, test_transform());
	DD_EXPECT_OK(t, draw_list_end(&rec));
	DD_EXPECT_EQ_U64(t, 1, list.commands.len);
	if (list.commands.len == 1)
	{
		const draw_polygon_style* ps = draw_list_polygon_style(&list, &list.commands.p[0]);
		DD_EXPECT_NEAR(t, 0.0, (double)ps->fill.from_colour.a, 0.001);
		DD_EXPECT(t, ps->border_width > 0.0f && ps->border.a > 0.0f);
	}

	fd_style flat = fd_style_default();
	flat.has_line = false;
	const fd_object obj_flat = box_with(flat);
	memset(&list, 0, sizeof list);
	rec = draw_list_begin(&list, &arena);
	fd_draw_object(&rec, &obj_flat, test_transform());
	DD_EXPECT_OK(t, draw_list_end(&rec));
	DD_EXPECT_EQ_U64(t, 1, list.commands.len);
	if (list.commands.len == 1)
	{
		const draw_polygon_style* ps = draw_list_polygon_style(&list, &list.commands.p[0]);
		DD_EXPECT(t, ps->fill.from_colour.a > 0.0f);
		DD_EXPECT_NEAR(t, 0.0, (double)ps->border_width, 0.001);
	}

	fd_style nothing = fd_style_default();
	nothing.has_fill = false;
	nothing.has_line = false;
	const fd_object obj_nothing = box_with(nothing);
	memset(&list, 0, sizeof list);
	rec = draw_list_begin(&list, &arena);
	fd_draw_object(&rec, &obj_nothing, test_transform());
	DD_EXPECT_OK(t, draw_list_end(&rec));
	DD_EXPECT_EQ_U64(t, 0, list.commands.len);

	dd_arena_free(&arena);
}

static void an_arrow_is_a_round_ended_line_with_a_filled_head(dd_test* t)
{
	fd_style style = fd_style_default();
	style.has_fill = false;
	style.end_arrow = true;
	fd_object arrow = fd_object_make(FD_SHAPE_ARROW, (ld_rect){-100, 0, 100, 0}, style);

	dd_arena arena;
	dd_arena_init_growable(&arena, t->alloc, 64 * 1024);
	draw_list list;
	memset(&list, 0, sizeof list);
	draw_recorder rec = draw_list_begin(&list, &arena);
	fd_draw_object(&rec, &arrow, test_transform());
	DD_EXPECT_OK(t, draw_list_end(&rec));

	DD_EXPECT_EQ_U64(t, 2, list.commands.len);
	if (list.commands.len == 2)
	{
		const draw_cmd* line = &list.commands.p[0];
		const draw_cmd* head = &list.commands.p[1];
		DD_EXPECT_EQ_U64(t, DRAW_OP_POLYGON, line->op);
		DD_EXPECT_EQ_U64(t, DRAW_OP_POLYGON, head->op);

		const fd_rectf reach = points_extent(draw_list_points(&list, line));
		DD_EXPECT_EQ_I64(t, 99, lround((double)reach.left));
		DD_EXPECT_EQ_I64(t, 301, lround((double)reach.right));
		DD_EXPECT_EQ_I64(t, 99, lround((double)reach.top));
		DD_EXPECT_EQ_I64(t, 101, lround((double)reach.bottom));

		const draw_polygon_style* line_ps = draw_list_polygon_style(&list, line);
		DD_EXPECT(t, near_colour(line_ps->fill.from_colour, fd_draw_colour(style.line, 255)));
		DD_EXPECT_NEAR(t, 0.0, (double)line_ps->border_width, 0.001);

		const draw_pointf_view head_pts = draw_list_points(&list, head);
		const draw_polygon_style* head_ps = draw_list_polygon_style(&list, head);
		DD_EXPECT_EQ_U64(t, 3, head_pts.len);
		DD_EXPECT(t, near_point(head_pts.p[0], 300.0, 100.0));
		DD_EXPECT(t, near_colour(head_ps->fill.from_colour, fd_draw_colour(style.line, 255)));
		DD_EXPECT_NEAR(t, 0.0, (double)head_ps->border_width, 0.001);
	}

	arrow.style.start_arrow = true;
	memset(&list, 0, sizeof list);
	rec = draw_list_begin(&list, &arena);
	fd_draw_object(&rec, &arrow, test_transform());
	DD_EXPECT_OK(t, draw_list_end(&rec));
	DD_EXPECT_EQ_U64(t, 3, list.commands.len);
	dd_arena_free(&arena);
}

static void curves_and_compound_shapes_are_drawn_contour_by_contour(dd_test* t)
{
	const fd_style style = fd_style_default();
	dd_arena arena;
	dd_arena_init_growable(&arena, t->alloc, 64 * 1024);
	draw_list list;

	const fd_object ellipse_obj = fd_object_make(FD_SHAPE_ELLIPSE, (ld_rect){-100, 50, 100, -50}, style);
	memset(&list, 0, sizeof list);
	draw_recorder rec = draw_list_begin(&list, &arena);
	fd_draw_object(&rec, &ellipse_obj, test_transform());
	DD_EXPECT_OK(t, draw_list_end(&rec));
	DD_EXPECT_EQ_U64(t, 1, list.commands.len);
	if (list.commands.len == 1)
	{
		const draw_pointf_view pts = draw_list_points(&list, &list.commands.p[0]);
		DD_EXPECT(t, pts.len > 16);
		bool on_curve = true;
		for (size_t i = 0; i < pts.len; ++i)
		{
			const double x = ((double)pts.p[i].x - 200.0) / 100.0;
			const double y = ((double)pts.p[i].y - 100.0) / 50.0;
			if (fabs(x * x + y * y - 1.0) > 0.01)
			{
				on_curve = false;
			}
		}
		DD_EXPECT(t, on_curve);
	}

	const fd_object cyl = fd_object_make(FD_SHAPE_CYLINDER, (ld_rect){-100, 50, 100, -50}, style);
	memset(&list, 0, sizeof list);
	rec = draw_list_begin(&list, &arena);
	fd_draw_object(&rec, &cyl, test_transform());
	DD_EXPECT_OK(t, draw_list_end(&rec));
	DD_EXPECT_EQ_U64(t, 2, list.commands.len);

	const fd_object actor = fd_object_make(FD_SHAPE_ACTOR, (ld_rect){-100, 50, 100, -50}, style);
	memset(&list, 0, sizeof list);
	rec = draw_list_begin(&list, &arena);
	fd_draw_object(&rec, &actor, test_transform());
	DD_EXPECT_OK(t, draw_list_end(&rec));
	DD_EXPECT_EQ_U64(t, 5, list.commands.len);
	if (list.commands.len == 5)
	{
		DD_EXPECT(t, near_colour(draw_list_polygon_style(&list, &list.commands.p[0])->fill.from_colour,
		                         fd_draw_colour(style.fill, 255)));
		for (size_t i = 1; i < 5; ++i)
		{
			DD_EXPECT(t, near_colour(draw_list_polygon_style(&list, &list.commands.p[i])->fill.from_colour,
			                         fd_draw_colour(style.line, 255)));
		}
	}
	dd_arena_free(&arena);
}

static void a_long_label_is_stored_and_trimmed_to_its_shape(dd_test* t)
{
	/* Labels are kept and laid out in fd_label_rect, capped to FD_LABEL_CAPACITY on a code point boundary. */
	fd_object box = box_with(fd_style_default());
	fd_object_set_text(&box, dd_string_cstr("abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz"));
	const ld_rect label_box = fd_label_rect(&box, test_transform());
	DD_EXPECT_EQ_I64(t, 188, label_box.right - label_box.left);
	DD_EXPECT_EQ_I64(t, 88, label_box.bottom - label_box.top);
	DD_EXPECT_EQ_U64(t, 52, box.text_len);
}

static void every_shape_produces_geometry(dd_test* t)
{
	for (int i = 0; i < FD_SHAPE_COUNT; ++i)
	{
		fd_path path;
		fd_path_clear(&path);
		fd_build_shape_path((fd_shape)i, (fd_rectf){0.0f, 0.0f, 100.0f, 80.0f}, &path);
		DD_EXPECT(t, !fd_path_empty(&path));
		const fd_rectf bounds = fd_path_bounds(&path);
		DD_EXPECT(t, bounds.right - bounds.left > 0.0f);
		DD_EXPECT(t, bounds.bottom - bounds.top > 0.0f);
		/* What is drawn stays within the position, which bounds the shape for hits, selection and clipping. */
		DD_EXPECT(t, bounds.left >= -0.01f && bounds.top >= -0.01f);
		DD_EXPECT(t, bounds.right <= 100.01f && bounds.bottom <= 80.01f);
	}
}

static void arrow_head_points_at_the_tip(dd_test* t)
{
	ld_pointf tri[3];
	DD_EXPECT(t, fd_build_arrow_head((ld_pointf){100.0f, 50.0f}, (ld_pointf){0.0f, 50.0f}, 10.0f, tri));
	fd_path head;
	fd_path_clear(&head);
	fd_path_add_polygon(&head, tri, 3);
	DD_EXPECT(t, !fd_path_empty(&head));

	const fd_rectf bounds = fd_path_bounds(&head);
	DD_EXPECT(t, fabs((double)bounds.right - 100.0) <= 1.0);
	DD_EXPECT(t, fabs((double)bounds.left - 90.0) <= 1.0);
}

static void shape_labels_and_editing_caret_draw_with_text_cache(dd_test* t)
{
	const draw_text_host host = draw_test_host();
	const draw_text_cache_config cfg = {
		.fonts = 32,
		.entries = 64,
		.arena_bytes = 64 * 1024,
		.scratch_glyphs = 512,
		.scratch_lines = 64,
	};
	draw_text_cache* cache = NULL;
	if (!DD_EXPECT_OK(t, draw_text_cache_create(&host, &cfg, t->alloc, &cache)))
	{
		return;
	}

	fd_view* v = fd_view_create(t->alloc, NULL);
	if (DD_EXPECT(t, v != NULL))
	{
		fd_view_set_viewport(v, (ld_size){800, 600}, 1.0);
		fd_object box = box_with(fd_style_default());
		fd_object_set_text(&box, dd_string_cstr("Gateway"));
		const uint64_t id = fd_document_add(v->doc, &box);
		fd_view_begin_editing(v, id);

		dd_arena arena;
		dd_arena_init_growable(&arena, t->alloc, 64 * 1024);
		draw_list list;
		memset(&list, 0, sizeof list);
		draw_recorder rec = draw_list_begin(&list, &arena);
		fd_view_paint(v, &rec, (ld_rect){0, 0, 800, 600}, cache, &arena);
		DD_EXPECT_OK(t, draw_list_end(&rec));

		size_t text_cmds = 0;
		const draw_cmd* caret_cmd = NULL;
		for (size_t i = 0; i < list.commands.len; ++i)
		{
			if (list.commands.p[i].op == DRAW_OP_TEXT)
			{
				text_cmds += 1;
			}
			else if (list.commands.p[i].op == DRAW_OP_FILL_RECT)
			{
				caret_cmd = &list.commands.p[i];
			}
		}
		DD_EXPECT_EQ_U64(t, 1, text_cmds);
		DD_EXPECT(t, caret_cmd != NULL);
		if (caret_cmd != NULL)
		{
			const fd_object* o = fd_document_find(v->doc, id);
			const ld_rect label_box = fd_label_rect(o, fd_view_transform(v));
			const ld_rect r = caret_cmd->p.rect.rect;
			DD_EXPECT(t, r.left > label_box.left + (label_box.right - label_box.left) / 2);
			DD_EXPECT(t, r.right <= label_box.right && r.bottom > r.top);
		}
		dd_arena_free(&arena);
		fd_view_destroy(v);
	}
	draw_text_cache_destroy(cache, t->alloc);
}

static const dd_test_case render_cases[] = {
	{"transform_maps_document_space_with_y_up", transform_maps_document_space_with_y_up},
	{"transform_normalizes_an_inverted_rect", transform_normalizes_an_inverted_rect},
	{"path_containment_uses_the_outline", path_containment_uses_the_outline},
	{"open_contours_are_not_treated_as_areas", open_contours_are_not_treated_as_areas},
	{"a_filled_shape_is_one_polygon_with_its_border", a_filled_shape_is_one_polygon_with_its_border},
	{"a_gradient_fill_reaches_the_polygon_as_a_linear_paint", a_gradient_fill_reaches_the_polygon_as_a_linear_paint},
	{"a_shape_without_fill_or_line_leaves_them_out", a_shape_without_fill_or_line_leaves_them_out},
	{"an_arrow_is_a_round_ended_line_with_a_filled_head", an_arrow_is_a_round_ended_line_with_a_filled_head},
	{"curves_and_compound_shapes_are_drawn_contour_by_contour",
     curves_and_compound_shapes_are_drawn_contour_by_contour},
	{"a_long_label_is_stored_and_trimmed_to_its_shape", a_long_label_is_stored_and_trimmed_to_its_shape},
	{"every_shape_produces_geometry", every_shape_produces_geometry},
	{"arrow_head_points_at_the_tip", arrow_head_points_at_the_tip},
	{"shape_labels_and_editing_caret_draw_with_text_cache", shape_labels_and_editing_caret_draw_with_text_cache},
};

const dd_test_suite fd_render_suite = {
	"render",
	render_cases,
	sizeof render_cases / sizeof render_cases[0],
};
