#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <objidl.h>
#include <algorithm>
using std::max;
using std::min;
#include <gdiplus.h>
#include <map>
#include <sstream>
#include <cstdlib>
#include "resources.h"

using namespace gr;

enum
{
    ID_OPEN = 101,
    ID_RAW,
    ID_NATIVE,
    ID_ALL,
    ID_HEX,
    ID_EXIT,
    ID_ABOUT,
    ID_TREE
};

static HWND            frame, tree, edit, picture, details, status, buttons[5];
static HINSTANCE       instance;
static HFONT           fixedFont;
static HANDLE          inputFile = INVALID_HANDLE_VALUE, mapping = 0;
static const Byte*     data = 0;
static Catalog         catalog;
static std::wstring    source;
static int             selected = -1, split = 300;
static bool            hexOnly = false, dragging = false;
static Gdiplus::Image* image       = 0;
static HICON           previewIcon = 0;
static SIZE            iconSize    = { 0, 0 };
static IStream*        imageStream = 0;
static ULONG_PTR       gdipToken   = 0;
static const wchar_t*  appName     = L"GaspardRessource";
static const DWORD     maxFile     = 0x7fffffffu;
static const size_t    maxImage    = 32 * 1024 * 1024;

static void say(const std::wstring& s)
{
    SetWindowTextW(status, s.c_str());
}

static void alert(const std::wstring& s)
{
    MessageBoxW(frame, s.c_str(), appName, MB_OK | MB_ICONWARNING);
}

static void freeImage()
{
    delete image;
    image = 0;
    if (previewIcon)
    {
        DestroyIcon(previewIcon);
        previewIcon = 0;
    }
    if (imageStream)
    {
        imageStream->Release();
        imageStream = 0;
    }
}

static void clearFile()
{
    freeImage();
    selected = -1;
    TreeView_DeleteAllItems(tree);
    catalog.items.clear();
    if (data)
        UnmapViewOfFile(data);
    data = 0;
    if (mapping)
        CloseHandle(mapping);
    mapping = 0;
    if (inputFile != INVALID_HANDLE_VALUE)
        CloseHandle(inputFile);
    inputFile = INVALID_HANDLE_VALUE;
    source.clear();
}

static void layout()
{
    RECT rc;
    GetClientRect(frame, &rc);
    const int width = rc.right, height = rc.bottom;
    int       x    = 8;
    const int bw[] = { 84, 108, 115, 110, 94 };
    for (int i = 0; i < 5; ++i)
    {
        MoveWindow(buttons[i], x, 7, bw[i], 26, TRUE);
        x += bw[i] + 5;
    }
    int left  = (std::max)(110, (std::min)(split, width - 180));
    int right = (std::max)(0, width - left - 13);
    int h     = (std::max)(0, height - 65);
    MoveWindow(tree, 7, 40, left - 7, h, TRUE);
    MoveWindow(details, left + 7, 40, right, 27, TRUE);
    MoveWindow(edit, left + 7, 69, right, (std::max)(0, h - 29), TRUE);
    MoveWindow(picture, left + 7, 69, right, (std::max)(0, h - 29), TRUE);
    MoveWindow(status, 7, (std::max)(0, height - 21), (std::max)(0, width - 14), 18, TRUE);
}

static HTREEITEM node(HTREEITEM parent, const std::wstring& text, LPARAM value)
{
    TVINSERTSTRUCTW in = { 0 };
    in.hParent         = parent;
    in.hInsertAfter    = TVI_LAST;
    in.item.mask       = TVIF_TEXT | TVIF_PARAM;
    in.item.pszText    = const_cast<LPWSTR>(text.c_str());
    in.item.lParam     = value;
    return (HTREEITEM) SendMessageW(tree, TVM_INSERTITEMW, 0, (LPARAM) &in);
}

static std::wstring fileName(const std::wstring& path)
{
    size_t i = path.find_last_of(L"\\/");
    return i == std::wstring::npos ? path : path.substr(i + 1);
}

static void populate()
{
    SendMessageW(tree, WM_SETREDRAW, FALSE, 0);
    HTREEITEM                        root = node(TVI_ROOT, fileName(source), 0);
    typedef std::map<Key, HTREEITEM> TypeMap;
    TypeMap                          types;
    std::map<Key, TypeMap>           names;
    HTREEITEM                        first = 0;
    for (size_t i = 0; i < catalog.items.size(); ++i)
    {
        const Resource& r = catalog.items[i];
        HTREEITEM&      t = types[r.type];
        if (!t)
            t = node(root, typeLabel(r.type), 0);
        HTREEITEM& n = names[r.type][r.name];
        if (!n)
            n = node(t, keyLabel(r.name), 0);
        std::wostringstream label;
        label << L"Language " << keyLabel(r.language) << L"  (" << r.size << L" bytes)";
        HTREEITEM leaf = node(n, label.str(), LPARAM(i + 1));
        if (!first)
            first = leaf;
    }
    TreeView_Expand(tree, root, TVE_EXPAND);
    SendMessageW(tree, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(tree, 0, TRUE);
    if (first)
    {
        TreeView_SelectItem(tree, first);
        TreeView_EnsureVisible(tree, first);
    }
    else
        TreeView_SelectItem(tree, root);
}

static std::wstring utfText(const Byte* p, size_t size)
{
    size_t       n = (std::min)(size, size_t(65536));
    std::wstring t;
    if (n >= 2 && ((p[0] == 0xff && p[1] == 0xfe) || (p[0] == 0xfe && p[1] == 0xff)))
    {
        bool be = p[0] == 0xfe;
        for (size_t i = 2; i + 1 < n; i += 2)
        {
            wchar_t w =
                be ? wchar_t(Word(p[i]) << 8 | p[i + 1]) : wchar_t(Word(p[i + 1]) << 8 | p[i]);
            t += w ? w : L' ';
        }
    }
    else
    {
        if (n >= 3 && p[0] == 0xef && p[1] == 0xbb && p[2] == 0xbf)
        {
            p += 3;
            n -= 3;
        }
        if (n)
        {
            UINT cp  = CP_UTF8;
            size_t utf8Size = n;
            if (size > 65536)
                while (utf8Size && (p[utf8Size] & 0xc0) == 0x80)
                    --utf8Size;
            int len = MultiByteToWideChar(cp, MB_ERR_INVALID_CHARS, (LPCSTR) p, int(utf8Size), 0, 0);
            if (!len)
            {
                cp  = CP_ACP;
                len = MultiByteToWideChar(cp, 0, (LPCSTR) p, int(n), 0, 0);
            }
            else
                n = utf8Size;
            if (len)
            {
                t.resize(len);
                MultiByteToWideChar(cp, 0, (LPCSTR) p, int(n), &t[0], len);
            }
            std::replace(t.begin(), t.end(), wchar_t(0), L' ');
        }
    }
    std::wstring lines;
    for (size_t i = 0; i < t.size(); ++i)
    {
        if (t[i] == L'\n' && (i == 0 || t[i - 1] != L'\r'))
            lines += L'\r';
        lines += t[i];
    }
    if (size > 65536)
        lines += L"\r\n[Preview truncated]";
    return lines;
}

static bool loadImage(const Byte* bytes, size_t size)
{
    if (!gdipToken || !size || size > maxImage)
        return false;
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, size);
    if (!mem)
        return false;
    void* dest = GlobalLock(mem);
    if (!dest)
    {
        GlobalFree(mem);
        return false;
    }
    CopyMemory(dest, bytes, size);
    GlobalUnlock(mem);
    if (FAILED(CreateStreamOnHGlobal(mem, TRUE, &imageStream)))
    {
        GlobalFree(mem);
        return false;
    }
    image = Gdiplus::Image::FromStream(imageStream, FALSE);
    if (!image || image->GetLastStatus() != Gdiplus::Ok || !image->GetWidth() || !image->GetHeight()
        || image->GetWidth() > 8192 || image->GetHeight() > 8192)
    {
        freeImage();
        return false;
    }
    return true;
}

static Word readWord(const Byte* p)
{
    return Word(p[0] | Word(p[1]) << 8);
}

static Dword readDword(const Byte* p)
{
    return Dword(readWord(p)) | Dword(readWord(p + 2)) << 16;
}

static bool isPng(const Byte* p, size_t size)
{
    return size >= 8 && readDword(p) == 0x474e5089 && readDword(p + 4) == 0x0a1a0a0d;
}

static bool loadIcon(const Byte* p, size_t size, bool cursor)
{
    // Cursor resources include two hotspot words before the image.
    const size_t hotspot = cursor ? 4 : 0;
    if (size <= hotspot || size > maxImage)
        return false;
    if (isPng(p + hotspot, size - hotspot))
        return loadImage(p + hotspot, size - hotspot);

    const Byte* dib = p + hotspot;
    size_t dibSize = size - hotspot;
    if (dibSize < 12)
        return false;
    Dword header = readDword(dib);
    if ((header != 12 && header != 40 && header != 52 && header != 56 && header != 108
         && header != 124) || header > dibSize)
        return false;
    Dword width = header == 12 ? readWord(dib + 4) : readDword(dib + 4);
    Dword height = header == 12 ? readWord(dib + 6) : readDword(dib + 8);
    if (!width || width > 8192 || !height || height % 2 || height / 2 > 8192)
        return false;
    // The Win32 decoder requires a DWORD-aligned payload, including for entries inside an ICO.
    Bytes aligned(p, p + size);
    previewIcon = CreateIconFromResourceEx(&aligned[0], DWORD(size), !cursor,
                                           0x00030000, int(width), int(height / 2), 0);
    if (!previewIcon)
        return false;
    iconSize.cx = LONG(width);
    iconSize.cy = LONG(height / 2);
    return true;
}

static bool iconFile(const Byte* p, size_t size)
{
    return size >= 6 && readWord(p) == 0 && (readWord(p + 2) == 1 || readWord(p + 2) == 2)
           && readWord(p + 4) && readWord(p + 4) <= (size - 6) / 16;
}

static bool loadIconFile(const Byte* p, size_t size)
{
    if (!iconFile(p, size))
        return false;
    const bool cursor = readWord(p + 2) == 2;
    const size_t count = readWord(p + 4), directorySize = 6 + count * 16;
    size_t best = 0, bestScore = 0;
    for (size_t i = 0; i < count; ++i)
    {
        const Byte* entry = p + 6 + i * 16;
        size_t length = readDword(entry + 8), offset = readDword(entry + 12);
        if (!length || offset < directorySize || offset > size || length > size - offset)
            continue;
        size_t width = entry[0] ? entry[0] : 256;
        size_t height = entry[1] ? entry[1] : 256;
        size_t score = width * height * 2 + (isPng(p + offset, length) ? 1 : 0);
        if (score > bestScore)
        {
            bestScore = score;
            best = i;
        }
    }
    if (!bestScore)
        return false;
    const Byte* entry = p + 6 + best * 16;
    size_t length = readDword(entry + 8);
    const Byte* payload = p + readDword(entry + 12);
    if (!cursor)
        return loadIcon(payload, length, false);
    Bytes resource(entry + 4, entry + 8);
    resource.insert(resource.end(), payload, payload + length);
    return loadIcon(&resource[0], resource.size(), true);
}

static bool imageFile(const Byte* p, size_t size)
{
    return isPng(p, size)
           || (size >= 3 && p[0] == 0xff && p[1] == 0xd8 && p[2] == 0xff)
           || (size >= 6 && readDword(p) == 0x38464947
               && (readWord(p + 4) == 0x6137 || readWord(p + 4) == 0x6139))
           || (size >= 14 && readWord(p) == 0x4d42)
           || (size >= 8 && (readDword(p) == 0x002a4949 || readDword(p) == 0x2a004d4d));
}

static bool loadVisual(const Resource& r)
{
    if (r.size > maxImage)
        return false;
    const Byte* p = data + r.offset;
    if (r.type == Key(1) || r.type == Key(3))
        return loadIcon(p, r.size, r.type == Key(1));
    if (r.type == Key(2) || r.type == Key(12) || r.type == Key(14))
    {
        Bytes bytes;
        std::wstring ext = nativeExport(catalog, r, data, bytes, maxImage);
        if (ext == L".ico" || ext == L".cur")
            return loadIconFile(&bytes[0], bytes.size());
        if (ext == L".bmp")
            return loadImage(&bytes[0], bytes.size());
        return false;
    }
    if (imageFile(p, r.size))
        return loadImage(p, r.size);
    return r.size >= 6 && loadIconFile(p, r.size);
}

static bool looksLikeText(const Byte* p, size_t size)
{
    if (size >= 2 && (readWord(p) == 0xfeff || readWord(p) == 0xfffe))
        return true;
    size_t sample = (std::min)(size, size_t(65536));
    for (size_t i = 0; i < sample; ++i)
        if ((p[i] < 32 && p[i] != '\r' && p[i] != '\n' && p[i] != '\t') || p[i] == 127)
            return false;
    // Leave room for a UTF-8 character split by the preview limit.
    if (sample < size)
        while (sample && (p[sample] & 0xc0) == 0x80)
            --sample;
    return sample && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                         reinterpret_cast<LPCSTR>(p), int(sample), 0, 0) > 0;
}

static void showSelection()
{
    freeImage();
    bool valid = selected >= 0 && size_t(selected) < catalog.items.size();
    EnableWindow(buttons[1], valid);
    EnableWindow(buttons[2], valid);
    EnableWindow(buttons[4], valid);
    EnableWindow(buttons[3], !catalog.items.empty());
    HMENU m = GetMenu(frame);
    EnableMenuItem(m, ID_RAW, MF_BYCOMMAND | (valid ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(m, ID_NATIVE, MF_BYCOMMAND | (valid ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(m, ID_HEX, MF_BYCOMMAND | (valid ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(m, ID_ALL, MF_BYCOMMAND | (catalog.items.empty() ? MF_GRAYED : MF_ENABLED));
    CheckMenuItem(m, ID_HEX, MF_BYCOMMAND | (hexOnly ? MF_CHECKED : MF_UNCHECKED));
    std::wstring output, header = L"Read-only";
    bool         visual = false;
    if (valid)
    {
        const Resource&     r = catalog.items[selected];
        std::wostringstream s;
        s << typeLabel(r.type) << L" / " << keyLabel(r.name) << L" / " << keyLabel(r.language)
          << L"  |  " << r.size << L" bytes";
        header = s.str();
        if (!hexOnly)
        {
            output = textPreview(r, data);
            if (output.empty())
                visual = loadVisual(r);
            if (!visual && output.empty()
                && (r.type == Key(17) || r.type == Key(23) || r.type == Key(24)
                    || looksLikeText(data + r.offset, r.size)))
                output = utfText(data + r.offset, r.size);
        }
        if (!visual && output.empty())
            output = hexPreview(data + r.offset, r.size);
        std::wostringstream st;
        st << catalog.format << L"  |  Offset 0x" << std::hex << r.offset << L"  |  Code page "
           << std::dec << r.codePage << L"  |  " << catalog.items.size() << L" resources";
        say(st.str());
    }
    else
    {
        output = source.empty() ? L"Open a PE, .res, or image file to browse its contents."
                                : L"Select a resource language in the tree.";
        say(source.empty()
                ? L"Ready"
                : catalog.format + L" | " + number(Dword(catalog.items.size())) + L" resources");
    }
    SetWindowTextW(details, header.c_str());
    SetWindowTextW(edit, output.c_str());
    ShowWindow(edit, visual ? SW_HIDE : SW_SHOW);
    ShowWindow(picture, visual ? SW_SHOW : SW_HIDE);
    InvalidateRect(picture, 0, TRUE);
}

static bool openPath(const std::wstring& path)
{
    HANDLE f = CreateFileW(
        path.c_str(), GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (f == INVALID_HANDLE_VALUE)
    {
        alert(L"Could not open the file for reading.");
        return false;
    }
    LARGE_INTEGER size;
    if (!GetFileSizeEx(f, &size) || size.QuadPart <= 0 || size.QuadPart > maxFile)
    {
        CloseHandle(f);
        alert(L"The file is empty or larger than 2 GiB.");
        return false;
    }
    HANDLE      map = CreateFileMappingW(f, 0, PAGE_READONLY, 0, 0, 0);
    const Byte* p = map ? static_cast<const Byte*>(MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0)) : 0;
    if (!p)
    {
        if (map)
            CloseHandle(map);
        CloseHandle(f);
        alert(L"Could not map the file.");
        return false;
    }
    Catalog      next;
    std::wstring error;
    if (!next.parse(p, size_t(size.QuadPart), error))
    {
        size_t length = size_t(size.QuadPart);
        bool isImage = imageFile(p, length);
        bool isIcon = iconFile(p, length);
        if (length > maxImage || (!isImage && !isIcon))
        {
            UnmapViewOfFile(p);
            CloseHandle(map);
            CloseHandle(f);
            alert(error);
            return false;
        }
        Resource standalone;
        standalone.type.named = true;
        standalone.type.text = isIcon ? (readWord(p + 2) == 1 ? L"ICO" : L"CUR") : L"Image";
        standalone.name.named = true;
        standalone.name.text = fileName(path);
        standalone.offset = 0;
        standalone.size = length;
        standalone.codePage = 0;
        next.items.clear();
        next.items.push_back(standalone);
        next.format = standalone.type.text;
    }
    clearFile();
    inputFile = f;
    mapping   = map;
    data      = p;
    catalog.items.swap(next.items);
    catalog.format.swap(next.format);
    source = path;
    SetWindowTextW(frame, (fileName(path) + L" - " + appName).c_str());
    populate();
    showSelection();
    return true;
}

static void openDialog()
{
    wchar_t       path[MAX_PATH] = { 0 };
    OPENFILENAMEW of             = { 0 };
    of.lStructSize               = sizeof(of);
    of.hwndOwner                 = frame;
    of.lpstrFile                 = path;
    of.nMaxFile                  = MAX_PATH;
    of.lpstrTitle                = L"Open Resource File or Image";
    of.lpstrFilter =
        L"Windows resources and images\0*.exe;*.dll;*.sys;*.ocx;*.cpl;*.scr;*.mui;*.res;*.fon;"
        L"*.ico;*.cur;*.bmp;*.png;*.jpg;*.jpeg;*.gif;*.tif;*.tiff\0All files\0*.*\0";
    of.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&of))
        openPath(path);
}

// CREATE_NEW prevents overwriting even via aliases or hard links.
static bool writeNew(const std::wstring& path, const Byte* p, size_t size)
{
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, 0, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, 0);
    if (f == INVALID_HANDLE_VALUE)
        return false;
    bool ok = true;
    while (size)
    {
        DWORD n = DWORD((std::min)(size, size_t(1024 * 1024))), written = 0;
        if (!WriteFile(f, p, n, &written, 0) || written != n)
        {
            ok = false;
            break;
        }
        p += n;
        size -= n;
    }
    if (!CloseHandle(f))
        ok = false;
    if (!ok)
        DeleteFileW(path.c_str());
    return ok;
}

static std::wstring safe(const std::wstring& v)
{
    std::wstring s;
    for (size_t i = 0; i < v.size() && i < 32; ++i)
    {
        wchar_t c = v[i];
        s += ((c >= L'0' && c <= L'9') || (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z')
              || c == L'-' || c == L'_')
                 ? c
                 : L'_';
    }
    return s.empty() ? L"unnamed" : s;
}

static std::wstring stem(size_t i)
{
    const Resource&     r = catalog.items[i];
    std::wostringstream ss;
    ss << L"R" << i + 1 << L"_T" << safe(keyLabel(r.type)) << L"_N" << safe(keyLabel(r.name))
       << L"_L" << safe(keyLabel(r.language));
    return ss.str();
}

static void exportOne(bool native)
{
    if (selected < 0 || size_t(selected) >= catalog.items.size())
        return;
    const Resource& r = catalog.items[selected];
    const Byte*     p = data + r.offset;
    size_t          n = r.size;
    Bytes           converted;
    std::wstring    ext = L".bin";
    if (native)
    {
        std::wstring e = nativeExport(catalog, r, data, converted);
        if (e.empty())
        {
            alert(L"No native export format is available for this resource type. Use Export Raw.");
            return;
        }
        ext = e;
        p   = converted.empty() ? 0 : &converted[0];
        n   = converted.size();
    }
    wchar_t      path[MAX_PATH] = { 0 };
    std::wstring suggested      = stem(selected) + ext;
    lstrcpynW(path, suggested.c_str(), MAX_PATH);
    OPENFILENAMEW of = { 0 };
    of.lStructSize   = sizeof(of);
    of.hwndOwner     = frame;
    of.lpstrFile     = path;
    of.nMaxFile      = MAX_PATH;
    of.lpstrTitle    = native ? L"Export Native Resource" : L"Export Raw Resource";
    of.lpstrFilter   = L"Exported file\0*.*\0";
    of.lpstrDefExt   = ext.c_str() + 1;
    of.Flags         = OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetSaveFileNameW(&of))
    {
        if (writeNew(path, p, n))
            say(L"Export complete: " + std::wstring(path));
        else
            alert(L"Could not write the file. Existing files are never overwritten.");
    }
}

static std::wstring indexField(const std::wstring& v)
{
    std::wstring s;
    for (size_t i = 0; i < v.size(); ++i)
    {
        wchar_t c = v[i];
        if (c == L'\\')
            s += L"\\\\";
        else if (c == L'\t')
            s += L"\\t";
        else if (c == L'\r')
            s += L"\\r";
        else if (c == L'\n')
            s += L"\\n";
        else if (!c)
            s += L"\\0";
        else
            s += c;
    }
    return s;
}

static void exportAll()
{
    if (catalog.items.empty())
        return;
    BROWSEINFOW bi   = { 0 };
    bi.hwndOwner     = frame;
    bi.lpszTitle     = L"Choose the destination folder";
    bi.ulFlags       = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    LPITEMIDLIST pid = SHBrowseForFolderW(&bi);
    if (!pid)
        return;
    wchar_t path[MAX_PATH] = { 0 };
    BOOL    ok             = SHGetPathFromIDListW(pid, path);
    CoTaskMemFree(pid);
    if (!ok)
        return;
    std::wstring base = std::wstring(path) + L"\\GaspardRessource_export", dir;
    for (unsigned i = 0; i < 1000; ++i)
    {
        dir = base + (i ? L"_" + number(i) : L"");
        if (CreateDirectoryW(dir.c_str(), 0))
            break;
        if (GetLastError() != ERROR_ALREADY_EXISTS || i == 999)
        {
            alert(L"Could not create the export folder.");
            return;
        }
    }
    SetCursor(LoadCursor(0, IDC_WAIT));
    std::wostringstream index;
    index << L"fichier_brut\ttype\tnom\tlangue\toctets\tcodepage\tfichier_natif\r\n";
    size_t failures = 0, nativeCount = 0, rawCount = 0;
    for (size_t i = 0; i < catalog.items.size(); ++i)
    {
        const Resource& r    = catalog.items[i];
        std::wstring    name = stem(i), raw = name + L".bin", extra;
        if (!writeNew(dir + L"\\" + raw, data + r.offset, r.size))
        {
            ++failures;
            raw = L"[ECHEC]";
        }
        else
            ++rawCount;
        Bytes        bytes;
        std::wstring ext = nativeExport(catalog, r, data, bytes);
        if (!ext.empty())
        {
            extra = name + ext;
            if (writeNew(dir + L"\\" + extra, bytes.empty() ? 0 : &bytes[0], bytes.size()))
                ++nativeCount;
            else
            {
                ++failures;
                extra = L"[ECHEC]";
            }
        }
        index << raw << L'\t' << indexField(keyLabel(r.type)) << L'\t'
              << indexField(keyLabel(r.name)) << L'\t' << indexField(keyLabel(r.language)) << L'\t'
              << r.size << L'\t' << r.codePage << L'\t' << extra << L"\r\n";
    }
    std::wstring idx = L"\xfeff" + index.str();
    if (!writeNew(dir + L"\\index.tsv",
                  reinterpret_cast<const Byte*>(idx.c_str()),
                  idx.size() * sizeof(wchar_t)))
        ++failures;
    SetCursor(LoadCursor(0, IDC_ARROW));
    std::wstring result = number(Dword(rawCount)) + L" raw resources, "
                          + number(Dword(nativeCount)) + L" native files, "
                          + number(Dword(failures)) + L" errors.\r\n" + dir;
    say(result.substr(0, result.find(L'\r')));
    MessageBoxW(
        frame, result.c_str(), appName, MB_OK | (failures ? MB_ICONWARNING : MB_ICONINFORMATION));
}

static LRESULT CALLBACK pictureProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_PAINT)
    {
        PAINTSTRUCT ps;
        HDC         dc = BeginPaint(hwnd, &ps);
        RECT        r;
        GetClientRect(hwnd, &r);
        FillRect(dc, &r, GetSysColorBrush(COLOR_WINDOW));
        if (image || previewIcon)
        {
            int width = image ? int(image->GetWidth()) : iconSize.cx;
            int height = image ? int(image->GetHeight()) : iconSize.cy;
            double scale = (std::min)(double(r.right - 12) / width,
                                      double(r.bottom - 12) / height);
            scale = (std::min)(scale, 2.0);
            if (scale > 0)
            {
                int w = (std::max)(1, int(width * scale)), h = (std::max)(1, int(height * scale));
                int x = (r.right - w) / 2, y = (r.bottom - h) / 2;
                if (previewIcon)
                    DrawIconEx(dc, x, y, previewIcon, w, h, 0, 0, DI_NORMAL);
                else
                {
                    Gdiplus::Graphics g(dc);
                    g.DrawImage(image, x, y, w, h);
                }
            }
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static HWND child(const wchar_t* cls, const wchar_t* text, DWORD style, DWORD ex, int id)
{
    HWND h = CreateWindowExW(ex,
                             cls,
                             text,
                             WS_CHILD | WS_VISIBLE | style,
                             0,
                             0,
                             0,
                             0,
                             frame,
                             (HMENU) (INT_PTR) id,
                             instance,
                             0);
    SendMessageW(h, WM_SETFONT, (WPARAM) GetStockObject(DEFAULT_GUI_FONT), TRUE);
    return h;
}

static LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
        case WM_CREATE:
        {
            frame      = hwnd;
            HMENU menu = CreateMenu(), file = CreatePopupMenu(), view = CreatePopupMenu(),
                  help = CreatePopupMenu();
            AppendMenuW(file, MF_STRING, ID_OPEN, L"&Open...\tCtrl+O");
            AppendMenuW(file, MF_STRING, ID_RAW, L"Export &Raw...\tCtrl+S");
            AppendMenuW(file, MF_STRING, ID_NATIVE, L"Export &Native...");
            AppendMenuW(file, MF_STRING, ID_ALL, L"Export &All...\tCtrl+E");
            AppendMenuW(file, MF_SEPARATOR, 0, 0);
            AppendMenuW(file, MF_STRING, ID_EXIT, L"E&xit");
            AppendMenuW(view, MF_STRING, ID_HEX, L"&Hexadecimal\tCtrl+H");
            AppendMenuW(help, MF_STRING, ID_ABOUT, L"&About");
            AppendMenuW(menu, MF_POPUP, (UINT_PTR) file, L"&File");
            AppendMenuW(menu, MF_POPUP, (UINT_PTR) view, L"&View");
            AppendMenuW(menu, MF_POPUP, (UINT_PTR) help, L"&Help");
            SetMenu(hwnd, menu);
            const wchar_t* labels[] = {
                L"Open...", L"Export Raw", L"Export Native", L"Export All", L"Hex / Preview"
            };
            const int ids[] = { ID_OPEN, ID_RAW, ID_NATIVE, ID_ALL, ID_HEX };
            for (int i = 0; i < 5; ++i)
                buttons[i] = child(L"BUTTON", labels[i], BS_PUSHBUTTON | WS_TABSTOP, 0, ids[i]);
            tree = child(
                WC_TREEVIEWW,
                L"",
                TVS_HASBUTTONS | TVS_HASLINES | TVS_LINESATROOT | TVS_SHOWSELALWAYS | WS_TABSTOP,
                WS_EX_CLIENTEDGE,
                ID_TREE);
            details = child(L"STATIC", L"", SS_LEFTNOWORDWRAP | SS_NOPREFIX, 0, 0);
            status  = child(L"STATIC", L"", SS_LEFTNOWORDWRAP | SS_NOPREFIX, 0, 0);
            edit    = child(L"EDIT",
                         L"",
                         ES_MULTILINE | ES_READONLY | ES_AUTOHSCROLL | ES_AUTOVSCROLL | WS_VSCROLL
                             | WS_HSCROLL | WS_TABSTOP,
                         WS_EX_CLIENTEDGE,
                         0);
            SendMessageW(edit, EM_SETLIMITTEXT, 1000000, 0);
            fixedFont = CreateFontW(-14,
                                    0,
                                    0,
                                    0,
                                    FW_NORMAL,
                                    FALSE,
                                    FALSE,
                                    FALSE,
                                    DEFAULT_CHARSET,
                                    0,
                                    0,
                                    DEFAULT_QUALITY,
                                    FIXED_PITCH | FF_MODERN,
                                    L"Courier New");
            if (fixedFont)
                SendMessageW(edit, WM_SETFONT, (WPARAM) fixedFont, TRUE);
            picture = child(L"GaspardPicture", L"", 0, WS_EX_CLIENTEDGE, 0);
            if (!tree || !edit || !picture || !details || !status)
                return -1;
            DragAcceptFiles(hwnd, TRUE);
            showSelection();
            return 0;
        }
        case WM_SIZE:
            if (tree)
                layout();
            return 0;
        case WM_GETMINMAXINFO:
        {
            MINMAXINFO* m       = (MINMAXINFO*) lp;
            m->ptMinTrackSize.x = 610;
            m->ptMinTrackSize.y = 320;
            return 0;
        }
        case WM_LBUTTONDOWN:
        {
            int x = short(LOWORD(lp));
            if (abs(x - split) <= 7)
            {
                dragging = true;
                SetCapture(hwnd);
            }
            return 0;
        }
        case WM_MOUSEMOVE:
            if (dragging)
            {
                RECT r;
                GetClientRect(hwnd, &r);
                split = (std::max)(110, (std::min)(int(short(LOWORD(lp))), int(r.right) - 180));
                layout();
            }
            return 0;
        case WM_LBUTTONUP:
            if (dragging)
            {
                dragging = false;
                ReleaseCapture();
            }
            return 0;
        case WM_CAPTURECHANGED:
            dragging = false;
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT)
            {
                POINT p;
                GetCursorPos(&p);
                ScreenToClient(hwnd, &p);
                if (abs(p.x - split) <= 7 && p.y > 39)
                {
                    SetCursor(LoadCursor(0, IDC_SIZEWE));
                    return TRUE;
                }
            }
            break;
        case WM_NOTIFY:
            if (((NMHDR*) lp)->hwndFrom == tree && ((NMHDR*) lp)->code == TVN_SELCHANGEDW)
            {
                NMTREEVIEWW* n = (NMTREEVIEWW*) lp;
                selected       = int(n->itemNew.lParam) - 1;
                showSelection();
            }
            return 0;
        case WM_DROPFILES:
        {
            HDROP   drop = (HDROP) wp;
            wchar_t path[MAX_PATH];
            if (DragQueryFileW(drop, 0, path, MAX_PATH) < MAX_PATH
                && DragQueryFileW(drop, 0, 0, 0) < MAX_PATH)
                openPath(path);
            DragFinish(drop);
            return 0;
        }
        case WM_COMMAND:
            switch (LOWORD(wp))
            {
                case ID_OPEN:
                    openDialog();
                    break;
                case ID_RAW:
                    exportOne(false);
                    break;
                case ID_NATIVE:
                    exportOne(true);
                    break;
                case ID_ALL:
                    exportAll();
                    break;
                case ID_HEX:
                    hexOnly = !hexOnly;
                    showSelection();
                    break;
                case ID_ABOUT:
                    MessageBoxW(hwnd,
                                L"GaspardRessource 1.0\nRead-only Win32 resource explorer.\nPE32 "
                                L"/ PE32+ / Win32 RES.",
                                appName,
                                MB_OK | MB_ICONINFORMATION);
                    break;
                case ID_EXIT:
                    DestroyWindow(hwnd);
                    break;
            }
            return 0;
        case WM_DESTROY:
            clearFile();
            if (fixedFont)
                DeleteObject(fixedFont);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE h, HINSTANCE, LPWSTR, int show)
{
    instance                 = h;
    HRESULT              com = OleInitialize(0);
    INITCOMMONCONTROLSEX cc  = { sizeof(cc), ICC_TREEVIEW_CLASSES };
    InitCommonControlsEx(&cc);
    Gdiplus::GdiplusStartupInput gsi;
    if (Gdiplus::GdiplusStartup(&gdipToken, &gsi, 0) != Gdiplus::Ok)
        gdipToken = 0;
    WNDCLASSW w     = { 0 };
    w.hInstance     = h;
    w.lpfnWndProc   = pictureProc;
    w.lpszClassName = L"GaspardPicture";
    w.hCursor       = LoadCursor(0, IDC_ARROW);
    w.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    RegisterClassW(&w);
    w.lpfnWndProc   = windowProc;
    w.lpszClassName = L"GaspardMain";
    w.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    w.hIcon         = LoadIcon(0, IDI_APPLICATION);
    RegisterClassW(&w);
    HWND hwnd   = CreateWindowW(w.lpszClassName,
                              appName,
                              WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                              CW_USEDEFAULT,
                              CW_USEDEFAULT,
                              960,
                              640,
                              0,
                              0,
                              h,
                              0);
    int  result = 1;
    if (hwnd)
    {
        ShowWindow(hwnd, show);
        UpdateWindow(hwnd);
        int     argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (argv)
        {
            if (argc > 1)
                openPath(argv[1]);
            LocalFree(argv);
        }
        ACCEL  a[]   = { { FVIRTKEY | FCONTROL, 'O', ID_OPEN },
                         { FVIRTKEY | FCONTROL, 'S', ID_RAW },
                         { FVIRTKEY | FCONTROL, 'E', ID_ALL },
                         { FVIRTKEY | FCONTROL, 'H', ID_HEX } };
        HACCEL accel = CreateAcceleratorTableW(a, sizeof(a) / sizeof(a[0]));
        MSG    msg;
        int    ret;
        while ((ret = GetMessageW(&msg, 0, 0, 0)) > 0)
        {
            if (!TranslateAcceleratorW(hwnd, accel, &msg))
            {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
        result = ret == -1 ? 1 : int(msg.wParam);
        if (accel)
            DestroyAcceleratorTable(accel);
    }
    freeImage();
    if (gdipToken)
        Gdiplus::GdiplusShutdown(gdipToken);
    if (SUCCEEDED(com))
        OleUninitialize();
    return result;
}
