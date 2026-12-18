// The file list's rows as they are drawn, and as Windows asks for them: the loops a paint takes its time in, so built
// -O2 while the rest of FileList (filelist.cpp) is -Os (CMakeLists.txt).
#include "filelist.h"

#include "shell.h"

#include <vsstyle.h>

#include <algorithm>

namespace {
// A cell's text, as drawRow draws it and as Windows gets it when it draws (windowsDraws): the two must not differ.
std::wstring cellText(const Item& it, int col) {
    return col == 0 ? it.shown() : col == 1 ? formatTime(it.modified) : col == 2 ? it.typeText()
           : it.isDir() ? L"" : formatSize(it.size);
}
}  // namespace

// ---------------------------------------------------------------- drawing

// The rows are drawn here, not by Windows, whose own drawing laid out each cell's text with DrawText: most of a painted
// page. As Windows draws them: its theme's part for a selected, hot or lit row, its icons, "…" where a text is cut.
void FileList::drawRow(const NMLVCUSTOMDRAW& cd) {
    int row = int(cd.nmcd.dwItemSpec);
    const Item& it = at(row);
    HDC dc = cd.nmcd.hdc;
    UINT state = cd.nmcd.uItemState;
    bool marked = ListView_GetItemState(lv_, row, LVIS_SELECTED) || row == litRow(), hot = state & CDIS_HOT;
    bool focused = GetFocus() == lv_;
    if (firstRow_ < 0) {   // the first row of a paint: its place and its cells', asked of the list once (cells_)
        firstRow_ = row;
        ListView_GetItemRect(lv_, row, &firstBounds_, LVIR_BOUNDS);
        ListView_GetSubItemRect(lv_, row, 0, LVIR_ICON, &cells_[0]);
        for (int col = 0; col < kColumnCount; ++col) ListView_GetSubItemRect(lv_, row, col, LVIR_LABEL, &cells_[col + 1]);
        for (RECT& cell : cells_) OffsetRect(&cell, -firstBounds_.left, -firstBounds_.top);
        readFont(dc);   // the rows' font: the list sets it for each, the same for all of a paint
    }
    RECT bounds = firstBounds_;   // rows are one height apart
    OffsetRect(&bounds, 0, (row - firstRow_) * (firstBounds_.bottom - firstBounds_.top));
    int look = marked ? (hot ? LISS_HOTSELECTED : focused ? LISS_SELECTED : LISS_SELECTEDNOTFOCUS) : hot ? LISS_HOT : 0;
    bool plain = look && !drawThemePart(lv_, L"ListView", dc, LVP_LISTITEM, look, bounds);   // none: high contrast
    // There Windows' classic colours: the highlight while the list has the focus, else the buttons' (a selection kept
    // in sight, LVS_SHOWSELALWAYS).
    int fill = focused ? COLOR_HIGHLIGHT : COLOR_BTNFACE;
    if (plain && marked) FillRect(dc, &bounds, GetSysColorBrush(fill));
    auto cellAt = [&](int i) {
        RECT r = cells_[i];
        OffsetRect(&r, bounds.left, bounds.top);
        return r;
    };
    RECT icon = cellAt(0);
    int cx = 0, cy = 0;
    ImageList_GetIconSize(systemImageList(), &cx, &cy);
    // As much of it as its column has room for after the space in front of it (5.4), as Windows cuts it.
    int left = icon.left + (icon.right - icon.left - cx) / 2, shown = std::min(cx, int(cellAt(1).right) - left);
    if (shown > 0)
        ImageList_DrawEx(systemImageList(), iconOf(it), dc, left, icon.top + (icon.bottom - icon.top - cy) / 2, shown, cy,
                         CLR_NONE, CLR_NONE, ILD_TRANSPARENT);
    if (hasOwnIcon(it)) wantIcon(it.name);   // a drawn row asks for its own icon, as Windows' request for it did
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, !plain || !marked ? paintText_
                     : GetSysColor(focused ? COLOR_HIGHLIGHTTEXT : COLOR_BTNTEXT));
    int border = paintBorder_, edge = paintEdge_;
    for (int col = 0; col < kColumnCount; ++col) {
        if (col == 1 && colors_.muted != CLR_NONE && !(plain && marked)) SetTextColor(dc, colors_.muted);
        RECT r = cellAt(col + 1);
        r.left += col ? edge + border : border;
        r.right -= col ? edge + 2 * border : edge;
        if (r.right <= r.left) continue;   // a column too narrow for any text, as Windows draws it
        std::wstring text = cellText(it, col);
        // A text that fits, with no character that needs shaping (from U+0300 on: combining marks, scripts written
        // right to left...), goes straight to ExtTextOut, its kerned pairs (the font's, found by readFont) spaced by
        // GetCharacterPlacement as DrawText would. Any other is DrawText's, as Windows draws it. Such a text's width is
        // its characters' advances added up, as GetTextExtentExPoint adds them, without that call into the kernel for
        // each cell: a third of drawing a page.
        bool simple = std::all_of(text.begin(), text.end(), [](wchar_t c) { return c < 0x300; });
        SIZE size{0, font_.height};
        bool fits = true;
        if (simple) {
            for (wchar_t c : text) size.cx += advances_[c];
            fits = size.cx <= r.right - r.left;
        } else {
            int fit = 0;
            GetTextExtentExPointW(dc, text.c_str(), int(text.size()), r.right - r.left, &fit, nullptr, &size);
            fits = fit == int(text.size());
        }
        if (fits && simple) {
            std::vector<int> advances;
            if (kerned(text)) {
                advances.resize(text.size());
                GCP_RESULTSW gcp{};
                gcp.lStructSize = sizeof gcp;
                gcp.lpDx = advances.data();
                gcp.nGlyphs = UINT(text.size());
                size.cx = LOWORD(GetCharacterPlacementW(dc, text.c_str(), int(text.size()), 0, &gcp, GCP_USEKERNING));
            }
            int x = col == 3 ? r.right - size.cx : r.left;   // sizes at the right, so their digits line up
            ExtTextOutW(dc, x, r.top + (r.bottom - r.top - size.cy) / 2, ETO_CLIPPED, &r, text.c_str(), UINT(text.size()),
                        advances.empty() ? nullptr : advances.data());
        } else {
            DrawTextW(dc, text.c_str(), int(text.size()), &r,
                      DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | (fits ? 0 : DT_END_ELLIPSIS) | (col == 3 ? DT_RIGHT : 0));
        }
    }
    // The focus frame only while keyboard cues show (Windows hides them until a key is pressed), a pixel inside the row.
    bool focusFrame = (state & CDIS_FOCUS) && (state & CDIS_SHOWKEYBOARDCUES);
    if (focusFrame) {
        RECT frame = bounds;
        InflateRect(&frame, -1, -1);
        DrawFocusRect(dc, &frame);
    }
    // A pale line under it, so the eye can follow it across the columns (5.2): not under a selected, hot, lit or framed
    // row, which its own look marks. Rows that aren't there get none.
    if (colors_.line != CLR_NONE && !look && !focusFrame) {
        RECT line{bounds.left, bounds.bottom - 1, bounds.right, bounds.bottom};
        SetDCBrushColor(dc, colors_.line);
        FillRect(dc, &line, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    }
}

// The font's advances and pairs are read once for each font the rows are drawn in, told apart by handle, height and
// average width.
void FileList::readFont(HDC dc) {
    TEXTMETRICW tm{};
    GetTextMetricsW(dc, &tm);
    Font now{GetCurrentObject(dc, OBJ_FONT), tm.tmHeight, tm.tmAveCharWidth};
    if (now.handle == font_.handle && now.height == font_.height && now.average == font_.average) return;
    font_ = now;
    advances_.assign(0x300, 0);
    GetCharWidth32W(dc, 0, 0x2FF, advances_.data());
    std::vector<KERNINGPAIR> pairs(GetKerningPairsW(dc, 0, nullptr));
    if (!pairs.empty()) pairs.resize(GetKerningPairsW(dc, DWORD(pairs.size()), pairs.data()));
    kerns_.clear();
    for (const KERNINGPAIR& p : pairs)
        if (p.iKernAmount) kerns_.push_back(uint32_t(p.wFirst) << 16 | p.wSecond);
    std::sort(kerns_.begin(), kerns_.end());
}

bool FileList::kerned(const std::wstring& text) const {
    for (size_t i = 1; i < text.size(); ++i)
        if (std::binary_search(kerns_.begin(), kerns_.end(), uint32_t(text[i - 1]) << 16 | text[i])) return true;
    return false;
}

// ---------------------------------------------------------------- notifications

bool FileList::onNotify(NMHDR* nm, LRESULT* result) {
    switch (nm->code) {
    case LVN_GETDISPINFOW: {
        LVITEMW& lvi = reinterpret_cast<NMLVDISPINFOW*>(nm)->item;
        if (lvi.iItem < 0 || lvi.iItem >= count()) return true;
        const Item& it = at(lvi.iItem);
        if ((lvi.mask & LVIF_TEXT) && lvi.pszText && lvi.cchTextMax > 0)
            lstrcpynW(lvi.pszText, cellText(it, lvi.iSubItem).c_str(), lvi.cchTextMax);
        if (lvi.mask & LVIF_IMAGE) {   // not stored in the item: a file's own icon may come later
            lvi.iImage = iconOf(it);
            if (hasOwnIcon(it)) wantIcon(it.name);
        }
        // The drop highlight, the one state kept here (the callback mask): a virtual list keeps no other.
        if (lvi.mask & LVIF_STATE) lvi.state = lvi.iItem == litRow() ? LVIS_DROPHILITED : 0;
        return true;
    }
    case LVN_COLUMNCLICK: {
        auto key = SortKey(reinterpret_cast<NMLISTVIEW*>(nm)->iSubItem);
        // Names and types read best A-Z; dates and sizes newest/largest first.
        bool asc = key == key_ ? !asc_ : (key == SortKey::Name || key == SortKey::Type);
        setSort(key, asc);
        return true;
    }
    case LVN_BEGINLABELEDITW: {
        int row = reinterpret_cast<NMLVDISPINFOW*>(nm)->item.iItem;
        if (dir_.empty() || row < 0 || row >= count()) {
            *result = TRUE;   // drives cannot be renamed here
            return true;
        }
        // Select the name without its extension, like Explorer.
        const Item& it = at(row);
        size_t dot = it.isDir() ? std::wstring::npos : it.name.find_last_of(L'.');
        if (dot != std::wstring::npos && dot > 0)
            PostMessageW(ListView_GetEditControl(lv_), EM_SETSEL, 0, LPARAM(dot));
        *result = FALSE;
        return true;
    }
    case NM_CUSTOMDRAW: {   // each row drawn here, all of it (drawRow); icons as Windows draws them
        auto* cd = reinterpret_cast<NMLVCUSTOMDRAW*>(nm);
        *result = CDRF_DODEFAULT;
        if (cd->nmcd.dwDrawStage == CDDS_PREPAINT && !icons_) {
            *result = CDRF_NOTIFYITEMDRAW;
            firstRow_ = -1;   // the rows and columns may have moved since the last paint
            // Windows' own margins round a cell's text, as measured against its drawing at 100% and 150% (the same
            // pixels at both): two of the system's borders and two of its edges, in drawRow's sums.
            UINT dpi = GetDpiForWindow(lv_);
            paintBorder_ = 2 * GetSystemMetricsForDpi(SM_CXBORDER, dpi);
            paintEdge_ = 2 * GetSystemMetricsForDpi(SM_CXEDGE, dpi);
            paintText_ = ListView_GetTextColor(lv_);
        }
        if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT && !windowsDraws && int(cd->nmcd.dwItemSpec) < count()) {
            drawRow(*cd);
            *result = CDRF_SKIPDEFAULT;
        }
        return true;
    }
    case LVN_ODFINDITEMW:
        *result = -1;   // typing goes to the filter box instead
        return true;
    }
    return false;
}
