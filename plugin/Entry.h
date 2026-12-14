// Take keyboard focus only during a numeric edit. The parameter stays unchanged
// until the entire input has passed validation.
struct Entry final : TextEditor {
    std::function<bool(const KeyPress &)> special;
    bool keyPressed(const KeyPress &key) override {
        if (special && special(key))
            return true;
        return TextEditor::keyPressed(key);
    }
} input;
int editing = -1;
bool invalid = false;
void initEntry() {
    addChildComponent(input);
    input.setMultiLine(false);
    input.setSelectAllWhenFocused(true);
    input.setJustification(Justification::centred);
    input.setBorder({0, 1, 0, 1});
    input.setIndents(0, 0);
    input.setInputRestrictions(16);
    input.setColour(TextEditor::backgroundColourId, paper);
    input.setColour(TextEditor::textColourId, ink);
    input.setColour(TextEditor::outlineColourId, ink);
    input.setColour(TextEditor::focusedOutlineColourId, ink);
    input.setColour(TextEditor::highlightColourId, ink);
    input.setColour(TextEditor::highlightedTextColourId, paper);
    input.setColour(CaretComponent::caretColourId, ink);
    input.onFocusLost = [this] {
        if (editing >= 0 && !commit())
            cancelEntry();
    };
    input.special = [this](const KeyPress &key) {
        if (editing < 0)
            return false;
        int code = key.getKeyCode();
        if (code == KeyPress::escapeKey) {
            cancelEntry();
            return true;
        }
        if (code == KeyPress::returnKey) {
            commit();
            return true;
        }
        if (code == KeyPress::tabKey) {
            int next = (editing + (key.getModifiers().isShiftDown() ? 23 : 1)) % 24;
            if (commit())
                startEntry(next);
            return true;
        }
        return false;
    };
}
void cancelEntry() {
    editing = -1;
    invalid = false;
    input.setVisible(false);
    repaint();
}
void startEntry(int i) {
    if (i < 0 || i >= 24)
        return;
    page = i / 8;
    editing = i;
    invalid = false;
    float z = scale / 50.f;
    input.setBounds(roundToInt((13 + 60 * (i % 8)) * z), roundToInt(264 * z), roundToInt(54 * z),
                    roundToInt(18 * z));
    input.setFont(Font(FontOptions(Font::getDefaultMonospacedFontName(), 10.f * z, Font::bold)));
    auto text = displayValue(i, k.values()[i]);
    if (i != 21 && i != 22 && text != "OFF")
        text = text.dropLastCharacters(String(specs[i].unit).length());
    input.setText(text, false);
    input.setVisible(true);
    if (isShowing() && getPeer())
        input.grabKeyboardFocus();
    input.selectAll();
    repaint();
}
bool parseEntry(int i, String raw, float &value) {
    auto s = raw.trim().toUpperCase().replaceCharacter(',', '.');
    // Live octave names: middle C is C3 / MIDI 60.
    if (i == 3 && (s.startsWithChar('M') || String("ABCDEFG").containsChar(s[0]))) {
        int midi = -1;
        if (s.startsWithChar('M')) {
            auto num = s.substring(1);
            if (num.isEmpty() || num.length() > 3 || !num.containsOnly("0123456789"))
                return false;
            midi = num.getIntValue();
        } else {
            for (int n = 0; n < 128; n++)
                if (s == MidiMessage::getMidiNoteName(n, true, true, 3).toUpperCase() ||
                    s == MidiMessage::getMidiNoteName(n, false, true, 3).toUpperCase()) {
                    midi = n;
                    break;
                }
        }
        if (!isPositiveAndBelow(midi, 128))
            return false;
        value = (float)MidiMessage::getMidiNoteInHertz(midi);
        return value >= specs[i].min && value <= specs[i].max;
    }
    if (i == 21) {
        if (s.endsWithChar('X'))
            s = s.dropLastCharacters(1);
        if (s != "1" && s != "2" && s != "4")
            return false;
        value = s == "1" ? 0 : s == "2" ? 1 : 2;
        return true;
    }
    if (i == 22) {
        if (s != "0" && s != "1" && s != "ON" && s != "OFF")
            return false;
        value = (s == "1" || s == "ON") ? 1.f : 0.f;
        return true;
    }
    if (i == 11 && s == "OFF")
        s = "0";
    String suffix = specs[i].unit;
    if (suffix.isNotEmpty() && s.endsWith(suffix))
        s = s.dropLastCharacters(suffix.length()).trim();
    auto digits = s.substring(s.startsWithChar('-') || s.startsWithChar('+') ? 1 : 0);
    if (!digits.containsOnly("0123456789.") || !digits.containsAnyOf("0123456789") ||
        digits.indexOfChar('.') != digits.lastIndexOfChar('.'))
        return false;
    value = s.getFloatValue();
    return std::isfinite(value) && value >= specs[i].min && value <= specs[i].max;
}
bool commit() {
    if (editing < 0)
        return true;
    int i = editing;
    float value = 0;
    if (!parseEntry(i, input.getText(), value)) {
        invalid = true;
        input.selectAll();
        repaint();
        return false;
    }
    auto *p = k.state.getParameter(specs[i].id);
    p->beginChangeGesture();
    setActual(i, value);
    p->endChangeGesture();
    cancelEntry();
    timerCallback();
    return true;
}
void drawEntryHelp(Graphics &g) {
    auto i = editing;
    String hint = i == 21   ? "1X / 2X / 4X"
                  : i == 22 ? "OFF / ON"
                            : displayValue(i, specs[i].min) + " .. " + displayValue(i, specs[i].max);
    if (i == 3)
        hint = "20-160 HZ / A0 / M33";
    box(g, 10, 316, 480, 19,
        (invalid ? "INVALID   " : "") + String(specs[i].id).toUpperCase() + "   " + hint +
            "     ENTER APPLY   ESC CANCEL   TAB NEXT",
        invalid);
}
