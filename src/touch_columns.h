// Resizing the columns of a grid with a finger.

#ifndef TOUCH_COLUMNS_H_
#define TOUCH_COLUMNS_H_

#include <wx/grid.h>

// Drag the border between two column labels to resize the left one. wxGrid
// itself needs a mouse that moves over the border first. Active on Android,
// and elsewhere if OpenCPN uses its touch interface.
// reach: how far from the border, in pixels, a finger still gets hold of it.
void EnableTouchColResize(wxGrid* grid, int reach);

#endif  // TOUCH_COLUMNS_H_
