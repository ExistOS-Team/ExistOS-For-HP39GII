#pragma once

struct EditorClosers;

namespace CalcNaturalEdit {
enum class Kind { Fraction, Power, Root, Square, Parens, Abs, Factorial };
// All offsets are byte boundaries in the original linear expression.
// Selection is a second boundary, or -1. Failed operations change nothing.
struct Insertion { int a, b, front, tail; };
bool insert(char* text, int capacity, int& cursor, Kind kind, int select=-1,
            Insertion* metadata=nullptr);
// direction < 0 is Up; direction > 0 is Down. -1 means no move.
int move(const char* text, int cursor, int direction);
// direction < 0 is Left; direction > 0 is Right. -1 uses ordinary movement.
// Pass the current byte length to avoid a strlen in the live editor.
int horizontal(const char* text, int cursor, int direction, int length=-1);
// Reading direction for recognized operators: body, call exterior and
// the primary side-field group. Unknown text uses ordinary navigation.
// Only newly inserted operators may use the first-pass writing shortcuts.
// Anchors follow local text edits; an untracked/deep owner is safely revisited.
struct EntryMarks {
    unsigned char id[4];
    void clear() { for (auto &v:id) v=0; }
    bool has(int at) const {
        for (auto v:id) if (v && v==at+1) return true;
        return false;
    }
    void leave(int at) {
        for (auto &v:id) if (v && v==at+1) v=0;
    }
    void add(int at) {
        if (has(at)) return;
        for (auto &v:id) if (!v) { v=static_cast<unsigned char>(at+1); return; }
    }
    void edit(int at,int removed,int added) {
        for (auto &v:id) if (v && v-1>=at)
            v=v-1<at+removed ? 0 : static_cast<unsigned char>(v-removed+added);
    }
};
bool operatorTemplate(const char *text,int length);
int operatorBoundary(const char* text,int length,int cursor,int direction,bool visual,
                     const EditorClosers *generated,EntryMarks *entry=nullptr);
// Narrow vertical search to the nearest visible structure. Field owns focus
// even without a target; Edge only takes focus if a visible lane exists.
// InnerEdge may be hidden by the view's depth cap; retry without it then.
enum class VerticalScope : unsigned char { None, Field, Edge, InnerEdge };
VerticalScope navigationScope(const char *text,int length,int cursor,int direction,
                     const EntryMarks &entry,int &lo,int &hi,int &initial,bool allowInnerEdge=true);
int firstRequired(const char* text,const EditorClosers *omit=nullptr);
int nextSlot(const char* text, int cursor);
// Beginning of one complete structure ending at the caret, or -1.
// A structure never includes another row or a neighboring binary operator.
int completeAtomStart(const char* text,int cursor,int length);
int backspaceBytes(const char* text, int cursor);
// An empty structure is removed in two contiguous spans; the middle
// content survives (and may receive a pair of ordinary parentheses).
struct Unwrap { int start, inner, innerEnd, after, fence; };
int backspaceTarget(const char *text,int cursor,int length);
// True only if the byte before cursor is invisible 2D template scaffolding
// (projected call name/delimiters, fraction wrappers, or grouped power parens).
bool protectedBackspace(const char* text,int cursor,int length);
bool unwrap(char* text,int& cursor,Unwrap *edit=nullptr);
}
