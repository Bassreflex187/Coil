#pragma once
#include "../App.h"

// ------------------------------------------------------------------ Look & Feel
struct CoilLook : public LookAndFeel_V4
{
    CoilLook()
    {
        setColour (ResizableWindow::backgroundColourId, col::bg);
        setColour (Slider::thumbColourId, col::accent);
        setColour (Slider::rotarySliderFillColourId, col::accent);
        setColour (Slider::rotarySliderOutlineColourId, col::line.brighter (0.35f));
        setColour (Slider::trackColourId, col::accent);
        setColour (Slider::backgroundColourId, col::panel3);
        setColour (Slider::textBoxTextColourId, col::text);
        setColour (Slider::textBoxBackgroundColourId, col::panel2);
        setColour (Slider::textBoxOutlineColourId, col::line);
        setColour (TextButton::buttonColourId, col::panel3);
        setColour (TextButton::buttonOnColourId, col::accent);
        setColour (TextButton::textColourOffId, col::text);
        setColour (TextButton::textColourOnId, col::bg);
        setColour (ComboBox::backgroundColourId, col::panel2);
        setColour (ComboBox::textColourId, col::text);
        setColour (ComboBox::outlineColourId, col::line);
        setColour (ComboBox::arrowColourId, col::dim);
        setColour (PopupMenu::backgroundColourId, col::panel2);
        setColour (PopupMenu::textColourId, col::text);
        setColour (PopupMenu::highlightedBackgroundColourId, col::accent);
        setColour (PopupMenu::highlightedTextColourId, col::bg);
        setColour (Label::textColourId, col::text);
        setColour (ScrollBar::thumbColourId, col::line);
        setColour (ListBox::backgroundColourId, col::panel);
        setColour (ListBox::textColourId, col::text);
        setColour (TreeView::backgroundColourId, col::panel);
        setColour (TreeView::linesColourId, col::line);
        setColour (TextEditor::backgroundColourId, col::panel);
        setColour (TextEditor::textColourId, col::text);
        setColour (TextEditor::outlineColourId, col::line);
        setColour (TextEditor::focusedOutlineColourId, col::accent);
        setColour (AlertWindow::backgroundColourId, col::panel2);
        setColour (AlertWindow::textColourId, col::text);
        setColour (AlertWindow::outlineColourId, col::line);
        setColour (DocumentWindow::backgroundColourId, col::panel);
    }
};

// ------------------------------------------------------------------ Kleine Bausteine
class IconButton : public Button
{
public:
    enum Icon { Play, Stop, Plus, Minus };

    IconButton (const String& n, Icon i) : Button (n), icon (i) {}

    void paintButton (Graphics& g, bool over, bool down) override
    {
        auto b = getLocalBounds().toFloat().reduced (1.0f);
        const bool on = getToggleState();
        g.setColour (on ? col::accent : (down ? col::panel3.brighter (0.3f) : (over ? col::panel3.brighter (0.15f) : col::panel3)));
        g.fillRoundedRectangle (b, 4.0f);
        g.setColour (on ? col::bg : col::text);
        auto r = b.reduced (b.getWidth() * 0.28f, b.getHeight() * 0.28f);
        switch (icon)
        {
            case Play:
            {
                Path p;
                p.addTriangle (r.getX(), r.getY(), r.getX(), r.getBottom(), r.getRight(), r.getCentreY());
                g.fillPath (p);
                break;
            }
            case Stop:  g.fillRect (r); break;
            case Plus:
                g.fillRect (r.withSizeKeepingCentre (r.getWidth(), 2.0f));
                g.fillRect (r.withSizeKeepingCentre (2.0f, r.getHeight()));
                break;
            case Minus: g.fillRect (r.withSizeKeepingCentre (r.getWidth(), 2.0f)); break;
        }
    }

private:
    Icon icon;
};

// Zahlenfeld: Ziehen oder Mausrad aendert den Wert (z. B. Mixer-Routing im Channel Rack)
class MiniNumber : public Component
{
public:
    int value = 0, minV = 0, maxV = 16;
    std::function<void (int)> onChange;

    void paint (Graphics& g) override
    {
        g.setColour (col::panel3);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 3.0f);
        g.setColour (value == 0 ? col::dim : col::accent);
        g.setFont (Font (FontOptions (12.0f, Font::bold)));
        g.drawText (value == 0 ? String ("M") : String (value), getLocalBounds(), Justification::centred);
    }

    void setValueQuiet (int v) { v = jlimit (minV, maxV, v); if (v != value) { value = v; repaint(); } }
    void mouseDown (const MouseEvent&) override { startValue = value; }
    void mouseDrag (const MouseEvent& e) override { set (startValue - e.getDistanceFromDragStartY() / 6); }
    void mouseWheelMove (const MouseEvent&, const MouseWheelDetails& w) override { set (value + (w.deltaY > 0 ? 1 : -1)); }

private:
    void set (int v)
    {
        v = jlimit (minV, maxV, v);
        if (v == value) return;
        value = v;
        repaint();
        if (onChange) onChange (v);
    }
    int startValue = 0;
};

// Popup-Menue mit Lambdas statt Item-IDs
struct ActionMenu
{
    PopupMenu menu;
    std::vector<std::function<void()>> acts;

    void add (PopupMenu& m, const String& text, std::function<void()> f, bool enabled = true, bool ticked = false)
    {
        acts.push_back (std::move (f));
        m.addItem ((int) acts.size(), text, enabled, ticked);
    }
    void add (const String& text, std::function<void()> f, bool enabled = true, bool ticked = false)
    {
        add (menu, text, std::move (f), enabled, ticked);
    }
    void show (Component* target = nullptr)
    {
        auto a = std::make_shared<std::vector<std::function<void()>>> (std::move (acts));
        PopupMenu::Options o;
        if (target != nullptr) o = o.withTargetComponent (target);
        menu.showMenuAsync (o, [a] (int r)
        {
            if (r > 0 && r <= (int) a->size()) (*a)[(size_t) r - 1]();
        });
    }
};

inline void askText (const String& title, const String& message, const String& initial, std::function<void (String)> cb)
{
    auto* aw = new AlertWindow (title, message, MessageBoxIconType::NoIcon);
    aw->addTextEditor ("t", initial);
    aw->addButton ("OK", 1, KeyPress (KeyPress::returnKey));
    aw->addButton ("Abbrechen", 0, KeyPress (KeyPress::escapeKey));
    aw->enterModalState (true, ModalCallbackFunction::create ([aw, cb] (int r)
    {
        if (r == 1 && cb) cb (aw->getTextEditorContents ("t"));
    }), true);
}

class Splitter : public Component
{
public:
    explicit Splitter (bool isVertical) : vertical (isVertical)
    {
        setMouseCursor (vertical ? MouseCursor::LeftRightResizeCursor : MouseCursor::UpDownResizeCursor);
    }
    std::function<void (int)> onDrag;

    void paint (Graphics& g) override { g.fillAll (isMouseOverOrDragging() ? col::accent.withAlpha (0.5f) : col::bg); }
    void mouseEnter (const MouseEvent&) override { repaint(); }
    void mouseExit (const MouseEvent&) override { repaint(); }
    void mouseDown (const MouseEvent& e) override { last = vertical ? e.getScreenX() : e.getScreenY(); }
    void mouseDrag (const MouseEvent& e) override
    {
        const int cur = vertical ? e.getScreenX() : e.getScreenY();
        if (onDrag) onDrag (cur - last);
        last = cur;
    }

private:
    bool vertical;
    int last = 0;
};

// Viewport, der Scrollen meldet (Piano Roll / Playlist halten Lineal und Tasten synchron)
class SyncViewport : public Viewport
{
public:
    std::function<void (int, int)> onScroll;
    void visibleAreaChanged (const Rectangle<int>& a) override
    {
        Viewport::visibleAreaChanged (a);
        if (onScroll) onScroll (a.getX(), a.getY());
    }
};

// ------------------------------------------------------------------ Plugin-Auswahlmenues
namespace menus
{
    inline String nameOf (const String& builtInId)
    {
        for (auto& b : builtin::all()) if (builtInId == b.id) return b.name;
        return builtInId;
    }

    // Eingebaute + installierte VST3-Plugins (nach Hersteller gruppiert)
    inline void addChoices (ActionMenu& am, PopupMenu& m, PluginHost& host, bool instruments,
                            std::function<void (const String&)> onBuiltIn,
                            std::function<void (const PluginDescription&)> onExt)
    {
        for (auto& b : builtin::all())
        {
            if (b.instrument != instruments) continue;
            const String id = b.id;
            am.add (m, b.name, [onBuiltIn, id] { onBuiltIn (id); });
        }

        std::map<String, PopupMenu> byMaker;
        int count = 0;
        for (auto& d : host.known.getTypes())
        {
            if (d.isInstrument != instruments) continue;
            am.add (byMaker[d.manufacturerName.isEmpty() ? String ("Unbekannt") : d.manufacturerName],
                    d.name, [onExt, d] { onExt (d); });
            ++count;
        }

        m.addSeparator();
        if (count == 0)
            m.addItem (-1, DE ("(keine VST3-Plugins – OPTIONEN > Plugin-Verwaltung)"), false, false);
        for (auto& kv : byMaker)
            m.addSubMenu (kv.first, kv.second);
    }
}
