/* Paths of flattened contours, their hit tests, and the outline of each shape. */

#include "fd.h"

#include <math.h>
#include <string.h>

static const float arc_k = 0.5523f; /* the control point offset for a quarter arc */

static ld_pointf pt(float x, float y)
{
	ld_pointf p = {x, y};
	return p;
}

static float length_of(float x, float y)
{
	return sqrtf(x * x + y * y);
}

static float distance_to_segment(ld_pointf p, ld_pointf a, ld_pointf b)
{
	const float abx = b.x - a.x;
	const float aby = b.y - a.y;
	const float length_squared = abx * abx + aby * aby;
	if (length_squared < 1e-9f)
	{
		return length_of(p.x - a.x, p.y - a.y);
	}
	float t = ((p.x - a.x) * abx + (p.y - a.y) * aby) / length_squared;
	t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
	return length_of(p.x - (a.x + abx * t), p.y - (a.y + aby * t));
}

void fd_path_clear(fd_path* p)
{
	p->point_count = 0;
	p->contour_count = 0;
	p->overflow = false;
}

static bool start_contour(fd_path* p)
{
	if (p->contour_count == FD_PATH_CONTOURS)
	{
		p->overflow = true;
		return false;
	}
	fd_contour* c = &p->contours[p->contour_count++];
	c->first = p->point_count;
	c->count = 0;
	c->closed = false;
	return true;
}

/* The open contour points go to, started where there is none. */
static fd_contour* current(fd_path* p)
{
	if (p->contour_count == 0 || p->contours[p->contour_count - 1].closed)
	{
		if (!start_contour(p))
		{
			return NULL;
		}
	}
	return &p->contours[p->contour_count - 1];
}

static void push(fd_path* p, fd_contour* c, ld_pointf point)
{
	if (p->point_count == FD_PATH_POINTS)
	{
		p->overflow = true;
		return;
	}
	p->points[p->point_count++] = point;
	c->count++;
}

void fd_path_move_to(fd_path* p, ld_pointf point)
{
	if (start_contour(p))
	{
		push(p, &p->contours[p->contour_count - 1], point);
	}
}

void fd_path_line_to(fd_path* p, ld_pointf point)
{
	fd_contour* c = current(p);
	if (c == NULL)
	{
		return;
	}
	if (c->count != 0)
	{
		const ld_pointf last = p->points[c->first + c->count - 1];
		if (fabsf(last.x - point.x) < 1e-5f && fabsf(last.y - point.y) < 1e-5f)
		{
			return;
		}
	}
	push(p, c, point);
}

void fd_path_cubic_to(fd_path* p, ld_pointf c1, ld_pointf c2, ld_pointf end)
{
	fd_contour* c = current(p);
	if (c == NULL)
	{
		return;
	}
	if (c->count == 0)
	{
		push(p, c, c1);
		if (c->count == 0)
		{
			return;
		}
	}
	const ld_pointf start = p->points[c->first + c->count - 1];
	/* The segment count from the control polygon's length: plenty for a screen. */
	const float rough = length_of(c1.x - start.x, c1.y - start.y) + length_of(c2.x - c1.x, c2.y - c1.y) +
	                    length_of(end.x - c2.x, end.y - c2.y);
	int32_t steps = (int32_t)(rough / 3.0f);
	steps = steps < 4 ? 4 : (steps > 48 ? 48 : steps);
	for (int32_t i = 1; i <= steps; ++i)
	{
		const float t = (float)i / (float)steps;
		const float u = 1.0f - t;
		const float a = u * u * u;
		const float b = 3.0f * u * u * t;
		const float d = 3.0f * u * t * t;
		const float e = t * t * t;
		push(p, c, pt(start.x * a + c1.x * b + c2.x * d + end.x * e, start.y * a + c1.y * b + c2.y * d + end.y * e));
	}
}

void fd_path_close(fd_path* p)
{
	if (p->contour_count != 0)
	{
		p->contours[p->contour_count - 1].closed = true;
	}
}

void fd_path_add_rect(fd_path* p, fd_rectf r)
{
	fd_path_move_to(p, pt(r.left, r.top));
	fd_path_line_to(p, pt(r.right, r.top));
	fd_path_line_to(p, pt(r.right, r.bottom));
	fd_path_line_to(p, pt(r.left, r.bottom));
	fd_path_close(p);
}

void fd_path_add_round_rect(fd_path* p, fd_rectf r, float radius)
{
	const float w = r.right - r.left;
	const float h = r.bottom - r.top;
	radius = fminf(radius, fminf(w, h) * 0.5f);
	if (radius <= 0.5f)
	{
		fd_path_add_rect(p, r);
		return;
	}
	const float k = radius * arc_k;
	fd_path_move_to(p, pt(r.left + radius, r.top));
	fd_path_line_to(p, pt(r.right - radius, r.top));
	fd_path_cubic_to(p, pt(r.right - radius + k, r.top), pt(r.right, r.top + radius - k), pt(r.right, r.top + radius));
	fd_path_line_to(p, pt(r.right, r.bottom - radius));
	fd_path_cubic_to(p, pt(r.right, r.bottom - radius + k), pt(r.right - radius + k, r.bottom),
	                 pt(r.right - radius, r.bottom));
	fd_path_line_to(p, pt(r.left + radius, r.bottom));
	fd_path_cubic_to(p, pt(r.left + radius - k, r.bottom), pt(r.left, r.bottom - radius + k),
	                 pt(r.left, r.bottom - radius));
	fd_path_line_to(p, pt(r.left, r.top + radius));
	fd_path_cubic_to(p, pt(r.left, r.top + radius - k), pt(r.left + radius - k, r.top), pt(r.left + radius, r.top));
	fd_path_close(p);
}

void fd_path_add_ellipse(fd_path* p, fd_rectf r)
{
	const float cx = (r.left + r.right) * 0.5f;
	const float cy = (r.top + r.bottom) * 0.5f;
	const float rx = (r.right - r.left) * 0.5f;
	const float ry = (r.bottom - r.top) * 0.5f;
	const float kx = rx * arc_k;
	const float ky = ry * arc_k;
	fd_path_move_to(p, pt(cx, cy - ry));
	fd_path_cubic_to(p, pt(cx + kx, cy - ry), pt(cx + rx, cy - ky), pt(cx + rx, cy));
	fd_path_cubic_to(p, pt(cx + rx, cy + ky), pt(cx + kx, cy + ry), pt(cx, cy + ry));
	fd_path_cubic_to(p, pt(cx - kx, cy + ry), pt(cx - rx, cy + ky), pt(cx - rx, cy));
	fd_path_cubic_to(p, pt(cx - rx, cy - ky), pt(cx - kx, cy - ry), pt(cx, cy - ry));
	fd_path_close(p);
}

void fd_path_add_polygon(fd_path* p, const ld_pointf* points, uint32_t count)
{
	if (count == 0)
	{
		return;
	}
	fd_path_add_polyline(p, points, count);
	fd_path_close(p);
}

void fd_path_add_polyline(fd_path* p, const ld_pointf* points, uint32_t count)
{
	if (count == 0)
	{
		return;
	}
	fd_path_move_to(p, points[0]);
	for (uint32_t i = 1; i < count; ++i)
	{
		fd_path_line_to(p, points[i]);
	}
}

bool fd_path_empty(const fd_path* p)
{
	for (uint32_t i = 0; i < p->contour_count; ++i)
	{
		if (p->contours[i].count >= 2)
		{
			return false;
		}
	}
	return true;
}

fd_rectf fd_path_bounds(const fd_path* p)
{
	fd_rectf b = {1e30f, 1e30f, -1e30f, -1e30f};
	if (p->point_count == 0)
	{
		fd_rectf none = {0.0f, 0.0f, 0.0f, 0.0f};
		return none;
	}
	for (uint32_t i = 0; i < p->point_count; ++i)
	{
		const ld_pointf q = p->points[i];
		b.left = fminf(b.left, q.x);
		b.top = fminf(b.top, q.y);
		b.right = fmaxf(b.right, q.x);
		b.bottom = fmaxf(b.bottom, q.y);
	}
	return b;
}

bool fd_path_contains(const fd_path* p, ld_pointf point)
{
	int32_t winding = 0;
	for (uint32_t ci = 0; ci < p->contour_count; ++ci)
	{
		const fd_contour* c = &p->contours[ci];
		if (!c->closed || c->count < 3)
		{
			continue;
		}
		const ld_pointf* points = &p->points[c->first];
		for (uint32_t i = 0; i < c->count; ++i)
		{
			const ld_pointf a = points[i];
			const ld_pointf b = points[(i + 1) % c->count];
			if (a.y == b.y)
			{
				continue;
			}
			if ((a.y <= point.y) == (b.y <= point.y))
			{
				continue;
			}
			const float x = a.x + (point.y - a.y) * (b.x - a.x) / (b.y - a.y);
			if (x > point.x)
			{
				winding += b.y > a.y ? 1 : -1;
			}
		}
	}
	return winding != 0;
}

bool fd_path_near_edge(const fd_path* p, ld_pointf point, float tolerance)
{
	for (uint32_t ci = 0; ci < p->contour_count; ++ci)
	{
		const fd_contour* c = &p->contours[ci];
		if (c->count < 2)
		{
			continue;
		}
		const ld_pointf* points = &p->points[c->first];
		const uint32_t count = c->closed ? c->count : c->count - 1;
		for (uint32_t i = 0; i < count; ++i)
		{
			if (distance_to_segment(point, points[i], points[(i + 1) % c->count]) <= tolerance)
			{
				return true;
			}
		}
	}
	return false;
}

/* ---- Shapes --------------------------------------------------------------------------------------------------- */

typedef struct shape_info
{
	dd_string name;
	dd_string label;
} shape_info;

/* Indexed by fd_shape. */
static const shape_info shapes[FD_SHAPE_COUNT] = {
	// clang-format off
	{DD_STR("rectangle"), DD_STR("Rectangle")},  {DD_STR("roundRect"), DD_STR("Rounded")},
	{DD_STR("ellipse"), DD_STR("Ellipse")},      {DD_STR("diamond"), DD_STR("Decision")},
	{DD_STR("triangle"), DD_STR("Triangle")},    {DD_STR("hexagon"), DD_STR("Service")},
	{DD_STR("parallelogram"), DD_STR("Data")},   {DD_STR("chevron"), DD_STR("Stage")},
	{DD_STR("cylinder"), DD_STR("Database")},    {DD_STR("component"), DD_STR("Component")},
	{DD_STR("document"), DD_STR("Document")},    {DD_STR("note"), DD_STR("Note")},
	{DD_STR("cloud"), DD_STR("Cloud")},          {DD_STR("actor"), DD_STR("Actor")},
	{DD_STR("line"), DD_STR("Line")},            {DD_STR("arrow"), DD_STR("Arrow")},
	// clang-format on
};

dd_string fd_shape_name(fd_shape kind)
{
	const uint32_t index = (uint32_t)kind;
	return index < FD_SHAPE_COUNT ? shapes[index].name : shapes[0].name;
}

dd_string fd_shape_label(fd_shape kind)
{
	const uint32_t index = (uint32_t)kind;
	return index < FD_SHAPE_COUNT ? shapes[index].label : shapes[0].label;
}

fd_shape fd_shape_from_name(dd_string name, fd_shape fallback)
{
	for (uint32_t i = 0; i < FD_SHAPE_COUNT; ++i)
	{
		if (shapes[i].name.len == name.len && memcmp(shapes[i].name.p, name.p, name.len) == 0)
		{
			return (fd_shape)i;
		}
	}
	return fallback;
}

bool fd_shape_from_name_nocase(dd_string name, fd_shape* out)
{
	for (uint32_t i = 0; i < FD_SHAPE_COUNT; ++i)
	{
		if (fd_string_equal_nocase(shapes[i].name, name))
		{
			*out = (fd_shape)i;
			return true;
		}
	}
	return false;
}

static void add_line(fd_path* out, ld_pointf a, ld_pointf b)
{
	const ld_pointf points[2] = {a, b};
	fd_path_add_polyline(out, points, 2);
}

static void add_cylinder(fd_path* out, fd_rectf r)
{
	const float w = r.right - r.left;
	const float h = r.bottom - r.top;
	const float rx = w * 0.5f;
	const float ry = fminf(h * 0.28f, w * 0.5f) * 0.5f;
	const float cx = (r.left + r.right) * 0.5f;
	const float top_y = r.top + ry;
	const float bottom_y = r.bottom - ry;
	fd_path_move_to(out, pt(r.left, top_y));
	fd_path_cubic_to(out, pt(r.left, top_y - ry * arc_k), pt(cx - rx * arc_k, r.top), pt(cx, r.top));
	fd_path_cubic_to(out, pt(cx + rx * arc_k, r.top), pt(r.right, top_y - ry * arc_k), pt(r.right, top_y));
	fd_path_line_to(out, pt(r.right, bottom_y));
	fd_path_cubic_to(out, pt(r.right, bottom_y + ry * arc_k), pt(cx + rx * arc_k, r.bottom), pt(cx, r.bottom));
	fd_path_cubic_to(out, pt(cx - rx * arc_k, r.bottom), pt(r.left, bottom_y + ry * arc_k), pt(r.left, bottom_y));
	fd_path_close(out);
	fd_rectf lid = {r.left, r.top, r.right, r.top + ry * 2.0f};
	fd_path_add_ellipse(out, lid);
}

static void add_document(fd_path* out, fd_rectf r)
{
	const float wave = (r.bottom - r.top) * 0.16f;
	const float w = r.right - r.left;
	fd_path_move_to(out, pt(r.left, r.top));
	fd_path_line_to(out, pt(r.right, r.top));
	fd_path_line_to(out, pt(r.right, r.bottom - wave));
	fd_path_cubic_to(out, pt(r.right - w * 0.28f, r.bottom - wave * 2.4f),
	                 pt(r.left + w * 0.28f, r.bottom + wave * 0.9f), pt(r.left, r.bottom - wave));
	fd_path_close(out);
}

static void add_note(fd_path* out, fd_rectf r)
{
	const float fold = fminf(r.right - r.left, r.bottom - r.top) * 0.3f;
	const ld_pointf sheet[5] = {pt(r.left, r.top), pt(r.right - fold, r.top), pt(r.right, r.top + fold),
	                            pt(r.right, r.bottom), pt(r.left, r.bottom)};
	const ld_pointf corner[3] = {pt(r.right - fold, r.top), pt(r.right, r.top + fold),
	                             pt(r.right - fold, r.top + fold)};
	fd_path_add_polygon(out, sheet, 5);
	fd_path_add_polygon(out, corner, 3);
}

static void add_component(fd_path* out, fd_rectf r)
{
	const float w = r.right - r.left;
	const float h = r.bottom - r.top;
	const float tab_width = fminf(w * 0.3f, h * 0.45f);
	const float tab_height = fminf(h * 0.18f, tab_width * 0.7f);
	const fd_rectf body = {r.left + tab_width * 0.5f, r.top, r.right, r.bottom};
	const fd_rectf upper = {r.left, r.top + h * 0.2f, r.left + tab_width, r.top + h * 0.2f + tab_height};
	const fd_rectf lower = {r.left, r.bottom - h * 0.2f - tab_height, r.left + tab_width, r.bottom - h * 0.2f};
	fd_path_add_rect(out, body);
	fd_path_add_rect(out, upper);
	fd_path_add_rect(out, lower);
}

/* Fits the points from first on to r, each axis scaled on its own: a shape whose curves reach past its control points
   is drawn, hit and clipped within its position all the same. */
static void fit_points(fd_path* out, uint32_t first, fd_rectf r)
{
	float left = 1e30f;
	float top = 1e30f;
	float right = -1e30f;
	float bottom = -1e30f;
	for (uint32_t i = first; i < out->point_count; ++i)
	{
		left = fminf(left, out->points[i].x);
		top = fminf(top, out->points[i].y);
		right = fmaxf(right, out->points[i].x);
		bottom = fmaxf(bottom, out->points[i].y);
	}
	const float w = right - left;
	const float h = bottom - top;
	if (w <= 1e-6f || h <= 1e-6f)
	{
		return;
	}
	const float sx = (r.right - r.left) / w;
	const float sy = (r.bottom - r.top) / h;
	for (uint32_t i = first; i < out->point_count; ++i)
	{
		out->points[i] = pt(r.left + (out->points[i].x - left) * sx, r.top + (out->points[i].y - top) * sy);
	}
}

static void add_cloud(fd_path* out, fd_rectf r)
{
	enum
	{
		bumps = 9
	};
	const uint32_t first = out->point_count;
	const float cx = (r.left + r.right) * 0.5f;
	const float cy = (r.top + r.bottom) * 0.5f;
	const float rx = (r.right - r.left) * 0.36f;
	const float ry = (r.bottom - r.top) * 0.32f;
	const float bulge = fminf(r.right - r.left, r.bottom - r.top) * 0.30f;
	ld_pointf ring[bumps];
	for (int i = 0; i < bumps; ++i)
	{
		const float angle = 6.2831853f * (float)i / (float)bumps - 1.5707963f;
		ring[i] = pt(cx + cosf(angle) * rx, cy + sinf(angle) * ry);
	}
	fd_path_move_to(out, ring[0]);
	for (int i = 0; i < bumps; ++i)
	{
		const ld_pointf a = ring[i];
		const ld_pointf b = ring[(i + 1) % bumps];
		float ox = (a.x + b.x) * 0.5f - cx;
		float oy = (a.y + b.y) * 0.5f - cy;
		const float length = length_of(ox, oy);
		if (length > 1e-4f)
		{
			ox = ox / length * bulge;
			oy = oy / length * bulge;
		}
		fd_path_cubic_to(out, pt(a.x + ox, a.y + oy), pt(b.x + ox, b.y + oy), b);
	}
	fd_path_close(out);
	fit_points(out, first, r);
}

static void add_actor(fd_path* out, fd_rectf r)
{
	const float w = r.right - r.left;
	const float h = r.bottom - r.top;
	const float head = fminf(w * 0.3f, h * 0.22f) * 0.5f;
	const float cx = (r.left + r.right) * 0.5f;
	const float neck = r.top + head * 2.0f;
	const float hip = r.top + h * 0.62f;
	const float reach = fminf(w * 0.5f, h * 0.45f);
	const float arms = neck + (hip - neck) * 0.35f;
	const fd_rectf face = {cx - head, r.top, cx + head, neck};
	fd_path_add_ellipse(out, face);
	add_line(out, pt(cx, neck), pt(cx, hip));
	add_line(out, pt(cx - reach, arms), pt(cx + reach, arms));
	add_line(out, pt(cx, hip), pt(cx - reach * 0.8f, r.bottom));
	add_line(out, pt(cx, hip), pt(cx + reach * 0.8f, r.bottom));
}

void fd_build_line_path(ld_pointf start, ld_pointf end, fd_path* out)
{
	add_line(out, start, end);
}

bool fd_build_arrow_head(ld_pointf tip, ld_pointf from, float size, ld_pointf out[3])
{
	float dx = tip.x - from.x;
	float dy = tip.y - from.y;
	const float length = length_of(dx, dy);
	if (length < 1e-3f || size <= 0.0f)
	{
		return false;
	}
	dx /= length;
	dy /= length;
	const ld_pointf base = pt(tip.x - dx * size, tip.y - dy * size);
	const float half = size * 0.42f;
	const float nx = -dy * half;
	const float ny = dx * half;
	out[0] = tip;
	out[1] = pt(base.x + nx, base.y + ny);
	out[2] = pt(base.x - nx, base.y - ny);
	return true;
}

void fd_build_shape_path(fd_shape kind, fd_rectf bounds, fd_path* out)
{
	fd_rectf r = bounds;
	if (r.right - r.left < 1.0f)
	{
		r.right = r.left + 1.0f;
	}
	if (r.bottom - r.top < 1.0f)
	{
		r.bottom = r.top + 1.0f;
	}
	const float w = r.right - r.left;
	const float h = r.bottom - r.top;
	const float cx = (r.left + r.right) * 0.5f;
	const float cy = (r.top + r.bottom) * 0.5f;

	switch (kind)
	{
	case FD_SHAPE_RECTANGLE: fd_path_add_rect(out, r); break;
	case FD_SHAPE_ROUND_RECT: fd_path_add_round_rect(out, r, fminf(w, h) * 0.2f); break;
	case FD_SHAPE_ELLIPSE: fd_path_add_ellipse(out, r); break;
	case FD_SHAPE_DIAMOND:
	{
		const ld_pointf p[4] = {pt(cx, r.top), pt(r.right, cy), pt(cx, r.bottom), pt(r.left, cy)};
		fd_path_add_polygon(out, p, 4);
		break;
	}
	case FD_SHAPE_TRIANGLE:
	{
		const ld_pointf p[3] = {pt(cx, r.top), pt(r.right, r.bottom), pt(r.left, r.bottom)};
		fd_path_add_polygon(out, p, 3);
		break;
	}
	case FD_SHAPE_HEXAGON:
	{
		const float inset = w * 0.22f;
		const ld_pointf p[6] = {pt(r.left + inset, r.top),     pt(r.right - inset, r.top),   pt(r.right, cy),
		                        pt(r.right - inset, r.bottom), pt(r.left + inset, r.bottom), pt(r.left, cy)};
		fd_path_add_polygon(out, p, 6);
		break;
	}
	case FD_SHAPE_PARALLELOGRAM:
	{
		const float inset = w * 0.22f;
		const ld_pointf p[4] = {pt(r.left + inset, r.top), pt(r.right, r.top), pt(r.right - inset, r.bottom),
		                        pt(r.left, r.bottom)};
		fd_path_add_polygon(out, p, 4);
		break;
	}
	case FD_SHAPE_CHEVRON:
	{
		const float inset = fminf(w * 0.25f, h * 0.5f);
		const ld_pointf p[6] = {pt(r.left, r.top),    pt(r.right - inset, r.top),
		                        pt(r.right, cy),      pt(r.right - inset, r.bottom),
		                        pt(r.left, r.bottom), pt(r.left + inset, cy)};
		fd_path_add_polygon(out, p, 6);
		break;
	}
	case FD_SHAPE_CYLINDER: add_cylinder(out, r); break;
	case FD_SHAPE_COMPONENT: add_component(out, r); break;
	case FD_SHAPE_DOCUMENT: add_document(out, r); break;
	case FD_SHAPE_NOTE: add_note(out, r); break;
	case FD_SHAPE_CLOUD: add_cloud(out, r); break;
	case FD_SHAPE_ACTOR: add_actor(out, r); break;
	case FD_SHAPE_LINE:
	case FD_SHAPE_ARROW: fd_build_line_path(pt(r.left, r.bottom), pt(r.right, r.top), out); break;
	}
}
