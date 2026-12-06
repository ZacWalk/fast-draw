#include "png_export.h"

#include "file_io.h"

#include <libfiles/encode.h>

#include <new>
#include <string>

namespace
{
	// libfiles says why an encode failed in its result, and throws only when memory runs out.
	libfiles::result<libfiles::encoded> EncodePng(const libfiles::image_view& image)
	{
		try
		{
			return libfiles::encode_png(image, {});
		}
		catch (const std::bad_alloc&)
		{
			return {libfiles::error::resource_limit, "out of memory"};
		}
	}
}

void WritePng(const core::const_surface_ptr& surface, const std::filesystem::path& path)
{
	if (!surface || surface->empty()) throw FileError("there is nothing to save");
	// A page the software renderer drew is top-down bgra8, which libfiles writes as an RGBA PNG.
	if (surface->format() != core::pixel_format::bgra8) throw FileError("the image is not a BGRA surface");

	static_assert(std::to_underlying(core::pixel_format::bgra8) == std::to_underlying(libfiles::pixel_format::bgra8));
	const auto encoded = EncodePng(core::view_as<libfiles::image_view>(surface->view()));
	if (!encoded) throw FileError("PNG encode failed: " + std::string(encoded.message()));
	if (encoded->data.empty()) throw FileError("PNG encoder returned no data");
	for (const auto& note : encoded->notes) core::trace("fast-draw PNG encoder: " + note);
	WriteFileBytes(path, encoded->data);
}
