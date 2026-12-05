// Internal: UI state and the helpers shared by the ui_*.cpp files. Not part of the public API.
#pragma once

#include "drizzy/ui.h"

#include "obfuscate.h"

#include <cstdarg>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace drizzy {
namespace ui_detail {

using ID = uint32_t;

ID HashData(const void* data, size_t size, ID seed);
// HashData of one 32-bit value (the same ID), inline: the IDs of a widget's parts and of its animation values are its
// own ID mixed with a constant, several per widget per frame.
DZ_FORCEINLINE ID HashU32(uint32_t value, ID seed) {
    uint64_t h = ((uint64_t(seed) << 32) | seed) ^ (uint64_t(sizeof(value)) * 0xC2B2AE3D27D4EB4Full);
    h = (h ^ uint64_t(value)) * 0x9E3779B97F4A7C15ull;
    h ^= h >> 29;
    h *= 0xBF58476D1CE4E5B9ull;
    h ^= h >> 32;
    const ID id = ID(h);
    return id ? id : 1u;
}
ID HashStr(std::string_view str, ID seed);  // "###" restarts the hash so the ID ignores what precedes it
std::string_view VisibleText(std::string_view label);  // label up to "##"

// HashStr and VisibleText of a widget label in one scan.
struct Label {
    ID id;
    std::string_view text;
};
Label ParseLabel(std::string_view label, ID seed);

// Widget state by ID (tree nodes open, animation values, ...): an open-addressing hash table. IDs are hashes already,
// so a lookup is a mask and, nearly always, one compare; animated looks do a few of these per widget per frame.
// Entries are never removed. Nothing is allocated until the first Set, and then only when the table grows.
class Storage {
public:
    bool Has(ID key) const { return Lookup(key) != nullptr; }
    int GetInt(ID key, int defaultValue = 0) const {
        const int* value = Lookup(key);
        return value ? *value : defaultValue;
    }
    void SetInt(ID key, int value);
    float GetFloat(ID key, float defaultValue = 0.0f) const {
        const int* bits = Lookup(key);
        if (!bits) return defaultValue;
        float value;
        std::memcpy(&value, bits, sizeof(value));
        return value;
    }
    void SetFloat(ID key, float value) {
        int bits;
        std::memcpy(&bits, &value, sizeof(bits));
        SetInt(key, bits);
    }
    // The value under `key` (an int, or a float's bits), or null; valid until the next Set.
    int* Find(ID key) { return const_cast<int*>(Lookup(key)); }

private:
    struct Pair {
        ID key;  // 0: an empty slot (the value of key 0 itself is kept apart, in m_zero)
        int value;
    };
    DZ_FORCEINLINE const int* Lookup(ID key) const {
        if (key == 0) return m_hasZero ? &m_zero : nullptr;
        if (m_slots.empty()) return nullptr;
        const size_t mask = m_slots.size() - 1;
        for (size_t i = key & mask;; i = (i + 1) & mask) {
            const Pair& slot = m_slots[i];
            if (slot.key == key) return &slot.value;
            if (slot.key == 0) return nullptr;
        }
    }
    void Grow();

    std::vector<Pair> m_slots;  // a power of two long, at most half full
    uint32_t m_count = 0;
    int m_zero = 0;
    bool m_hasZero = false;
};

enum ItemStatus : uint32_t {
    kItemHoveredRect = 1u << 0,  // the mouse is inside the item's rect (ignores overlap / active items)
    kItemEdited = 1u << 1,
    kItemVisible = 1u << 2,
};

// Window flags reserved for the library, above the public WindowFlags bits.
constexpr uint32_t kWindowChild = 1u << 24;
constexpr uint32_t kWindowPopup = 1u << 25;
constexpr uint32_t kWindowModal = 1u << 26;
constexpr uint32_t kWindowTooltip = 1u << 27;
constexpr uint32_t kWindowCombo = 1u << 28;

struct GroupData {
    Vec2 cursorPos;
    Vec2 cursorMaxPos;
    float indent;
    float currLineHeight;
    float currLineTextBaseOffset;
};

struct Window {
    ID id = 0;
    detail::SecureString name;  // caller's Begin() label, kept encrypted at rest; decode() to read
    uint32_t flags = 0;
    Window* parent = nullptr;  // child windows: the window they are embedded in
    Window* root = nullptr;    // the top-level window whose draw list this window uses
    DrawList drawList;         // used by root windows only
    DrawList* dl = nullptr;

    Vec2 pos, size, sizeFull;  // sizeFull: size when not collapsed
    Vec2 contentSize;          // measured at the end of the last Begin/End
    Vec2 padding;
    Vec2 scroll, scrollMax;
    float scrollTargetY = -1.0f;
    float scrollTargetCenterRatio = 0.0f;
    float titleBarHeight = 0.0f;
    float menuBarHeight = 0.0f;  // WindowFlags::MenuBar: a strip below the title bar for the menu bar
    float borderSize = 0.0f;
    float chromeTop = 0.0f;      // ChromeShape::Bevel frames: the frame and stripe above the title bar (0 otherwise)
    bool groupBox = false;       // a BeginGroupBox panel: its title (in the title bar's place) sits on the top border
    bool collapsed = false;
    bool active = false;     // Begin() was called this frame
    bool wasActive = false;  // Begin() was called last frame
    bool appearing = false;
    bool hidden = false;     // laid out but not drawn this frame (first frame of auto-sized windows)
    int hiddenFrames = 0;
    int autoFitFrames = 0;   // frames left during which the size follows the content
    int lastFrameActive = -1;
    int beginOrder = 0;
    bool scrollbarY = false;
    bool resizable = false;  // last Begin: the user can resize it (its hover area extends past the border)
    bool childBorder = false;
    bool skipItems = false;  // collapsed: widgets return early
    uint32_t setPosAllowed = 0xFFu, setSizeAllowed = 0xFFu, setCollapsedAllowed = 0xFFu;  // bit per Cond
    Vec2 pivotAnchor, pivot;  // SetNextWindowPos with a pivot, re-applied while the size settles
    int pivotFrames = 0;

    // Layout ("DC" in Dear ImGui)
    Vec2 cursorPos, cursorStartPos, cursorMaxPos, cursorPosPrevLine;
    float contentStartX = 0.0f;
    Vec2 contentRegionMax;  // bottom-right of the area items may use (screen space)
    float currLineHeight = 0.0f, prevLineHeight = 0.0f;
    float currLineTextBaseOffset = 0.0f, prevLineTextBaseOffset = 0.0f;
    float indent = 0.0f;
    float itemWidth = 0.0f;
    std::vector<float> itemWidthStack;
    std::vector<GroupData> groupStack;
    std::vector<ID> idStack;
    int treeDepth = 0;

    Rect outerRect;  // whole window
    Rect innerRect;  // inside borders, title bar, menu bar and scrollbar
    Rect menuBarRect;
    Rect clipRect;   // innerRect clipped to the parent

    // Menu bar layout, saved/restored around BeginMenuBar/EndMenuBar.
    bool inMenuBar = false;
    Vec2 menuBarSavedCursor, menuBarSavedCursorMax;
    Rect menuBarSavedClip;  // the content clip rect, replaced by the menu bar rect so bar items hover-test correctly

    // Last submitted item
    ID lastItemId = 0;
    Rect lastItemRect;
    uint32_t lastItemStatus = 0;

    Storage storage;
    // UiStyle::popupTime: popups and tooltips fade in from when they appeared; child regions share their parent's.
    // Multiplies everything the window draws (UpdateAlpha).
    float fade = 1.0f;
    double appearTime = 0.0;
    // UiStyle::dropdownTime: how far a popup opened from a widget (a combo's list, a color picker) has unrolled, 0..1. It
    // rolls back up after it closes: it is then a closing popup (UiState::closingPopups), shown without input.
    float unroll = 1.0f;
    bool anchored = false;  // opened from a widget (SetNext... with an anchor): it unrolls, and rolls up when it closes
    // The dropdownTime it was last drawn with. Popups often close at NewFrame (a click outside, Escape), when the style
    // may be another one than the popup's (a menu that sets its own style while it is built and restores it after).
    float unrollTime = 0.0f;
    bool closing = false;
    float savedDisabledAlpha = 0.0f;  // a closing popup draws its disabled contents at full opacity (EndPopup restores)
    // A ComboShape::Flush combo's list: its Selectables are rows as tall as the combo's field, their text at listTextX
    // (lined up with the field's).
    bool flushList = false;
    float listTextX = 0.0f;
};

// Persisted window layout (SaveIniSettings / LoadIniSettings).
struct WindowSettings {
    std::string name;
    Vec2 pos, size;
    bool collapsed = false;
    bool hasPos = false, hasSize = false;
};

struct PopupData {
    ID popupId = 0;
    Window* window = nullptr;
    int openFrame = 0;
    Vec2 openMousePos;
    bool modal = false;
};

// A popup opened from a widget that has closed and is rolling back up (UiStyle::dropdownTime). The widget keeps
// submitting it (BeginClosingPopup) until it is rolled up, without input; one that is not submitted is dropped.
struct ClosingPopup {
    ID popupId = 0;
    Window* window = nullptr;
    int lastFrame = 0;
};

struct TabBarState {
    ID id = 0;
    ID selected = 0;
    ID nextSelected = 0;
    float rowY = 0.0f, rowHeight = 0.0f, startX = 0.0f, nextX = 0.0f, maxX = 0.0f;
    bool selectedSubmitted = false;
    Window* window = nullptr;
    // Tabs shrink to fit the bar when their natural widths add up to more: this frame's total, last frame's total.
    float naturalWidth = 0.0f, naturalWidthPrev = 0.0f;
    float usedWidthPrev = 0.0f;  // how far last frame's tabs reached: TabShape::Pill draws its track that wide
    // TabBarFlags::Vertical: tabs are cells of tabSize stacked from rowY down a column at startX; nextY is the next
    // cell. The content of the selected tab is indented past the column (savedIndent restores the window's indent).
    bool vertical = false;
    Vec2 tabSize;
    float nextY = 0.0f;
    float savedIndent = 0.0f;
    Rect selectedCell;
    // UiStyle::tabSwitchTime: switching tabs slides the old tab's contents up and out while the new tab's slide up into
    // place, both fading. For that moment BeginTabItem returns true for both (prevSelected's without input), and each
    // starts at contentPos. contentBottom is the content area's bottom; contentEndY how low the contents submitted this
    // frame reached. The rest is what BeginTabItem set up for EndTabItem to undo.
    ID prevSelected = 0;
    double selectTime = -1.0e9;
    Vec2 contentPos;
    float contentBottom = 0.0f, contentEndY = 0.0f;
    bool fadePushed = false, clipPushed = false, outgoingOpen = false;
    Rect savedClip;
    float savedDisabledAlpha = 0.0f;
    // TabShape::Underline and Pill with animation: where the selected tab's underline or pill is drawn, sliding toward
    // the selected tab (indicatorX1 <= indicatorX0: not placed yet).
    float indicatorX0 = 0.0f, indicatorX1 = 0.0f;
};

struct TableColumn {
    detail::SecureString label;  // copied from TableSetupColumn (kept encrypted at rest): drawn later by TableHeadersRow
    uint32_t flags = 0;
    bool initialized = false;  // the persistent values below were set up
    float weight = 1.0f;       // stretch columns
    float width = 0.0f;        // fixed columns (set up or resized)
    float x0 = 0.0f, x1 = 0.0f;  // this frame, screen space
};

struct TableState {
    ID id = 0;
    uint32_t flags = 0;
    std::vector<TableColumn> columns;
    TableSortSpecs sort;
    bool sortInitialized = false;
    float lastHeight = 0.0f;   // last frame's height: resize handles span it
    int resizing = -1;         // column whose right border is being dragged

    // This frame.
    Window* window = nullptr;   // the window rows are laid out in (the table's own child with ScrollY)
    DrawList* mainList = nullptr;
    uint32_t columnListBase = 0;  // the columns' lists: UiState::tableListPool[columnListBase + column]
    int setupCount = 0;
    bool layoutDone = false;
    float x0 = 0.0f, x1 = 0.0f, top = 0.0f;
    float rowTop = 0.0f, rowBottom = 0.0f, rowMinHeight = 0.0f;
    int row = -1;       // body rows; -1 before the first
    int column = -1;    // current cell
    bool inRow = false;
    bool headerRow = false;
    bool hasHeader = false;
    float headerTop = 0.0f, headerBottom = 0.0f;
    Rect bodyClip;      // where rows are visible
    float cellMaxY = 0.0f;  // cursorMaxPos.y outside the current cell, restored when it ends
    // The window's own layout values, put back between cells and at EndTable.
    DrawList* savedDl = nullptr;
    Rect savedClip;
    float savedContentStartX = 0.0f, savedIndent = 0.0f, savedItemWidth = 0.0f;
    Vec2 savedContentRegionMax;
};

struct Notification {
    detail::SecureString text;  // caller's message, kept encrypted at rest; decode() to read
    NotifyType type = NotifyType::Info;
    float duration = 3.0f;
    float age = 0.0f;
};

struct InputTextState {
    ID id = 0;
    std::string text;         // edit buffer
    std::string initialText;  // restored by Escape
    int cursor = 0;    // caret, byte offset at a code point boundary
    int selStart = 0;  // selection anchor; the selection spans [min(selStart, cursor), max(selStart, cursor))
    float scrollX = 0.0f;
    float scrollY = 0.0f;       // multiline vertical scroll
    float preferredX = -1.0f;   // multiline: desired column (pixels) kept across Up/Down
    float blinkTime = 0.0f;
    bool selectAllOnMouseRelease = false;
    std::vector<int> boundaries;  // byte offset of each code point start, plus the end
    std::vector<float> offsets;   // pen x at each boundary
};

struct NextWindowData {
    bool hasPos = false, hasSize = false, hasCollapsed = false, hasFocus = false;
    Vec2 pos, pivot, size;
    Cond posCond = Cond::Always, sizeCond = Cond::Always, collapsedCond = Cond::Always;
    bool collapsed = false;
    bool hasAnchor = false;  // popups placed next to a widget flip above it when there is no room below
    Rect anchor;
    bool closing = false;    // a popup rolling back up after it closed (BeginClosingPopup)
    bool flushList = false;  // a ComboShape::Flush combo's list: one Border line around a FrameBg body (BeginCombo)
    float reveal = -1.0f;    // SetNextWindowReveal (negative: not set)
    float maxHeight = 0.0f;
    bool childBorder = false;
    bool groupBox = false;
    std::string_view groupTitle;  // BeginGroupBox's visible label, drawn by Begin (not kept beyond that call)
    void Clear() { *this = NextWindowData(); }
};

struct NextItemData {
    bool hasWidth = false;
    float width = 0.0f;
    bool hasOpen = false;
    bool open = false;
    Cond openCond = Cond::Always;
};

struct ColorMod {
    UiColor color;
    Color backup;
};

struct StyleMod {
    UiStyleVar var;
    float backup[2];
};

struct FontMod {
    const Font* font;
    float size;
};

struct VarInfo {
    drizzy::detail::ObfEntry name;  // encrypted; decode with detail::ObfEq / detail::ObfGet
    uint8_t count;   // 1 = float, 2 = Vec2
    size_t offset;   // into UiStyle
};
const VarInfo& GetVarInfo(UiStyleVar var);

constexpr int kMouseButtons = 3;
constexpr int kKeyCount = int(Key::Count);

} // namespace ui_detail

struct UiState {
    using Window = ui_detail::Window;
    using ID = ui_detail::ID;

    UiStyle style;
    UiInput input;
    UiOutput output;
    UiPlatform platform;
    int frameCount = 0;
    double time = 0.0;
    bool withinFrame = false;

    // Copies of the current input, for internal use and the GetDisplaySize / GetMousePos queries.
    Vec2 displaySize;
    Vec2 mousePos = {-1e30f, -1e30f};

    // Derived input
    Vec2 mousePosPrev = {-1e30f, -1e30f};
    Vec2 mouseDelta;
    bool mouseDownPrev[ui_detail::kMouseButtons] = {};
    bool mouseClicked[ui_detail::kMouseButtons] = {};
    bool mouseReleased[ui_detail::kMouseButtons] = {};
    bool mouseDoubleClicked[ui_detail::kMouseButtons] = {};
    double mouseClickedTime[ui_detail::kMouseButtons] = {-1e9, -1e9, -1e9};
    Vec2 mouseClickedPos[ui_detail::kMouseButtons];
    float keysDownDuration[ui_detail::kKeyCount] = {};
    float keysDownDurationPrev[ui_detail::kKeyCount] = {};

    // Windows
    std::vector<std::unique_ptr<Window>> windows;
    std::unordered_map<ID, Window*> windowsById;
    std::vector<Window*> focusOrder;   // top-level, non-popup windows, back to front
    std::vector<Window*> windowStack;  // Begin/End nesting
    Window* current = nullptr;
    Window* hoveredWindow = nullptr;       // top-level window under the mouse
    Window* hoveredWindowInner = nullptr;  // innermost (child) window under the mouse
    Window* movingWindow = nullptr;
    Window* focusedWindow = nullptr;
    uint32_t resizeEdges = 0;  // while a window is being resized: the edges being dragged (ResizeEdge bits)
    Rect resizeStartRect;      // its position and size when the drag started
    Vec2 resizeStartMouse;
    int beginOrderCounter = 0;
    int rootWindowsCreated = 0;
    ui_detail::Storage animations;  // Ui::Animate values (and the library's own: tab hovers) by ID
    bool lastTabSelected = false;   // Ui::IsTabItemSelected: the last BeginTabItem was the selected tab

    // Items
    ID hoveredId = 0;
    ID hoveredIdPrev = 0;
    ID activeId = 0;
    ID activeIdPrevFrame = 0;
    Window* activeIdWindow = nullptr;
    bool activeIdAlive = false;
    bool activeIdJustActivated = false;
    Vec2 activeIdClickOffset;
    float dragAccumulator = 0.0f;

    // Popups
    std::vector<ui_detail::PopupData> openPopups;       // stack of open popups / modals
    std::vector<ui_detail::PopupData> beginPopupStack;  // popups whose content is being submitted
    std::vector<ui_detail::ClosingPopup> closingPopups;  // closed popups rolling back up, drawn under the open ones

    std::unordered_map<ID, ui_detail::TabBarState> tabBars;
    std::vector<ui_detail::TabBarState*> tabBarStack;
    std::unordered_map<ID, ui_detail::TableState> tables;
    std::vector<ui_detail::TableState*> tableStack;
    // Column draw lists for the tables being built; tables take a run of them and give it back at EndTable.
    std::vector<std::unique_ptr<DrawList>> tableListPool;
    uint32_t tableListsUsed = 0;
    std::vector<ui_detail::Notification> notifications;

    ui_detail::NextWindowData nextWindow;
    ui_detail::NextItemData nextItem;
    std::vector<ui_detail::ColorMod> colorStack;
    std::vector<ui_detail::StyleMod> styleStack;
    std::vector<ui_detail::FontMod> fontStack;
    std::vector<float> disabledStack;  // alpha to restore
    const Font* font = nullptr;
    float fontSize = 16.0f;
    float alpha = 1.0f;
    int disabled = 0;

    ui_detail::InputTextState inputText;
    std::unordered_map<ID, ui_detail::WindowSettings> windowSettings;
    // Color picker hue/sat kept across frames (RGB loses hue when saturation or value hits 0).
    ID colorPickerId = 0;
    float colorPickerHue = 0.0f, colorPickerSat = 0.0f, colorPickerVal = 0.0f;
    Color colorPickerOriginal = 0;  // the color a ColorEdit's picker popup opened with
    Color colorClipboard = 0;       // what a swatch's Copy put aside for Paste
    bool hasColorClipboard = false;
    ID popupClosedByClick = 0;  // lets a combo's button close its popup instead of reopening it
    MouseCursor cursorRequest = MouseCursor::Arrow;
    int tooltipDepth = 0;

    PrimAllocator* primAllocator = nullptr;  // given to every draw list (SetPrimAllocator)
    DrawList background;
    DrawList foreground;
    std::vector<const DrawList*> renderLists;
    DrawData drawData;

    char formatBuffer[2048] = {};
    uint32_t formatUsed = 0;  // bytes of formatBuffer written since Render last wiped it
    std::string scratchText;
    std::vector<Vec2> scratchPoints;
};

namespace ui_detail {

// ---- Frame-level helpers (ui_core.cpp) -------------------------------------------------------------------------------
Window* FindWindow(UiState& g, ID id);
void FocusWindow(UiState& g, Window* window);
void SetActiveID(UiState& g, ID id, Window* window);
void ClearActiveID(UiState& g);
void KeepAliveID(UiState& g, ID id);
bool IsPopupOpenId(const UiState& g, ID id);
void OpenPopupEx(UiState& g, ID id);
bool BeginPopupEx(Ui& ui, UiState& g, ID id, uint32_t flags);
void ClosePopupToLevel(UiState& g, size_t level);
// A closing popup by ID, or null. BeginClosingPopup begins it (like BeginPopupEx, with its contents disabled at full
// opacity) and returns false, forgetting it, once it has rolled up; EndPopup ends it.
ClosingPopup* FindClosingPopup(UiState& g, ID id);
bool BeginClosingPopup(Ui& ui, UiState& g, ID id, uint32_t flags);
// The parts of a window's own chrome that take input. Their IDs mix the window's ID with the part, so these per-frame IDs
// need no label string (and nothing to decrypt).
enum class ChromePart : uint32_t { Move = 1, Resize, Close, Collapse, ScrollY };
ID ChromeId(const Window* window, ChromePart part);
ID MoveId(const Window* window);
bool IsMouseValid(Vec2 pos);

// ---- Layout and interaction ------------------------------------------------------------------------------------------
float TextLineHeight(const UiState& g);
float FrameHeight(const UiState& g);
Vec2 TextSize(const UiState& g, std::string_view text, float wrapWidth = 0.0f);
void ItemSize(UiState& g, Vec2 size, float textBaseOffset = 0.0f);
bool ItemAdd(UiState& g, const Rect& bb, ID id);  // false when clipped: skip drawing
bool ItemHoverable(UiState& g, const Rect& bb, ID id);
enum ButtonFlags : uint32_t {
    kButtonPressOnClick = 1u << 0,        // pressed on mouse down instead of release
    kButtonMouseRight = 1u << 1,          // react to the right button
    kButtonAllowWhenOverlapped = 1u << 2,
    kButtonAlignTextBaseLine = 1u << 3,   // shift down to the line's text baseline (buttons without vertical padding)
};
bool ButtonBehavior(UiState& g, const Rect& bb, ID id, bool* hovered, bool* held, uint32_t flags = 0);
float CalcItemWidth(const UiState& g);
Vec2 CalcItemSize(const UiState& g, Vec2 size, float defaultW, float defaultH);
// A framed widget (slider, drag, combo, text field) of `frameSize` at the cursor, with a label `labelWidth` wide: to
// the right of the frame on the same line, or on a line of its own above it (UiStyle::labelPlacement). `total` is the
// whole item (for ItemSize / ItemAdd), `textBaseOffset` the baseline offset to give ItemSize.
struct LabeledFrame {
    Rect frame, total;
    float textBaseOffset;
};
LabeledFrame LayoutLabeledFrame(const UiState& g, Vec2 frameSize, float labelWidth);
void RenderFrameLabel(UiState& g, const LabeledFrame& item, std::string_view label);
// The height above a window's menu bar and content: its title bar, and with ChromeShape::Bevel the frame and stripe.
float TopChromeHeight(const Window* w);
// Ui::Animate by ID: the value under `key` (from 0) moved toward `target` by deltaTime / `duration`, and returned.
float AnimateTo(UiState& g, ID key, float target, float duration);
// What an item animates (UiStyle's animation times), each kept under the item's ID mixed with one of these.
enum AnimSalt : uint32_t {
    kAnimHover = 0x484F5652u,  // under the mouse
    kAnimHeld = 0x48454C44u,   // held down, or active (a slider being dragged, a text field being edited)
    kAnimOn = 0x4F4E4F4Eu,     // checked, selected, open
    kAnimValue = 0x56414C55u,  // a value that moves (a slider's fill)
};
// `on` eased in and out over `duration` seconds (one of UiStyle's animation times), linearly, for item `id`. A value
// seen for the first time starts off, or with `fromTarget` where it is going (a checkbox that is already on does not
// turn on when it first shows). With a duration of 0 (or no ID) it is just 0 or 1 and nothing is stored, so looks
// without animation draw exactly as before.
float ItemAnimSlow(UiState& g, ID id, AnimSalt salt, bool on, float duration, bool fromTarget);
inline float ItemAnim(UiState& g, ID id, AnimSalt salt, bool on, float duration, bool fromTarget = false) {
    if (duration <= 0.0f) return on ? 1.0f : 0.0f;  // the common case costs a compare
    return ItemAnimSlow(g, id, salt, on, duration, fromTarget);
}
// A moving value eased out toward `target` over about `duration` seconds (`instant`: jump to it).
float ItemAnimValueSlow(UiState& g, ID id, AnimSalt salt, float target, float duration, bool instant);
inline float ItemAnimValue(UiState& g, ID id, AnimSalt salt, float target, float duration, bool instant) {
    if (duration <= 0.0f) return target;
    return ItemAnimValueSlow(g, id, salt, target, duration, instant);
}
inline float EaseOut(float t) { return 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t); }
bool IsKeyPressedImpl(const UiState& g, Key key, bool repeat);
bool IsMouseHovering(const UiState& g, const Rect& r);

// ---- Rendering helpers -----------------------------------------------------------------------------------------------
Color StyleColor(const UiState& g, UiColor color, float alphaScale = 1.0f);
Color LerpColor(Color a, Color b, float t);  // per channel, alpha included (ui_style.cpp)
// A color that is `base` at rest, `hovered` under the mouse and `active` while held, by ItemAnim amounts.
inline Color StateColor(Color base, Color hovered, Color active, float hover, float held) {
    if (held >= 1.0f) return active;
    const Color c = hover <= 0.0f ? base : hover >= 1.0f ? hovered : LerpColor(base, hovered, hover);
    return held <= 0.0f ? c : LerpColor(c, active, held);
}
// A widget's box: fill (shaded by UiStyle::gradient or shade, with the bevel line) plus the frame border when `border`
// is set.
void RenderFrame(UiState& g, const Rect& r, Color fill, bool border, float rounding);
// A square-cornered box filled with `fill`, shaded down by UiStyle::shade, inside a one-pixel Border outline (one
// prim): small checkboxes, thin slider bars and slim swatches. With `outline` false, just the shaded fill.
void RenderBox(UiState& g, const Rect& r, Color fill, bool outline = true);
// `fill` darkened by UiStyle::shade: the bottom color of a shaded fill.
Color ShadeDown(const UiState& g, Color fill);
// An outline `thickness` wide inside `r`, like DrawList::AddRect. A big square-cornered one on whole pixels is drawn as
// four strips instead: the same pixels, without a quad over everything the outline surrounds (an outline prim is
// shaded across its whole inside, for nothing: for a window's frame that is the whole window).
void RenderOutline(DrawList& dl, const Rect& r, Color color, float rounding = 0.0f, float thickness = 1.0f);
// The look-aware boxes widgets are drawn in. RenderFieldFrame: text fields, drags, combos and slider frames, in
// UiStyle::frameShape. RenderButtonFrame: buttons in UiStyle::buttonShape; with a hard shadow a held button sinks into
// it, and the rect returned is where it was drawn (its label goes there too).
// Both take how hovered and how held or active they are (0..1, ItemAnim), or plain flags.
void RenderFieldFrame(UiState& g, const Rect& r, float hover, float active);
inline void RenderFieldFrame(UiState& g, const Rect& r, bool hovered, bool active) {
    RenderFieldFrame(g, r, hovered ? 1.0f : 0.0f, active ? 1.0f : 0.0f);
}
Rect RenderButtonFrame(UiState& g, const Rect& r, float hover, float held, float rounding);
// A glow (UiColor::Glow, UiStyle::glowSize) around a rounded rect, drawn before it. `strength` scales its opacity.
void RenderGlow(UiState& g, const Rect& r, float rounding, float strength = 1.0f);
// The empty box of a checkbox (and the ring of a radio button when `round`), in the look's frame shape.
void RenderCheckBox(UiState& g, const Rect& r, float hover, float held, bool round);
// A round slider / toggle knob with the look's soft shadow (UiStyle::knobShadow) and a glow of `glow` strength.
void RenderKnob(UiState& g, Vec2 center, float radius, Color color, float glow);
// Knobs with a soft shadow are near-white, like a physical knob catching the light; others are `flat`.
Color KnobColor(const UiState& g, Color flat);
void RenderText(UiState& g, Vec2 pos, std::string_view text, Color color, float wrapWidth = 0.0f);
// Text clipped to `clip` by trimming its glyphs (DrawList::AddTextClipped): unlike PushClipRect, no extra draw command.
void RenderTextClipped(UiState& g, Vec2 pos, std::string_view text, Color color, const Rect& clip);
// Text inside `r`, aligned by `align` (0..1 per axis) and clipped to `clip`. Pass `size` when the caller already
// measured the text (TextSize), so it is not measured twice.
void RenderTextAligned(UiState& g, const Rect& r, std::string_view text, Vec2 align, const Rect* clip = nullptr,
                       const Vec2* size = nullptr);
void RenderTextAligned(UiState& g, const Rect& r, std::string_view text, Vec2 align, const Rect* clip,
                       const Vec2* size, Color color);
// Centered text over a bar filled from the left up to `fillX`: AccentText over the fill, Text past it.
void RenderTextOverFill(UiState& g, const Rect& r, std::string_view text, float fillX);
void RenderArrow(UiState& g, Vec2 center, float size, int dir, Color color);  // dir: 0 right, 1 down, 2 left, 3 up
// RenderArrow pointing right (turn 0) through down (0.25) to left (0.5) and up (0.75), at any turn in between.
void RenderArrowTurned(UiState& g, Vec2 center, float size, float turn, Color color);
void RenderCheckMark(UiState& g, Vec2 pos, Color color, float size);

// ---- Tables and notifications (ui_tables.cpp, ui_extras.cpp) ----------------------------------------------------------
TableState* CurrentTable(UiState& g);
void TableEndRow(UiState& g, TableState& t);  // closes the open row, if any
void TableSeekRow(TableState& t, float y, int nextRow);  // ListClipper skipped rows: continue at y with row nextRow
void RenderNotifications(UiState& g);

const char* FormatV(UiState& g, const char* format, va_list args);
const char* Format(UiState& g, const char* format, ...);
// One number through a printf-style format. The usual widget formats ("%d", "%i", "%f", "%.3f", with literal text
// around them and "%%") are converted with std::to_chars; anything else goes through vsnprintf.
const char* FormatNumber(UiState& g, const char* format, double value);
const char* FormatNumber(UiState& g, const char* format, int value);

} // namespace ui_detail
} // namespace drizzy
