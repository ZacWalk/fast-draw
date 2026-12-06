// The document tab strip: libdesktop's tab strip in fast-draw's chrome - the
// active document's tab raised into the page, the accent along its top - with a
// close button on each tab and one after the last for a new document. The window
// owns the documents: the strip reports what the user chose or asks for, and the
// window gives it the tabs again.

#pragma once

#include "ui.h"

#include "libdesktop/ui/tab_view.h"

#include <functional>

// How the strip looks at a scale, which the window gives it again as the scale
// changes: its fonts are made for one.
ui::tab_styles DocumentTabStyles(double dpiScale);

// A press chooses a tab; a tab's close button or a middle click on it asks to
// close it, and the button after the last asks for a new document. The strip
// leaves the keyboard with the document, whose Ctrl+Tab steps through the tabs.
ui::tab_strip_ptr MakeDocumentTabs(double dpiScale, std::function<void(int)> onSelect, std::function<void(int)> onClose,
                                   std::function<void()> onNewTab);
