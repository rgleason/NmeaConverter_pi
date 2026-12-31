// Dialogs on Android: see android_dialog.h

#include "android_dialog.h"

#ifdef OWN_TITLE_ROW

#include <cmath>
#include <set>

#include <wx/notebook.h>
#include <wx/pickerbase.h>
#include <wx/spinctrl.h>
#include <wx/tokenzr.h>

#include "ocpn_plugin.h"

#ifdef __OCPN__ANDROID__
// Not QMouseEvent or QTouchEvent: the Qt of the Android builds lacks headers
// that those need.
#include <QtCore/QEvent>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtWidgets/QWidget>
#endif

namespace android_dialog {

namespace {

#ifdef __OCPN__ANDROID__
void SetStyle(wxWindow* window, const wxString& css) {
  QWidget* widget = static_cast<QWidget*>(window->GetHandle());
  if (!widget) return;
  widget->setAttribute(Qt::WA_StyledBackground, true);
  // Qt works out all styles again, even for the same sheet
  const QString sheet = QString::fromUtf8(css.utf8_str().data());
  if (widget->styleSheet() != sheet) widget->setStyleSheet(sheet);
}
#else
void SetStyle(wxWindow*, const wxString&) {}
#endif

// Follows one finger, or the mouse, on a window, in screen coordinates.
struct DragHandler {
  std::function<void(const wxPoint&)> start;    // here
  std::function<void(const wxPoint&)> drag;  // how far since the start
  std::function<void()> end;
};

class FingerDrag;

// All that exist now, for ReleaseTouch()
std::set<FingerDrag*>& Drags() {
  static std::set<FingerDrag*> drags;
  return drags;
}

#ifdef __OCPN__ANDROID__
// Watches Qt's mouse events, which Qt also makes from touches. The wx mouse
// and gesture events are not reliable on Android: a label consumes the
// drags, and a pan is reported in coordinates that move with the window.
class FingerDrag : public QObject {
public:
  FingerDrag(wxWindow* window, const DragHandler& handler)
      : QObject(window->GetHandle()), m_handler(handler), m_active(false) {
    window->GetHandle()->installEventFilter(this);
    // Or a finger that moves a little starts a pan, and the rest is lost
    window->GetHandle()->ungrabGesture(Qt::PanGesture);
    Drags().insert(this);
  }
  ~FingerDrag() override { Drags().erase(this); }

protected:
  bool eventFilter(QObject*, QEvent* event) override {
    switch (event->type()) {
      case QEvent::MouseButtonPress:
        m_active = true;
        m_origin = ::wxGetMousePosition();
        m_handler.start(m_origin);
        return true;
      case QEvent::MouseMove:
        if (m_active) m_handler.drag(::wxGetMousePosition() - m_origin);
        return true;
      case QEvent::MouseButtonRelease:
        if (m_active) {
          m_active = false;
          m_handler.end();
        }
        return true;
      default:
        return false;
    }
  }

private:
  DragHandler m_handler;
  bool m_active;
  wxPoint m_origin;
};
#else
// The same with wx mouse events, for a test on a desktop
class FingerDrag : public wxEvtHandler {
public:
  FingerDrag(wxWindow* window, const DragHandler& handler)
      : m_window(window), m_handler(handler), m_active(false) {
    window->Bind(wxEVT_LEFT_DOWN, &FingerDrag::OnMouse, this);
    window->Bind(wxEVT_MOTION, &FingerDrag::OnMouse, this);
    window->Bind(wxEVT_LEFT_UP, &FingerDrag::OnMouse, this);
    window->Bind(wxEVT_MOUSE_CAPTURE_LOST,
                 [this](wxMouseCaptureLostEvent&) { m_active = false; });
    Drags().insert(this);
  }
  ~FingerDrag() override { Drags().erase(this); }

private:
  void OnMouse(wxMouseEvent& event) {
    const wxPoint pos = m_window->ClientToScreen(event.GetPosition());
    if (event.LeftDown()) {
      m_active = true;
      m_origin = pos;
      if (!m_window->HasCapture()) m_window->CaptureMouse();
      m_handler.start(pos);
    } else if (event.LeftUp()) {
      if (m_window->HasCapture()) m_window->ReleaseMouse();
      if (m_active) m_handler.end();
      m_active = false;
    } else if (m_active) {
      m_handler.drag(pos - m_origin);
    }
  }

  wxWindow* m_window;
  DragHandler m_handler;
  bool m_active;
  wxPoint m_origin;
};
#endif

void Call(const std::function<void()>& function) {
  if (function) function();
}

// Drag it to resize the window, as with the corner of a desktop window
class ResizeGrip : public wxPanel {
public:
  ResizeGrip(wxWindow* parent, const Frame& frame)
      : wxPanel(parent, wxID_ANY), m_frame(frame) {
    // Low, but wide enough for a finger
    const int line = GetCharHeight();
    SetMinSize(wxSize(5 * line / 2, line));
    Bind(wxEVT_PAINT, &ResizeGrip::OnPaint, this);
    DragHandler handler;
    handler.start = [this](const wxPoint&) { m_start = m_frame.rect().GetSize(); };
    handler.drag = [this](const wxPoint& moved) { ResizeBy(moved); };
    handler.end = [this]() { Call(m_frame.changed); };
    new FingerDrag(this, handler);
  }

private:
  void ResizeBy(const wxPoint& moved) {
    const wxRect screen = UsableScreen();
    const wxRect now = m_frame.rect();
    // Not smaller than the header bar and a few lines, not past the screen
    wxSize size = m_start + wxSize(moved.x, moved.y);
    size.IncTo(wxSize(10 * GetCharWidth(), 4 * GetCharHeight()));
    size.DecTo(wxSize(screen.GetRight() + 1 - wxMax(screen.x, now.x),
                      screen.GetBottom() + 1 - wxMax(screen.y, now.y)));
    if (size != now.GetSize()) m_frame.resize(size);
  }

  // Three diagonal lines
  void OnPaint(wxPaintEvent&) {
    wxPaintDC dc(this);
    const wxSize size = GetClientSize();
    const int step = wxMax(3, size.y / 4);
    dc.SetPen(wxPen(OpenCPNColours().text, wxMax(1, step / 3)));
    for (int i = 1; i <= 3; i++)
      dc.DrawLine(size.x - i * step, size.y - 1, size.x - 1, size.y - i * step);
  }

  Frame m_frame;
  wxSize m_start;
};

wxString Css(const wxColour& colour) {
  return wxString::Format("#%02x%02x%02x", colour.Red(), colour.Green(),
                          colour.Blue());
}

int Luma(const wxColour& c) {
  return (299 * c.Red() + 587 * c.Green() + 114 * c.Blue()) / 1000;
}

wxColour Mix(const wxColour& a, const wxColour& b, double part) {
  return wxColour((unsigned char)wxRound(a.Red() + (b.Red() - a.Red()) * part),
                  (unsigned char)wxRound(a.Green() + (b.Green() - a.Green()) * part),
                  (unsigned char)wxRound(a.Blue() + (b.Blue() - a.Blue()) * part));
}

// How well one colour can be read on the other: 1 (not) to 21, as in the web
// accessibility guidelines, which ask for 4.5
double Contrast(const wxColour& a, const wxColour& b) {
  auto light = [](const wxColour& c) {
    auto part = [](int value) { return std::pow(value / 255.0, 2.2); };
    return 0.05 + 0.2126 * part(c.Red()) + 0.7152 * part(c.Green()) +
           0.0722 * part(c.Blue());
  };
  const double first = light(a), second = light(b);
  return wxMax(first, second) / wxMin(first, second);
}

// The text colour if it can be read on this colour, else black, or a grey
// that is just light enough, so that it does not glare at night
wxColour Readable(const wxColour& text, const wxColour& back) {
  const double enough = 4.6;
  if (Contrast(text, back) >= enough && Luma(text) <= 200) return text;
  if (Contrast(*wxBLACK, back) >= enough) return *wxBLACK;
  for (int grey = 120; grey < 255; grey += 5) {
    const wxColour ink(grey, grey, grey);
    if (Luma(back) < grey && Contrast(ink, back) >= enough) return ink;
  }
  return Contrast(*wxWHITE, back) > Contrast(*wxBLACK, back) ? *wxWHITE
                                                             : *wxBLACK;
}

wxColour Named(const wxString& name, const wxColour& otherwise) {
  wxColour colour;
  return GetGlobalColor(name, &colour) && colour.IsOk() ? colour : otherwise;
}

void ForgetBestSizes(wxWindow* window) {
  window->InvalidateBestSize();
  for (wxWindow* child : window->GetChildren()) ForgetBestSizes(child);
}

bool IsFrame(wxWindow* window) {
  return dynamic_cast<TitleRow*>(window) || dynamic_cast<ResizeGrip*>(window);
}

}  // namespace

Colours OpenCPNColours() {
  Colours c;
  c.back = Named("DILG1", wxColour(212, 208, 200));
  c.field = Named("DILG2", *wxWHITE);
  // By day white as on a desktop, and black text: OpenCPN's greys are hard to
  // read on a phone in the sun
  if (Luma(c.back) >= 160) {
    c.back = c.field;
    c.text = *wxBLACK;
    c.bar = Mix(c.back, c.text, 0.15);
    c.tab = Mix(c.back, c.text, 0.12);
  } else {
    // At dusk and night everything else is darker than the background, so
    // that the same light text can be read on all of it
    c.text = Readable(Named("DILG3", *wxBLACK), c.back);
    c.field = Mix(c.back, *wxBLACK, 0.45);
    c.bar = c.tab = Mix(c.back, *wxBLACK, 0.3);
  }
  return c;
}

wxRect UsableScreen() {
  wxRect area = ::wxGetClientDisplayRect();
#ifdef __OCPN__ANDROID__
  // Android keeps OpenCPN's window clear of the system bars. While OpenCPN
  // starts its window may not have its size yet.
  wxWindow* canvas = GetOCPNCanvasWindow();
  wxWindow* frame = canvas ? wxGetTopLevelParent(canvas) : NULL;
  if (frame) {
    const wxRect inside(frame->ClientToScreen(wxPoint(0, 0)),
                        frame->GetClientSize());
    if (inside.width > area.width / 2 && inside.height > area.height / 2)
      area.Intersect(inside);
  }
#endif
  return area;
}

void PlaceOnScreen(wxWindow* window, wxRect rect) {
  const wxRect screen = UsableScreen();
  rect.width = wxMin(rect.width, screen.width);
  rect.height = wxMin(rect.height, screen.height);
  rect.x = wxMax(screen.x, wxMin(rect.x, screen.GetRight() + 1 - rect.width));
  rect.y = wxMax(screen.y, wxMin(rect.y, screen.GetBottom() + 1 - rect.height));
  if (rect == window->GetRect()) return;
  window->SetSize(rect);
  window->Layout();
}

wxWindow* NewResizeGrip(wxWindow* parent, const Frame& frame) {
  return new ResizeGrip(parent, frame);
}

void ReleaseTouch() {
  while (!Drags().empty()) delete *Drags().begin();
}

TitleRow::TitleRow(wxWindow* parent, const wxString& caption,
                   const Frame& frame)
    : wxPanel(parent, wxID_ANY), m_frame(frame), m_menu(NULL) {
  wxFont font = GetFont();
  // Android's wxWidgets returns the system font here, whatever was set
  font.SetPointSize(DialogFontSize());
  SetFont(font);
  font.SetWeight(wxFONTWEIGHT_BOLD);
  const int height = 8 * GetCharHeight() / 5;
  m_text = new wxStaticText(this, wxID_ANY, caption,
                            wxDefaultPosition, wxDefaultSize,
                            wxST_NO_AUTORESIZE);
  m_text->SetFont(font);
  // A long caption must not make the dialog wider
  m_text->SetMinSize(wxSize(4 * GetCharWidth(), GetCharHeight() * 5 / 4));
  m_button = new wxButton(this, wxID_ANY, "X", wxDefaultPosition,
                          wxSize(height, height));
  m_button->SetFont(font);
  m_button->SetMinSize(wxSize(height, height));

  wxBoxSizer* sizer = new wxBoxSizer(wxHORIZONTAL);
  sizer->Add(m_text, 1, wxALIGN_CENTER_VERTICAL | wxLEFT, GetCharWidth());
  if (m_frame.menu) {
    m_menu = new wxButton(this, wxID_ANY, wxString::FromUTF8("\xE2\x89\xA1"),
                          wxDefaultPosition, wxSize(height, height));
    m_menu->SetFont(font);
    m_menu->SetMinSize(wxSize(height, height));
    OnTap(m_menu, [this]() { CallAfter([this]() { Call(m_frame.menu); }); });
    sizer->Add(m_menu, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT,
               GetCharWidth() / 2);
  }
  sizer->Add(m_button, 0, wxALIGN_CENTER_VERTICAL);
  SetSizer(sizer);

  // Later, not inside the button's own event: it may destroy the button
  OnTap(m_button, [this]() { CallAfter([this]() { Call(m_frame.close); }); });
  SetColours();

  DragHandler handler;
  handler.start = [this](const wxPoint&) { m_start = m_frame.rect().GetPosition(); };
  handler.drag = [this](const wxPoint& moved) { DragTo(m_start + moved); };
  handler.end = [this]() { Call(m_frame.changed); };
  // The caption and the space around it both move the dialog
  new FingerDrag(m_text, handler);
  new FingerDrag(this, handler);
}

void TitleRow::SetColours() {
  const Colours c = OpenCPNColours();
  const wxColour bar = c.bar, text = c.text;
  SetBackgroundColour(bar);
  m_text->SetForegroundColour(text);
  SetStyle(this, "background-color: " + Css(bar) + ";");
  SetStyle(m_text, "background: transparent; color: " + Css(text) + ";");
  const wxString button =
           "QPushButton { background-color: " + Css(bar) + "; color: " +
               Css(text) +
               "; border: 1px solid #808080; border-radius: 4px; padding: 0px;"
               " min-height: 0px; } "
               "QPushButton:pressed { background-color: " +
               Css(Mix(bar, text, 0.25)) + "; }";
  SetStyle(m_button, button);
  if (m_menu) SetStyle(m_menu, button);
  Refresh();
}

void TitleRow::DragTo(wxPoint pos) {
  const wxRect screen = UsableScreen();
  const wxRect rect = m_frame.rect();
  // A window wider than the screen can be pulled left to reach the X. The
  // header bar itself always stays on the screen.
  const int spare = screen.width - rect.width;
  pos.x = wxMax(screen.x + wxMin(0, spare),
                wxMin(pos.x, screen.x + wxMax(0, spare)));
  pos.y =
      wxMax(screen.y, wxMin(pos.y, screen.GetBottom() + 1 - GetSize().y));
  if (pos != rect.GetPosition()) m_frame.move(pos);
}

void IgnorePan(wxWindow* window) {
#ifdef __OCPN__ANDROID__
  if (window->GetHandle()) window->GetHandle()->ungrabGesture(Qt::PanGesture);
#else
  wxUnusedVar(window);
#endif
}

TitleRow* AddTitleRow(wxDialog* dialog, std::function<void()> changed) {
  // The dialog's own pan gesture would take the drags on the header bar
  IgnorePan(dialog);
  wxFont font = dialog->GetFont();
  font.SetPointSize(DialogFontSize());
  dialog->SetFont(font);

  Frame frame;
  frame.rect = [dialog]() { return dialog->GetRect(); };
  frame.move = [dialog](const wxPoint& pos) { dialog->Move(pos); };
  wxBoxSizer* bottom = new wxBoxSizer(wxHORIZONTAL);
  frame.resize = [dialog, bottom](wxSize size) {
    // Never so narrow that a button is cut off
    size.IncTo(dialog->ClientToWindowSize(
        wxSize(bottom->CalcMin().x, 8 * LineHeight())));
    dialog->SetSize(size);
    dialog->Layout();
  };
  frame.close = [dialog]() {
    if (dialog->IsModal())
      dialog->EndModal(wxID_CANCEL);
    else
      dialog->Close();  // the dialog can save its data, or stay open
  };
  frame.changed = changed;

  TitleRow* row = new TitleRow(dialog, dialog->GetTitle(), frame);
  wxSizer* contents = dialog->GetSizer();
  dialog->SetSizer(NULL, false);
  wxBoxSizer* outer = new wxBoxSizer(wxVERTICAL);
  outer->Add(row, 0, wxEXPAND);
  outer->Add(contents, 1, wxEXPAND);

  // OK, Cancel and Apply share a low line with the resize corner
  bottom->AddStretchSpacer(1);
  const size_t count = contents->GetItemCount();
  wxSizerItem* last = count ? contents->GetItem(count - 1) : NULL;
  wxSizer* buttons =
      last ? wxDynamicCast(last->GetSizer(), wxStdDialogButtonSizer) : NULL;
  if (buttons) {
    // Without their own sizer, which can give them less room than they need
    for (int id : {wxID_OK, wxID_CANCEL, wxID_APPLY}) {
      wxWindow* button = dialog->FindWindow(id);
      if (!button || !buttons->Detach(button)) continue;
      bottom->Add(button, 0, wxALIGN_CENTER_VERTICAL | wxALL, 2);
    }
    contents->Remove((int)count - 1);
  }
  bottom->Add(NewResizeGrip(dialog, frame), 0, wxALIGN_BOTTOM);
  outer->Add(bottom, 0, wxEXPAND);
  dialog->SetSizer(outer);
  dialog->SetMinSize(wxDefaultSize);
  return row;
}

wxString FontFace() {
  const wxFont* font = GetOCPNScaledFont_PlugIn("Dialog", 0);
  const wxString face = font && font->IsOk() ? font->GetFaceName() : wxString();
#ifdef __OCPN__ANDROID__
  if (face.IsEmpty()) return "Roboto";
#endif
  return face;
}

int DialogFontSize() {
  const wxFont* font = GetOCPNScaledFont_PlugIn("Dialog", 0);
  return font && font->IsOk() ? wxMax(1, font->GetPointSize()) : 10;
}

void SetTextSize(wxWindow* window, int points) {
  if (IsFrame(window) || dynamic_cast<ScrolledGrid*>(window)) return;
  // Do not use the size of this font: Android's wxWidgets returns the system
  // font, whatever was set, and its point size can be -1.
  wxFont font = window->GetFont();
  const wxFont* base = GetOCPNScaledFont_PlugIn("Dialog", 0);
  if (base && base->IsOk()) font.SetFaceName(base->GetFaceName());
  font.SetPointSize(wxMax(1, points));
  window->SetFont(font);
  for (wxWindow* child : window->GetChildren())
    if (!child->IsTopLevel()) SetTextSize(child, points);
}

wxSize TextSize(const wxString& text) {
  const wxFont* font = GetOCPNScaledFont_PlugIn("Dialog", 0);
  wxWindow* canvas = GetOCPNCanvasWindow();
  int width = 8 * text.length(), height = 16;
  if (font && font->IsOk() && canvas)
    canvas->GetTextExtent(text, &width, &height, NULL, NULL, font);
  return wxSize(width, height);
}

int LineHeight() { return wxMax(8, TextSize("0").y); }

wxSize TouchSize(const wxString& text) {
  const int h = LineHeight();
  return wxSize(TextSize(text).x + 3 * h / 2, h * 8 / 5);
}

int ScrollBarWidth() { return LineHeight() * 6 / 5; }

void OnTap(wxWindow* window, std::function<void()> tapped) {
  // A touch that ends about where it began: a finger is not as steady as a
  // stylus
  auto moved = std::make_shared<bool>(false);
  auto last = std::make_shared<wxLongLong>(0);
  const int slop = 2 * LineHeight();
  DragHandler handler;
  handler.start = [moved](const wxPoint&) { *moved = false; };
  handler.drag = [moved, slop](const wxPoint& by) {
    if (abs(by.x) > slop || abs(by.y) > slop) *moved = true;
  };
  handler.end = [moved, last, tapped]() {
    // One touch can arrive twice, as a touch and as a mouse click
    const wxLongLong now = wxGetLocalTimeMillis();
    if (*moved || now - *last < 300) return;
    *last = now;
    tapped();
  };
  new FingerDrag(window, handler);
}

void RepaintNow(wxWindow* window) {
#ifdef __OCPN__ANDROID__
  if (window->GetHandle()) window->GetHandle()->repaint();
#else
  window->Refresh();
  window->Update();
#endif
}

namespace {

wxString ScrollBarCss(const wxColour& back, const wxColour& handle) {
  const int h = LineHeight(), width = ScrollBarWidth();
  wxString css;
  css << "QScrollBar:vertical { border: 0px; background: " << Css(back)
      << "; width: " << width << "px; margin: 0px; }"
      << "QScrollBar:horizontal { border: 0px; background: " << Css(back)
      << "; height: " << width << "px; margin: 0px; }"
      << "QScrollBar::handle:vertical { background: " << Css(handle)
      << "; min-height: " << 3 * h << "px; border-radius: " << h / 3 << "px; }"
      << "QScrollBar::handle:horizontal { background: " << Css(handle)
      << "; min-width: " << 3 * h << "px; border-radius: " << h / 3 << "px; }"
      << "QScrollBar::add-line, QScrollBar::sub-line { width: 0px;"
      << " height: 0px; border: 0px; }";
  return css;
}

}  // namespace

namespace {

// Qt does not always paint a plain panel in the colour of the style sheet. So
// that no grey panel stays behind the white labels and controls.
void PaintPanels(wxWindow* window) {
#ifdef __OCPN__ANDROID__
  for (wxWindow* child : window->GetChildren()) {
    if (child->IsTopLevel()) continue;
    QWidget* widget = static_cast<QWidget*>(child->GetHandle());
    if (widget && wxDynamicCast(child, wxPanel) &&
        child->GetBackgroundStyle() != wxBG_STYLE_CUSTOM)
      widget->setAttribute(Qt::WA_StyledBackground, true);
    PaintPanels(child);
  }
#else
  wxUnusedVar(window);
#endif
}

}  // namespace

void StyleControls(wxDialog* dialog) {
  // In proportion to the height of a line of text. No font sizes, so that
  // the controls keep the dialog font.
  const int h = LineHeight();
  const int box = 2 * (h * 7 / 10);  // check boxes and radio buttons
  const Colours c = OpenCPNColours();
  const wxString back = Css(c.back), field = Css(c.field), text = Css(c.text);
  const wxString grey = Css(Mix(c.back, c.text, 0.5));
  const wxString line = "border: 1px solid " + grey + ";";
  wxString css;
  css << "QWidget { background-color: " << back << "; color: " << text << "; }"
      << "QLineEdit, QAbstractSpinBox, QTextEdit, QPlainTextEdit, QPushButton {"
      << " background-color: " << field << "; color: " << text << "; " << line
      << " selection-background-color: #0078d7;"
      << " selection-color: #ffffff; }"
      << "QPushButton { border-radius: " << h / 4 << "px; }"
      << "QPushButton:pressed { background-color: "
      << Css(Mix(c.field, c.text, 0.25)) << "; }"
      << "QComboBox, QAbstractItemView { background-color: " << field
      << "; color: " << text << "; " << line
      << " selection-background-color: #0078d7;"
      << " selection-color: #ffffff; }"
      << "QComboBox { min-height: " << h * 8 / 5 << "px; }"
      << "QComboBox::drop-down { width: " << h * 8 / 5 << "px; }"
      << "QAbstractItemView::item { min-height: " << h * 8 / 5 << "px; }"
      << "QTabBar::tab { background-color: " << Css(c.tab)
      << "; color: " << text << "; " << line << " padding: " << h / 4 << "px " << h / 2
      << "px; min-height: " << h << "px; }"
      << "QTabBar::tab:selected { background-color: " << back << "; }"
      // The arrows beside tabs that do not fit
      << "QTabBar::scroller { width: " << 2 * h << "px; }";
  css << ScrollBarCss(c.back, Mix(c.back, c.text, 0.4))
      << "QCheckBox, QRadioButton { spacing: " << h / 2 << "px; }"
      << "QCheckBox::indicator, QRadioButton::indicator { width: " << box
      << "px; height: " << box << "px; border: " << wxMax(1, h / 12)
      << "px solid " << text << "; background-color: " << field << "; }"
      << "QRadioButton::indicator { border-radius: "
      << box / 2 + wxMax(1, h / 12) << "px; }"
      // Checked: a filled box, or a dot in the circle
      << "QCheckBox::indicator:checked { background-color: #0078d7; }"
      << "QRadioButton::indicator:checked { background-color:"
      << " qradialgradient(cx:0.5, cy:0.5, radius:0.5, fx:0.5, fy:0.5,"
      << " stop:0 #0078d7, stop:0.55 #0078d7, stop:0.6 " << field
      << ", stop:1 " << field << "); }"
      << "QAbstractSpinBox { min-height: " << h * 8 / 5 << "px; }"
      << "QPushButton { padding: " << h / 8 << "px " << h / 2
      << "px; min-height: " << h << "px; }"
      // What cannot be used now
      << "QPushButton:disabled, QAbstractSpinBox:disabled, QComboBox:disabled,"
      << " QLineEdit:disabled, QCheckBox:disabled, QRadioButton:disabled"
      << " { color: " << grey << "; }"
      << "QCheckBox::indicator:disabled, QRadioButton::indicator:disabled"
      << " { border-color: " << grey << "; }";
  PaintPanels(dialog);
  SetStyle(dialog, css);
}

double ScreenScale() {
  // The dialog text of OpenCPN is right for the screen. On a desktop screen
  // it is 10 points, with lines of about 16 pixels.
  const wxFont* font = GetOCPNScaledFont_PlugIn("Dialog", 0);
  wxWindow* canvas = GetOCPNCanvasWindow();
  if (!font || !font->IsOk() || !canvas) return 1.0;
  int width, height;
  canvas->GetTextExtent("0", &width, &height, NULL, NULL, font);
  return wxMax(0.5, wxMin(10.0, height / 16.0));
}

// One scroll bar: a handle that can be dragged
class ScrolledPage::Bar : public wxPanel {
public:
  Bar(wxWindow* parent, bool vertical, std::function<int()> position,
      std::function<void(int)> scroll)
      : wxPanel(parent, wxID_ANY), m_vertical(vertical), m_position(position),
        m_all(1), m_shown(1), m_start(0) {
    SetBackgroundStyle(wxBG_STYLE_CUSTOM);
    Bind(wxEVT_ERASE_BACKGROUND, [](wxEraseEvent&) {});
    Bind(wxEVT_PAINT, &Bar::OnPaint, this);
    DragHandler handler;
    handler.start = [this](const wxPoint&) { m_start = m_position(); };
    handler.drag = [this, scroll](const wxPoint& by) {
      const int way = Length() - HandleLength();
      if (way > 0)
        scroll(m_start + (int)((double)(m_vertical ? by.y : by.x) *
                               (m_all - m_shown) / way));
    };
    handler.end = []() {};
    new FingerDrag(this, handler);
    Hide();
  }
  void SetRange(int all, int shown) {
    m_all = wxMax(1, all);
    m_shown = wxMax(1, shown);
    Refresh();
  }

private:
  int Length() const {
    return m_vertical ? GetClientSize().y : GetClientSize().x;
  }
  int HandleLength() const {
    const int length = Length();
    return wxMin(length, wxMax(2 * LineHeight(),
                               (int)((double)length * m_shown / m_all)));
  }
  void OnPaint(wxPaintEvent&) {
    wxPaintDC dc(this);
    const Colours c = OpenCPNColours();
    const wxSize size = GetClientSize();
    dc.SetPen(*wxTRANSPARENT_PEN);
    dc.SetBrush(wxBrush(Mix(c.back, c.text, 0.1)));
    dc.DrawRectangle(0, 0, size.x, size.y);
    if (m_all <= m_shown) return;
    const int length = HandleLength();
    const int at = (int)((double)(Length() - length) *
                         wxMin(m_position(), m_all - m_shown) /
                         (m_all - m_shown));
    const int thick = m_vertical ? size.x : size.y, edge = thick / 6;
    dc.SetBrush(wxBrush(Mix(c.back, c.text, 0.5)));
    if (m_vertical)
      dc.DrawRoundedRectangle(edge, at, thick - 2 * edge, length, thick / 4);
    else
      dc.DrawRoundedRectangle(at, edge, length, thick - 2 * edge, thick / 4);
  }

  bool m_vertical;
  std::function<int()> m_position;
  int m_all, m_shown, m_start;
};

ScrolledPage::ScrolledPage(wxWindow* parent)
    : wxPanel(parent, wxID_ANY), m_busy(false) {
  m_view = new wxPanel(this, wxID_ANY);
  m_contents = new wxPanel(m_view, wxID_ANY);
  m_vertical = new Bar(this, true, [this]() { return m_offset.y; },
                       [this](int y) { ScrollTo(wxPoint(m_offset.x, y)); });
  m_horizontal = new Bar(this, false, [this]() { return m_offset.x; },
                         [this](int x) { ScrollTo(wxPoint(x, m_offset.y)); });
  IgnorePan(this);
  IgnorePan(m_view);
  IgnorePan(m_contents);
  DragToScroll(m_contents);
  Bind(wxEVT_SIZE, [this](wxSizeEvent&) { FitContents(); });
}

void ScrolledPage::FitContents() {
  const wxSize room = GetClientSize();
  if (m_busy || !m_contents->GetSizer() || room.x <= 1 || room.y <= 1) return;
  m_busy = true;
  const wxSize need = m_contents->GetSizer()->CalcMin();
  const int bar = ScrollBarWidth();
  bool vertical = need.y > room.y;
  const bool horizontal = need.x > room.x - (vertical ? bar : 0);
  if (horizontal && need.y > room.y - bar) vertical = true;
  const wxSize shown(wxMax(1, room.x - (vertical ? bar : 0)),
                     wxMax(1, room.y - (horizontal ? bar : 0)));
  m_view->SetSize(0, 0, shown.x, shown.y);
  const wxSize all(wxMax(need.x, shown.x), wxMax(need.y, shown.y));
  m_contents->SetSize(all);
  m_contents->Layout();
  // Only the bars that are needed: Android shows a window whose size is set
  if (vertical) {
    m_vertical->SetSize(shown.x, 0, bar, shown.y);
    m_vertical->SetRange(all.y, shown.y);
  }
  if (horizontal) {
    m_horizontal->SetSize(0, shown.y, shown.x, bar);
    m_horizontal->SetRange(all.x, shown.x);
  }
  m_vertical->Show(vertical);
  m_horizontal->Show(horizontal);
  ScrollTo(m_offset);
  m_busy = false;
}

void ScrolledPage::ScrollTo(wxPoint offset) {
  const wxSize spare = m_contents->GetSize() - m_view->GetSize();
  offset.x = wxMax(0, wxMin(offset.x, spare.x));
  offset.y = wxMax(0, wxMin(offset.y, spare.y));
  m_offset = offset;
  const wxPoint place(-offset.x, -offset.y);
  if (m_contents->GetPosition() != place) {
    m_contents->Move(place);
    RepaintNow(m_view);
    if (m_vertical->IsShown()) RepaintNow(m_vertical);
    if (m_horizontal->IsShown()) RepaintNow(m_horizontal);
  }
}

void ScrolledPage::DragToScroll(wxWindow* window,
                                std::function<void(const wxPoint&)> tapped) {
  struct Touch {
    wxPoint at;
    bool moved;
    wxLongLong last;
  };
  auto touch = std::make_shared<Touch>();
  touch->last = 0;
  // Less than this is a tap by a finger that is not quite steady
  const int slop = tapped ? LineHeight() / 2 : 0;
  DragHandler handler;
  handler.start = [this, touch](const wxPoint& at) {
    m_start = m_offset;
    touch->at = at;
    touch->moved = false;
  };
  handler.drag = [this, touch, slop](const wxPoint& by) {
    if (abs(by.x) > slop || abs(by.y) > slop) touch->moved = true;
    if (touch->moved) ScrollTo(m_start - by);
  };
  handler.end = [window, touch, tapped]() {
    if (!tapped || touch->moved) return;
    // One touch can arrive twice, as a touch and as a mouse click
    const wxLongLong now = wxGetLocalTimeMillis();
    if (now - touch->last < 200) return;
    touch->last = now;
    tapped(window->ScreenToClient(touch->at));
  };
  new FingerDrag(window, handler);
}

ScrolledGrid::ScrolledGrid(wxWindow* parent)
    : wxPanel(parent, wxID_ANY), m_grid(NULL), m_busy(false) {
  m_vertical = new ScrolledPage::Bar(
      this, true, [this]() { return GetOffset().y; },
      [this](int y) { ScrollTo(-1, wxMax(0, y)); });
  m_horizontal = new ScrolledPage::Bar(
      this, false, [this]() { return GetOffset().x; },
      [this](int x) { ScrollTo(wxMax(0, x), -1); });
  IgnorePan(this);
  SetMinSize(wxSize(8 * LineHeight(), 5 * LineHeight()));
  Bind(wxEVT_SIZE, [this](wxSizeEvent&) { FitGrid(); });
}

void ScrolledGrid::SetGrid(wxGrid* grid) {
  m_grid = grid;
  // Android's wxWidgets would take the small system font
  wxFont font(DialogFontSize(), wxFONTFAMILY_SWISS, wxFONTSTYLE_NORMAL,
              wxFONTWEIGHT_NORMAL, false, FontFace());
  grid->SetDefaultCellFont(font);
  font.SetWeight(wxFONTWEIGHT_BOLD);
  grid->SetLabelFont(font);
  grid->SetDefaultRowSize(LineHeight() * 8 / 5, true);
#ifdef __OCPN__ANDROID__
  // Invisible, but not switched off: Qt needs their range to scroll the grid
  // when a finger moves over the cells
  SetStyle(grid,
           "QScrollBar:vertical { width: 0px; border: 0px; margin: 0px; }"
           "QScrollBar:horizontal { height: 0px; border: 0px; margin: 0px; }");
#else
  grid->ShowScrollbars(wxSHOW_SB_NEVER, wxSHOW_SB_NEVER);
#endif
  // The grid scrolls and changes its size in many ways, and all of them paint
  // it. Not wxPaintDC here: the grid has its own handler.
  grid->GetGridWindow()->Bind(wxEVT_PAINT, [this](wxPaintEvent& event) {
    event.Skip();
    if (CellsSize() != m_cells || GetOffset() != m_offset)
      CallAfter([this]() { CheckBars(); });
  });
  // Android can delay the painting for a long time
  Bind(wxEVT_IDLE, [this](wxIdleEvent& event) {
    event.Skip();
    CheckBars();
  });
  FitGrid();
}

wxSize ScrolledGrid::CellsSize() const {
  wxSize size(0, 0);
  for (int col = 0; col < m_grid->GetNumberCols(); col++)
    size.x += m_grid->GetColSize(col);
  for (int row = 0; row < m_grid->GetNumberRows(); row++)
    size.y += m_grid->GetRowSize(row);
  return size;
}

wxPoint ScrolledGrid::GetOffset() const {
  if (!m_grid) return wxPoint(0, 0);
  int x, y, stepX, stepY;
  m_grid->GetViewStart(&x, &y);
  m_grid->GetScrollPixelsPerUnit(&stepX, &stepY);
  return wxPoint(x * stepX, y * stepY);
}

// In pixels; -1: stay
void ScrolledGrid::ScrollTo(int x, int y) {
  int stepX, stepY;
  m_grid->GetScrollPixelsPerUnit(&stepX, &stepY);
  if (stepX < 1 || stepY < 1) return;
  if (m_grid->IsCellEditControlEnabled()) m_grid->DisableCellEditControl();
  const wxSize spare = m_cells - m_grid->GetGridWindow()->GetClientSize();
  x = wxMin(x, wxMax(0, spare.x));
  y = wxMin(y, wxMax(0, spare.y));
  // Rounded up, so that the end can be reached
  m_grid->Scroll(x < 0 ? -1 : (x + stepX - 1) / stepX,
                 y < 0 ? -1 : (y + stepY - 1) / stepY);
  if (GetOffset() == m_offset) return;
  m_offset = GetOffset();
  RepaintNow(m_grid->GetGridWindow());
  RepaintNow(m_grid->GetGridColLabelWindow());
  RepaintNow(m_grid->GetGridRowLabelWindow());
  if (m_vertical->IsShown()) RepaintNow(m_vertical);
  if (m_horizontal->IsShown()) RepaintNow(m_horizontal);
}

void ScrolledGrid::CheckBars() {
  if (CellsSize() != m_cells) {
    FitGrid();
  } else if (GetOffset() != m_offset) {
    m_offset = GetOffset();
    m_vertical->Refresh();
    m_horizontal->Refresh();
  }
}

void ScrolledGrid::FitGrid() {
  const wxSize room = GetClientSize();
  if (!m_grid || m_busy || room.x <= 1 || room.y <= 1) return;
  m_busy = true;
  m_cells = CellsSize();
  const wxSize labels(m_grid->GetRowLabelSize(), m_grid->GetColLabelSize());
  const wxSize need = m_cells + labels;
  const int bar = ScrollBarWidth();
  bool vertical = need.y > room.y;
  const bool horizontal = need.x > room.x - (vertical ? bar : 0);
  if (horizontal && need.y > room.y - bar) vertical = true;
  const wxSize shown(wxMax(1, room.x - (vertical ? bar : 0)),
                     wxMax(1, room.y - (horizontal ? bar : 0)));
  m_grid->SetSize(0, 0, shown.x, shown.y);
  // Only the bars that are needed: Android shows a window whose size is set
  if (vertical) {
    m_vertical->SetSize(shown.x, 0, bar, shown.y);
    m_vertical->SetRange(m_cells.y, shown.y - labels.y);
  }
  if (horizontal) {
    m_horizontal->SetSize(0, shown.y, shown.x, bar);
    m_horizontal->SetRange(m_cells.x, shown.x - labels.x);
  }
  m_vertical->Show(vertical);
  m_horizontal->Show(horizontal);
  // What was scrolled away may fit now
  if (!vertical || !horizontal)
    m_grid->Scroll(horizontal ? -1 : 0, vertical ? -1 : 0);
  m_offset = GetOffset();
  m_busy = false;
}

namespace {

// Large enough for a finger and for the text
void SetTouchSizes(wxWindow* window) {
  const int h = LineHeight();
  for (wxWindow* child : window->GetChildren()) {
    if (IsFrame(child) || child->IsTopLevel()) continue;
    if (dynamic_cast<ScrolledGrid*>(child)) continue;
    wxSize size = wxDefaultSize;
    if (wxDynamicCast(child, wxBitmapButton)) {
      size = child->GetBestSize();
      size.IncTo(wxSize(2 * h, 2 * h));
    } else if (wxDynamicCast(child, wxButton)) {
      size = TouchSize(child->GetLabel());
    } else if (wxSpinCtrl* spin = wxDynamicCast(child, wxSpinCtrl)) {
      // As narrow as the largest number and the arrows allow
      size = TouchSize(wxString::Format("%d", spin->GetMax())) +
             wxSize(2 * h, 0);
    } else if (wxSpinCtrlDouble* real =
                   wxDynamicCast(child, wxSpinCtrlDouble)) {
      size = TouchSize(wxString::Format("%.*f", (int)real->GetDigits(),
                                        real->GetMax())) +
             wxSize(2 * h, 0);
    } else if (wxDynamicCast(child, wxTextCtrl)) {
      size = TouchSize("000000000000");
      if (child->HasFlag(wxTE_MULTILINE)) size.y = 5 * h;
    } else if (dynamic_cast<wxPickerBase*>(child)) {
      // The button inside it shows the font: its name can be long
      SetTouchSizes(child);
      for (wxWindow* part : child->GetChildren())
        size.IncTo(part->GetMinSize());
    } else if (wxChoice* choice = wxDynamicCast(child, wxChoice)) {
      // Every choice in full, and the arrow
      for (unsigned int i = 0; i < choice->GetCount(); i++)
        size.IncTo(TouchSize(choice->GetString(i)));
      size.x += 2 * h;
    } else if (wxDynamicCast(child, wxCheckBox) ||
               wxDynamicCast(child, wxRadioButton)) {
      // The box or circle is 1.4 lines wide, see StyleControls
      size = TouchSize(child->GetLabel()) + wxSize(2 * h, 0);
    } else if (wxDynamicCast(child, wxStaticText)) {
      size = wxSize(0, 0);
      wxStringTokenizer lines(child->GetLabel(), "\n");
      while (lines.HasMoreTokens()) {
        const wxSize line = TextSize(lines.GetNextToken());
        size = wxSize(wxMax(size.x, line.x + h / 2), size.y + line.y);
      }
    } else {
      SetTouchSizes(child);
    }
    if (size == wxDefaultSize) continue;
    // Not less than the control itself asks for: it knows its real font
    if (!wxDynamicCast(child, wxTextCtrl) &&
        !wxDynamicCast(child, wxSpinCtrl) &&
        !wxDynamicCast(child, wxSpinCtrlDouble)) {
      child->SetMinSize(wxDefaultSize);
      child->InvalidateBestSize();
      size.IncTo(child->GetBestSize());
      if (wxDynamicCast(child, wxButton)) size.x += h / 2;
    }
    child->SetMinSize(size);
  }
}

// Labels can be dragged to scroll the page, as well as the space around them
void DragLabels(ScrolledPage* page, wxWindow* window) {
  for (wxWindow* child : window->GetChildren()) {
    if (dynamic_cast<ScrolledPage*>(child)) continue;  // has its own
    if (wxDynamicCast(child, wxStaticText) || wxDynamicCast(child, wxStaticBox) ||
        wxDynamicCast(child, wxPanel))
      page->DragToScroll(child);
    DragLabels(page, child);
  }
}

}  // namespace

TitleRow* SetUpDialog(wxDialog* dialog, const std::vector<ScrolledPage*>& pages) {
  TitleRow* row = AddTitleRow(dialog);
  SetTextSize(dialog, DialogFontSize());
  StyleControls(dialog);
  SetTouchSizes(dialog);

  // The size at which nothing needs to scroll, or what the screen has room for
  for (ScrolledPage* page : pages) {
    ForgetBestSizes(page);
    page->SetMinSize(page->Contents()->GetSizer()->CalcMin());
    DragLabels(page, page->Contents());
  }
  ForgetBestSizes(dialog);
  wxSize size = dialog->ClientToWindowSize(dialog->GetSizer()->GetMinSize());
  // From here on the pages may be smaller than their contents
  for (ScrolledPage* page : pages) {
    page->SetMinSize(wxSize(1, 1));
    if (page->GetParent() != dialog) page->GetParent()->SetMinSize(wxSize(1, 1));
  }
  const wxRect screen = UsableScreen();
  const wxSize most(screen.width * 95 / 100, screen.height * 95 / 100);
  if (size.y > most.y) size.x += ScrollBarWidth();
  size.DecTo(most);
  PlaceOnScreen(dialog,
                wxRect(screen.x + (screen.width - size.x) / 2,
                       screen.y + (screen.height - size.y) / 2, size.x, size.y));
  dialog->Layout();
  for (ScrolledPage* page : pages) {
    page->FitContents();
    // A page behind another one has its size only when it is shown
    if (wxNotebook* book = wxDynamicCast(page->GetParent(), wxNotebook))
      book->Bind(wxEVT_NOTEBOOK_PAGE_CHANGED, [page](wxBookCtrlEvent& event) {
        page->CallAfter([page]() { page->FitContents(); });
        event.Skip();
      });
  }
  return row;
}

}  // namespace android_dialog

#endif  // OWN_TITLE_ROW
