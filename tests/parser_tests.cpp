#include "resources.h"
#include <iostream>
#include <cstdlib>
using namespace gr;

static void check(bool b, const char* msg)
{
    if (!b)
    {
        std::cerr << "FAIL: " << msg << "\n";
        std::exit(1);
    }
}

static void w(Bytes& b, size_t p, Word v)
{
    b[p]     = Byte(v);
    b[p + 1] = Byte(v >> 8);
}

static void d(Bytes& b, size_t p, Dword v)
{
    w(b, p, Word(v));
    w(b, p + 2, Word(v >> 16));
}

static Bytes pe(bool plus)
{
    Bytes b(1024, 0);
    w(b, 0, 0x5a4d);
    d(b, 0x3c, 0x80);
    d(b, 0x80, 0x4550);
    w(b, 0x86, 1);
    size_t opt = 0x98, os = plus ? 240 : 224, dd = plus ? 112 : 96;
    w(b, 0x94, Word(os));
    w(b, opt, plus ? 0x20b : 0x10b);
    d(b, opt + 60, 512);
    d(b, opt + dd - 4, 16);
    d(b, opt + dd + 16, 0x1000);
    d(b, opt + dd + 20, 0x100);
    size_t section = opt + os;
    d(b, section + 12, 0x1000);
    d(b, section + 16, 512);
    d(b, section + 20, 512);
    size_t r = 512;
    w(b, r + 14, 1);
    d(b, r + 16, 10);
    d(b, r + 20, 0x80000018);
    w(b, r + 24 + 12, 1);
    d(b, r + 40, 0x80000088);
    d(b, r + 44, 0x80000030);
    w(b, r + 48 + 14, 2);
    d(b, r + 64, 1033);
    d(b, r + 68, 80);
    d(b, r + 72, 1036);
    d(b, r + 76, 96);
    d(b, r + 80, 0x1100);
    d(b, r + 84, 3);
    d(b, r + 88, 1252);
    d(b, r + 96, 0x1104);
    d(b, r + 100, 2);
    w(b, r + 136, 3);
    w(b, r + 138, L'A');
    w(b, r + 140, L'B');
    w(b, r + 142, L'C');
    b[768] = 1;
    b[769] = 2;
    b[770] = 3;
    b[772] = 8;
    b[773] = 9;
    return b;
}

static Bytes res()
{
    Bytes b(68, 0);
    d(b, 4, 32);
    d(b, 8, 0xffff);
    d(b, 12, 0xffff);
    d(b, 32, 3);
    d(b, 36, 32);
    w(b, 40, 0xffff);
    w(b, 42, 10);
    w(b, 44, 0xffff);
    w(b, 46, 7);
    w(b, 54, 1036);
    b[64] = 1;
    b[65] = 2;
    b[66] = 3;
    return b;
}

int main()
{
    Catalog      c;
    std::wstring e;
    for (int i = 0; i < 2; ++i)
    {
        Bytes b = pe(i != 0);
        check(c.parse(&b[0], b.size(), e), "PE parse");
        check(c.format == (i ? L"PE32+" : L"PE32"), "PE format");
        check(c.items.size() == 2, "PE languages");
        check(c.items[0].name.named && c.items[0].name.text == L"ABC", "Unicode name");
        check(c.items[0].offset == 768 && c.items[0].size == 3 && c.items[0].codePage == 1252,
              "PE payload");
        check(c.items[1].language.id == 1036, "second language");
        d(b, 512 + 84, 0xffffffffu);
        check(!c.parse(&b[0], b.size(), e) && c.items.empty(), "invalid data range");
        b = pe(i != 0);
        d(b, 512 + 20, 0x80000000u);
        check(!c.parse(&b[0], b.size(), e), "invalid hierarchy");
        b = pe(i != 0);
        for (size_t n = 1; n < 512; ++n)
            check(!c.parse(&b[0], n, e), "truncated PE");
    }
    Bytes b = res();
    check(c.parse(&b[0], b.size(), e), "RES parse");
    check(c.items.size() == 1 && c.items[0].type.id == 10 && c.items[0].name.id == 7
              && c.items[0].language.id == 1036 && c.items[0].offset == 64,
          "RES header");
    d(b, 36, 0xfffffffcu);
    check(!c.parse(&b[0], b.size(), e), "RES huge header");
    b = res();
    check(!c.parse(&b[0], 66, e), "RES truncated data");
    Resource r;
    r.type     = Key(6);
    r.name     = Key(2);
    r.offset   = 0;
    r.size     = 34;
    r.codePage = 0;
    b.assign(34, 0);
    w(b, 0, 1);
    w(b, 2, L'X');
    check(textPreview(r, &b[0]).find(L"16 : X") != std::wstring::npos, "string table");
    r.type = Key(4);
    r.size = 12;
    b.assign(r.size, 0);
    w(b, 4, 0x80);
    w(b, 6, 42);
    w(b, 8, L'M');
    check(textPreview(r, &b[0]) == L"M  #42\r\n", "menu preview");
    --r.size;
    check(textPreview(r, &b[0]).empty(), "truncated menu preview");
    r.type = Key(5);
    r.size = 26;
    b.assign(r.size, 0);
    w(b, 22, L'D');
    check(textPreview(r, &b[0]) == L"Dialog  D\r\n", "dialog preview");
    r.type = Key(9);
    r.size = 8;
    b.assign(r.size, 0);
    w(b, 0, 0x8d);
    w(b, 2, L'O');
    w(b, 4, 101);
    check(textPreview(r, &b[0]) == L"Ctrl+Shift+O  #101\r\n", "accelerator preview");
    r.type = Key(2);
    r.size = 44;
    b.assign(44, 0);
    d(b, 0, 40);
    d(b, 4, 1);
    d(b, 8, 1);
    w(b, 12, 1);
    w(b, 14, 24);
    Bytes out;
    check(nativeExport(c, r, &b[0], out) == L".bmp" && out.size() == 58 && out[0] == 'B'
              && out[1] == 'M' && out[10] == 54,
          "BMP export");
    r.type     = Key(14);
    r.name     = Key(1);
    r.language = Key(1033);
    r.size     = 20;
    b.assign(24, 0);
    w(b, 2, 1);
    w(b, 4, 1);
    b[6] = 16;
    b[7] = 16;
    w(b, 10, 1);
    w(b, 12, 32);
    d(b, 14, 4);
    w(b, 18, 7);
    Resource part = r;
    part.type     = Key(3);
    part.name     = Key(7);
    part.offset   = 20;
    part.size     = 4;
    c.items.clear();
    c.items.push_back(part);
    check(nativeExport(c, r, &b[0], out) == L".ico" && out.size() == 26 && out[18] == 22,
          "ICO group");
    check(nativeExport(c, r, &b[0], out, 25).empty() && out.empty(), "ICO preview size limit");
    c.items.clear();
    check(nativeExport(c, r, &b[0], out).empty(), "missing icon component");
    check(!hexPreview(&b[0], b.size()).empty(), "hex");
    std::cout << "All resource parser tests passed.\n";
}
