// Explicit application print backend.  libdesktop owns the window and UI frame
// boundary; Windows' printer dialog and printer DC are specific to this
// document renderer and therefore stay isolated in print_backend.cpp, built on
// Windows alone. Elsewhere platform::can_print() is false, Print is not
// offered, and print_backend_unavailable.cpp prints nothing.

#pragma once

class View;

bool PrintDocument(View& view);
