// Printing where there is none: platform::can_print() is false and Print is not offered, so a print asked for anyway
// prints nothing and says so.

#include "print_backend.h"

bool PrintDocument(View&)
{
	return false;
}
