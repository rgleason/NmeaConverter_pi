// Dialogs on Android: a header bar, a resize corner, and sizes that follow
// the screen.
//
// Android draws no title bar, so there is nothing to drag and no X to tap,
// and its wxWidgets does not scale fixed fonts and pixel sizes. Everything
// here is sized from OpenCPN's own dialog font, which OpenCPN sets for the
// screen and the user's font settings.
//
// For a test on a desktop, compile with OWN_TITLE_ROW defined.

#ifndef ANDROID_DIALOG_H_
#define ANDROID_DIALOG_H_

#if defined(__OCPN__ANDROID__) && !defined(OWN_TITLE_ROW)
#define OWN_TITLE_ROW
#endif

#ifdef OWN_TITLE_ROW

#include <functional>
#include <memory>
#include <vector>

#include <wx/wx.h>
#include <wx/grid.h>

namespace android_dialog {

// The part of the screen for windows: inside OpenCPN's window, so not under
// the status bar or the navigation bar.
wxRect UsableScreen();

// Puts the window at this place and size, or as near as fits on the screen.
void PlaceOnScreen(wxWindow* window, wxRect rect);

// How the header bar and the resize corner act on what they belong to: a
// dialog, or a pane of OpenCPN's wxAuiManager.
struct Frame {
  std::function<wxRect()> rect;                 // on the screen
  std::function<void(const wxPoint&)> move;     // top left corner to here
  std::function<void(const wxSize&)> resize;    // the user asks for this size
  std::function<void()> close;                  // the X
  std::function<void()> changed;                // moving or resizing has ended
  std::function<void()> menu;                   // optional: a menu button
};

// The header bar: drag it to move the window, tap the X at its right end to
// close it.
class TitleRow : public wxPanel {
public:
  TitleRow(wxWindow* parent, const wxString& caption, const Frame& frame);
  void SetCaption(const wxString& caption) { m_text->SetLabel(caption); }
  void SetColours();

private:
  void DragTo(wxPoint pos);

  Frame m_frame;
  wxStaticText* m_text;
  wxButton* m_button;
  wxButton* m_menu;
  wxPoint m_start;
};

// The corner to drag for resizing
wxWindow* NewResizeGrip(wxWindow* parent, const Frame& frame);

// Keeps the window from taking drags that are meant for the header bar
void IgnorePan(wxWindow* window);

// Call at the end of DeInit(), after the windows were deleted. Android's
// wxWidgets deletes the Qt part of a window only later, when OpenCPN has
// unloaded the plugin already. What the plugin has added to it to follow a
// finger must be gone by then, or OpenCPN crashes.
void ReleaseTouch();

// Puts a header bar above the dialog's contents and a resize corner below
// them. changed: the user has finished moving or resizing the dialog.
TitleRow* AddTitleRow(wxDialog* dialog,
                      std::function<void()> changed = std::function<void()>());

// Point size of OpenCPN's dialog font.
int DialogFontSize();

// Gives the window and its controls OpenCPN's dialog font at this size, but
// not the header bar, which stays easy to tap.
void SetTextSize(wxWindow* window, int points);

// A page that scrolls when its contents do not fit: with the bars, or by
// dragging the contents. With bars of its own, as those of Android's wxWidgets
// do not react to a finger and stay visible when they are not needed.
class ScrolledPage : public wxPanel {
public:
  ScrolledPage(wxWindow* parent);
  // Put the controls and their sizer here
  wxPanel* Contents() const { return m_contents; }
  // Call when the contents have changed their size
  void FitContents();
  void ScrollTo(wxPoint offset);
  wxPoint GetOffset() const { return m_offset; }
  wxSize GetViewSize() const { return m_view->GetSize(); }
  // Lets this window, a part of the contents, be dragged to scroll. tapped: a
  // finger touched it at this point of the window, and did not drag. Not for
  // windows that handle the mouse themselves.
  void DragToScroll(wxWindow* window,
                    std::function<void(const wxPoint&)> tapped =
                        std::function<void(const wxPoint&)>());

  class Bar;

private:
  wxPanel* m_view;  // shows a part of the contents
  wxPanel* m_contents;
  Bar* m_vertical;
  Bar* m_horizontal;
  wxPoint m_offset;
  wxPoint m_start;
  bool m_busy;
};

// Holds a grid and shows scroll bars beside it that are wide enough for a
// finger. The labels of the rows and columns stay in place. Make the grid with
// this as its parent, and call SetGrid when its labels are set.
class ScrolledGrid : public wxPanel {
public:
  explicit ScrolledGrid(wxWindow* parent);
  // Also gives the grid OpenCPN's dialog font, and rows that are easy to tap
  void SetGrid(wxGrid* grid);

private:
  wxSize CellsSize() const;    // of all rows and columns
  wxPoint GetOffset() const;   // how far they are scrolled
  void ScrollTo(int x, int y);
  void FitGrid();
  void CheckBars();

  wxGrid* m_grid;
  ScrolledPage::Bar* m_vertical;
  ScrolledPage::Bar* m_horizontal;
  wxSize m_cells;
  wxPoint m_offset;
  bool m_busy;
};

// Call at the end of a dialog's constructor: header bar, resize corner, text,
// controls and colours, as large as the contents need and the screen allows.
TitleRow* SetUpDialog(wxDialog* dialog, const std::vector<ScrolledPage*>& pages =
                                       std::vector<ScrolledPage*>());

// The face of OpenCPN's dialog font. A font without a face gets an empty name
// on Android, and then Qt takes one that can be very thin.
wxString FontFace();

// How much larger than on a desktop screen things must be drawn here
double ScreenScale();

// Size of a text in OpenCPN's dialog font. Measured with that font itself, as
// Android's wxWidgets can use the smaller system font for a window's own.
wxSize TextSize(const wxString& text);

// Height of a line in that font: the measure for the size of controls
int LineHeight();

// Least size for a control with this text in it, for a finger to hit.
wxSize TouchSize(const wxString& text);

// Width of the scroll bars of ScrolledPage and ScrolledGrid
int ScrollBarWidth();

// Calls the function when the window is tapped
void OnTap(wxWindow* window, std::function<void()> tapped);

// Paints the window now. A Refresh() has to wait on Android for as long as there
// are other events, such as those of a fast stream of NMEA sentences.
void RepaintNow(wxWindow* window);

// OpenCPN's dialog colours for its current scheme: day, dusk or night
struct Colours {
  wxColour back;   // of the dialog
  wxColour field;  // of boxes and buttons
  wxColour text;
  wxColour bar;    // header bar
  wxColour tab;    // tab that is not shown
};
Colours OpenCPNColours();

// For a dialog without colours of its own: OpenCPN's colours, and check
// boxes, radio buttons, scroll bars, number boxes and buttons that are scaled
// with the text. Call again when the colour scheme changes.
void StyleControls(wxDialog* dialog);

}  // namespace android_dialog

#endif  // OWN_TITLE_ROW

#endif  // ANDROID_DIALOG_H_
