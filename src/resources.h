#ifndef GASPARD_RESOURCES_H
#define GASPARD_RESOURCES_H
#include <string>
#include <vector>
#include <stddef.h>

namespace gr
{
    typedef unsigned char     Byte;
    typedef unsigned short    Word;
    typedef unsigned int      Dword;
    typedef std::vector<Byte> Bytes;

    struct Key
    {
        bool         named;
        Dword        id;
        std::wstring text;

        Key(Dword n = 0) : named(false), id(n)
        {
        }

        bool operator<(const Key& k) const;
        bool operator==(const Key& k) const;
    };

    struct Resource
    {
        Key    type, name, language;
        size_t offset, size;
        Dword  codePage;
    };

    struct Catalog
    {
        std::vector<Resource> items;
        std::wstring          format;
        // The caller owns the buffer. Resource offsets refer to that buffer.
        bool parse(const Byte* data, size_t size, std::wstring& error);
    };

    std::wstring number(Dword n);
    std::wstring keyLabel(const Key& k);
    std::wstring typeLabel(const Key& k);
    std::wstring hexPreview(const Byte* data, size_t size);
    std::wstring textPreview(const Resource& r, const Byte* data);
    std::wstring nativeExport(const Catalog& c, const Resource& r, const Byte* data, Bytes& output,
                              size_t maxSize = size_t(-1));
}  // namespace gr
#endif
