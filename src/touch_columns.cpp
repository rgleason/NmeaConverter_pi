// Resizing the columns of a grid with a finger. Taken from logbookkonni_pi,
// src/LongPress.cpp.
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 2 of the License, or
// (at your option) any later version.

#include "touch_columns.h"

#include <cstdlib>
#include <memory>

#include <wx/time.h>

#ifdef __ANDROID__
// wxQt: the handle of a window is its QWidget.
#include <QtWidgets/QWidget>

// The header of this class is missing in OCPNAndroidCommon, the library has it.
// Only declare the functions used here, never create or delete an object.
class QScroller {
public:
  static bool hasScroller(QObject* target);
  static QScroller* scroller(QObject* target);
  void stop();
};
#endif

#include "android_dialog.h"
#include "ocpn_plugin.h"

static bool isTouch() {
#ifdef OWN_TITLE_ROW
  return true;
#else
  return IsTouchInterface_PlugIn();
#endif
}

namespace {
struct ColResize {
  int col = wxNOT_FOUND;
  int startX = 0;
  int startWidth = 0;
  int x = 0;
  wxLongLong last = 0;
};
}  // namespace

// Return the column whose right border is near x, or wxNOT_FOUND. The middle of
// each label is never part of the border, so that it can still be touched.
static int findColBorder(wxGrid* grid, int x, int reach) {
  int found = wxNOT_FOUND, distance = 0, right = 0, previous = wxNOT_FOUND;
  for (int pos = 0; pos <= grid->GetNumberCols(); pos++) {
    int width = 3 * reach;  // the empty space behind the last column
    int col = wxNOT_FOUND;
    if (pos < grid->GetNumberCols()) {
      col = grid->GetColAt(pos);
      width = grid->GetColSize(col);
      if (width <= 0) continue;  // hidden
    }
    if (previous != wxNOT_FOUND) {
      const int d = x - right;
      const int limit =
          wxMin(reach, (d < 0 ? grid->GetColSize(previous) : width) / 3);
      if (abs(d) <= limit && (found == wxNOT_FOUND || abs(d) < distance)) {
        found = previous;
        distance = abs(d);
      }
    }
    right += width;
    previous = col;
  }
  return found;
}

// Qt scrolls the table if a finger is moved. It then sends a release of the
// button far outside of the screen and no more events to the window.
static void stopScrolling(wxWindow* win) {
#ifdef __ANDROID__
  for (QWidget* w = static_cast<QWidget*>(win->GetHandle()); w;
       w = w->parentWidget())
    if (QScroller::hasScroller(w)) QScroller::scroller(w)->stop();
#else
  wxUnusedVar(win);
#endif
}

void EnableTouchColResize(wxGrid* grid, int reach) {
  wxWindow* win = grid->GetGridColLabelWindow();
  auto resize = std::make_shared<ColResize>();

  const auto update = [=](bool finished) {
    // Drawing a large table takes time, don't do it for each move.
    const wxLongLong now = wxGetUTCTimeMillis();
    if (!finished && now - resize->last < 60) return;
    resize->last = now;
    // A width of 0 hides the column.
    const int width = wxMax(resize->startWidth + resize->x - resize->startX,
                            reach);
    if (width != grid->GetColSize(resize->col))
      grid->SetColSize(resize->col, width);
  };

  const auto start = [=](wxMouseEvent& ev) {
    resize->col = wxNOT_FOUND;
    if (isTouch() && grid->CanDragColSize(0)) {
      int x, y;
      grid->CalcUnscrolledPosition(ev.GetX(), 0, &x, &y);
      resize->col = findColBorder(grid, x, reach);
    }
    if (resize->col == wxNOT_FOUND) {
      ev.Skip();
      return;
    }
    if (grid->IsCellEditControlEnabled()) grid->DisableCellEditControl();
    stopScrolling(win);
    resize->x = resize->startX = win->ClientToScreen(ev.GetPosition()).x;
    resize->startWidth = grid->GetColSize(resize->col);
    if (!win->HasCapture()) win->CaptureMouse();
  };
  win->Bind(wxEVT_LEFT_DOWN, start);
  // Touching twice in a short time is a double click.
  win->Bind(wxEVT_LEFT_DCLICK, start);
  win->Bind(wxEVT_MOTION, [=](wxMouseEvent& ev) {
    if (resize->col == wxNOT_FOUND) {
      ev.Skip();
    } else if (ev.LeftIsDown()) {
      stopScrolling(win);
      resize->x = win->ClientToScreen(ev.GetPosition()).x;
      update(false);
    }
  });
  win->Bind(wxEVT_LEFT_UP, [=](wxMouseEvent& ev) {
    if (resize->col == wxNOT_FOUND) {
      ev.Skip();
      return;
    }
    // Don't use the position of this event, it can be outside of the screen.
    // Only touching the border doesn't change anything.
    if (resize->x != resize->startX) update(true);
    resize->col = wxNOT_FOUND;
    if (win->HasCapture()) win->ReleaseMouse();
  });
  win->Bind(wxEVT_MOUSE_CAPTURE_LOST, [=](wxMouseCaptureLostEvent& ev) {
    if (resize->col == wxNOT_FOUND) ev.Skip();
    resize->col = wxNOT_FOUND;
  });
}
