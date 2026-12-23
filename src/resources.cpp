#include "resources.h"
#include <sstream>
#include <iomanip>
#include <stdexcept>
#include <algorithm>
#include <limits.h>

namespace gr {
bool Key::operator<(const Key& k) const {
    if (named != k.named) return named < k.named;
    return named ? text < k.text : id < k.id;
}
bool Key::operator==(const Key& k) const {
    return named == k.named && (named ? text == k.text : id == k.id);
}
std::wstring number(Dword n) { std::wostringstream s; s << n; return s.str(); }
std::wstring keyLabel(const Key& k) { return k.named ? L"\"" + k.text + L"\"" : L"#" + number(k.id); }
std::wstring typeLabel(const Key& k) {
    if (k.named) return keyLabel(k);
    const wchar_t* t = 0;
    switch(k.id) {
    case 1:t=L"CURSOR";break; case 2:t=L"BITMAP";break; case 3:t=L"ICON";break;
    case 4:t=L"MENU";break; case 5:t=L"DIALOG";break; case 6:t=L"STRING";break;
    case 7:t=L"FONTDIR";break; case 8:t=L"FONT";break; case 9:t=L"ACCELERATOR";break;
    case 10:t=L"RCDATA";break; case 11:t=L"MESSAGETABLE";break; case 12:t=L"GROUP_CURSOR";break;
    case 14:t=L"GROUP_ICON";break; case 16:t=L"VERSION";break; case 17:t=L"DLGINCLUDE";break;
    case 19:t=L"PLUGPLAY";break; case 20:t=L"VXD";break; case 21:t=L"ANICURSOR";break;
    case 22:t=L"ANIICON";break; case 23:t=L"HTML";break; case 24:t=L"MANIFEST";break;
    }
    return t ? std::wstring(t) + L" (" + keyLabel(k) + L")" : keyLabel(k);
}
static void require(bool b) { if (!b) throw std::runtime_error("Invalid resource structure"); }
class Reader {
public:
    const Byte* p; size_t n;
    Reader(const Byte* p_,size_t n_) : p(p_),n(n_) {}
    void check(size_t o,size_t s) const { require(o<=n && s<=n-o); }
    Word w(size_t o) const { check(o,2); return Word(p[o] | (Word(p[o+1])<<8)); }
    Dword d(size_t o) const { check(o,4); return Dword(w(o)) | (Dword(w(o+2))<<16); }
    Reader slice(size_t o,size_t s) const { check(o,s); return Reader(p+o,s); }
};
struct Section { Dword va, raw, size; };
class PE {
    Reader f, dir;
    std::vector<Section> sections;
    size_t visits;
    Catalog& cat;
    size_t rva(Dword addr, Dword len) {
        for(size_t i=0;i<sections.size();++i) {
            const Section& s=sections[i];
            if(addr>=s.va && addr-s.va<=s.size && len<=s.size-(addr-s.va)) {
                size_t delta=addr-s.va;
                f.check(s.raw,delta);
                f.check(size_t(s.raw)+delta,len);
                return size_t(s.raw)+delta;
            }
        }
        throw std::runtime_error("Resource RVA outside file-backed sections");
    }
    Key key(Dword n) {
        if(!(n&0x80000000u)) return Key(n);
        size_t o=n&0x7fffffffu;
        Word len=dir.w(o);
        dir.check(o+2,size_t(len)*2);
        Key k; k.named=true;
        for(size_t i=0;i<len;++i) k.text+=wchar_t(dir.w(o+2+i*2));
        return k;
    }
    void walk(size_t off,unsigned level,Resource path) {
        require(level<3);
        dir.check(off,16);
        size_t count=size_t(dir.w(off+12))+dir.w(off+14);
        dir.check(off+16,count*8);
        for(size_t i=0;i<count;++i) {
            require(++visits<=1000000);
            size_t e=off+16+i*8;
            Key k=key(dir.d(e)); Dword target=dir.d(e+4);
            Resource next=path;
            if(level==0) next.type=k; else if(level==1) next.name=k; else next.language=k;
            if(level<2) {
                require((target&0x80000000u)!=0);
                walk(target&0x7fffffffu,level+1,next);
            } else {
                require(!(target&0x80000000u));
                dir.check(target,16);
                Dword addr=dir.d(target), len=dir.d(target+4);
                next.offset = len ? rva(addr,len) : 0;
                next.size=len; next.codePage=dir.d(target+8);
                cat.items.push_back(next);
            }
        }
    }
public:
    PE(Reader f_,Catalog& c):f(f_),dir(0,0),visits(0),cat(c) {}
    void parse() {
        size_t pe=f.d(0x3c); f.check(pe,24);
        require(f.d(pe)==0x4550);
        size_t ns=f.w(pe+6), opt=pe+24, os=f.w(pe+20);
        Reader h=f.slice(opt,os);
        Word magic=h.w(0); size_t dd;
        if(magic==0x10b) { dd=96;cat.format=L"PE32"; }
        else {require(magic==0x20b);dd=112;cat.format=L"PE32+";}
        size_t sec=opt+os; f.check(sec,ns*40);
        for(size_t i=0;i<ns;++i) {
            size_t o=sec+i*40; Section s;
            s.va=f.d(o+12); s.size=f.d(o+16); s.raw=f.d(o+20);
            sections.push_back(s);
        }
        // Headers may also contain file-backed resource data.
        Section headers={0,0,h.d(60)}; sections.push_back(headers);
        if(h.d(dd-4)<3) return;
        Dword addr=h.d(dd+16), len=h.d(dd+20);
        if(!addr || !len) return;
        dir=f.slice(rva(addr,len),len);
        Resource root; root.offset=root.size=root.codePage=0;
        walk(0,0,root);
    }
};
static Key resKey(const Reader& h,size_t& pos) {
    Word w=h.w(pos); pos+=2;
    if(w==0xffff) {Key k(h.w(pos));pos+=2;return k;}
    Key k; k.named=true;
    while(w) {k.text+=wchar_t(w);w=h.w(pos);pos+=2;}
    return k;
}
static size_t align4(size_t n) {
    require(n<=size_t(-1)-3);
    return (n+3)&~size_t(3);
}
static void parseRes(Reader f,Catalog& c) {
    // Win32 .res begins with a zero-length, type/name #0 marker.
    require(f.d(0)==0 && f.d(4)==32 && f.d(8)==0xffff && f.d(12)==0xffff);
    f.check(0,32); c.format=L"RES Win32";
    size_t o=32;
    while(o<f.n) {
        require(c.items.size()<1000000);
        Dword len=f.d(o), hs=f.d(o+4); require(hs>=24 && hs%4==0);
        Reader h=f.slice(o,hs); size_t p=8;
        Resource r; r.type=resKey(h,p);r.name=resKey(h,p);p=align4(p);
        h.check(p,16);r.language=Key(h.w(p+6));r.codePage=0;
        r.offset=o+hs;r.size=len;f.check(r.offset,r.size);
        c.items.push_back(r);
        size_t end=r.offset+r.size;
        if(end==f.n) break;
        o=align4(end);require(o<=f.n);
    }
}
bool Catalog::parse(const Byte* data,size_t size,std::wstring& error) {
    items.clear();format.clear();error.clear();
    try {
        Reader f(data,size);
        if(f.w(0)==0x5a4d) {PE pe(f,*this);pe.parse();}
        else parseRes(f,*this);
        return true;
    } catch(const std::exception&) {
        items.clear();format.clear();error=L"Format non pris en charge ou ressources endommagees.";
        return false;
    }
}
std::wstring hexPreview(const Byte* data,size_t size) {
    const size_t limit=65536, n=(std::min)(limit,size);
    std::wostringstream s; s<<std::hex<<std::uppercase<<std::setfill(L'0');
    for(size_t i=0;i<n;i+=16) {
        s<<std::setw(8)<<i<<L"  ";
        for(size_t j=0;j<16;++j) {
            if(i+j<n) s<<std::setw(2)<<unsigned(data[i+j])<<L" ";
            else s<<L"   ";
        }
        s<<L" ";
        for(size_t j=0;j<16&&i+j<n;++j) {
            Byte b=data[i+j];s<<wchar_t(b>=32&&b<127?b:'.');
        }
        s<<L"\r\n";
    }
    if(n<size) s<<L"\r\n[Apercu limite a 64 Kio ; export integral.]";
    return s.str();
}
static std::wstring escaped(const std::wstring& in) {
    std::wstring out;
    for(size_t i=0;i<in.size();++i) {
        wchar_t x=in[i];
        if(x==0) out+=L"\\0";else if(x==L'\r') out+=L"\\r";
        else if(x==L'\n') out+=L"\\n"; else out+=x;
    }
    return out;
}
static void versionNode(const Reader& b,size_t start,size_t end,unsigned depth,std::wostringstream& s) {
    require(depth<8);
    b.check(start,6);
    Word len=b.w(start), valueLen=b.w(start+2), type=b.w(start+4);
    require(len>=6 && start<=end && len<=end-start);
    size_t limit=start+len,p=start+6;
    std::wstring name;
    for(;;) {
        require(p<=limit && limit-p>=2);
        Word w=b.w(p);p+=2;if(!w)break;name+=wchar_t(w);
    }
    p=align4(p);size_t bytes=type?size_t(valueLen)*2:valueLen;
    require(p<=limit && bytes<=limit-p);
    s<<std::wstring(depth*2,L' ')<<escaped(name);
    if(type==1 && bytes) {
        std::wstring value;
        for(size_t i=0;i<bytes;i+=2) {Word w=b.w(p+i);if(w)value+=wchar_t(w);}
        s<<L" = "<<escaped(value);
    } else if(name==L"VS_VERSION_INFO" && bytes>=52 && b.d(p)==0xfeef04bd) {
        Dword ms=b.d(p+8),ls=b.d(p+12);
        s<<L" : "<<(ms>>16)<<L"."<<(ms&0xffff)<<L"."<<(ls>>16)<<L"."<<(ls&0xffff);
    }
    s<<L"\r\n";
    p=align4(p+bytes);
    while(p<limit && limit-p>=6 && b.w(p)) {
        Word child=b.w(p);versionNode(b,p,limit,depth+1,s);
        p=align4(p+child);
    }
}
std::wstring textPreview(const Resource& r,const Byte* data) {
    if(r.type.named || (r.type.id!=6 && r.type.id!=16)) return L"";
    Reader b(data+r.offset,r.size);
    try {
        size_t p=0;std::wostringstream s;
        if(r.type.id==16) {versionNode(b,0,b.n,0,s);return s.str();}
        for(unsigned i=0;i<16;++i) {
            Word n=b.w(p);p+=2;b.check(p,size_t(n)*2);
            std::wstring value;
            for(unsigned j=0;j<n;++j) value+=wchar_t(b.w(p+j*2));
            p+=size_t(n)*2;
            if(n) s<<(r.name.named || !r.name.id || r.name.id>0x10000000u ? i : (r.name.id-1)*16+i)
                   <<L" : "<<escaped(value)<<L"\r\n";
        }
        return s.str().empty()?L"(Bloc de chaines vide)":s.str();
    } catch(const std::exception&) { return r.type.id==6 ? L"Bloc STRING invalide." : L"Bloc VERSION invalide."; }
}
static void put16(Bytes& b,Word v) {b.push_back(Byte(v));b.push_back(Byte(v>>8));}
static void put32(Bytes& b,Dword v) {put16(b,Word(v));put16(b,Word(v>>16));}
static const Resource* component(const Catalog& c,Dword type,Word id,const Key& lang) {
    const Resource* neutral=0;const Resource* any=0;
    for(size_t i=0;i<c.items.size();++i) {
        const Resource& r=c.items[i];
        if(r.type==Key(type)&&r.name==Key(id)) {
            if(r.language==lang) return &r;
            if(!r.language.named && r.language.id==0) neutral=&r;
            if(!any) any=&r;
        }
    }
    return neutral?neutral:any;
}
std::wstring nativeExport(const Catalog& c,const Resource& r,const Byte* data,Bytes& out) {
    out.clear();Reader b(data+r.offset,r.size);
    try {
        if(!r.type.named && (r.type.id==6 || r.type.id==16)) {
            std::wstring value=textPreview(r,data);
            put16(out,0xfeff);
            for(size_t i=0;i<value.size();++i) put16(out,Word(value[i]));
            return L".txt";
        }
        if(!r.type.named && r.type.id==2) {
            Dword h=b.d(0), colors=0, mask=0;Word bits;
            if(h==12) { b.check(0,12);bits=b.w(10);if(bits<=8) colors=1u<<bits; }
            else {
                require(h==40||h==52||h==56||h==108||h==124);
                b.check(0,h);bits=b.w(14);colors=b.d(32);
                if(!colors&&bits<=8) colors=1u<<bits;
                if(h==40 && b.d(16)==3) mask=12;
                if(h==40 && b.d(16)==6) mask=16;
            }
            size_t stride=h==12?3:4;
            require(h<=b.n && mask<=b.n-h && colors<=(b.n-h-mask)/stride);
            require(b.n<=0xffffffffu-14);
            put16(out,0x4d42);put32(out,Dword(b.n)+14);put32(out,0);
            put32(out,14+h+mask+colors*Dword(stride));
            out.insert(out.end(),b.p,b.p+b.n);return L".bmp";
        }
        if(!r.type.named && (r.type.id==14||r.type.id==12)) {
            bool cursor=r.type.id==12;Word kind=cursor?2:1;
            require(b.w(0)==0 && b.w(2)==kind);
            size_t count=b.w(4);require(count>0);b.check(6,count*14);
            std::vector<const Resource*> parts;
            put16(out,0);put16(out,kind);put16(out,Word(count));
            Dword pos=Dword(6+count*16);
            for(size_t i=0;i<count;++i) {
                size_t e=6+i*14;
                const Resource* part=component(c,cursor?1:3,b.w(e+12),r.language);
                require(part!=0);parts.push_back(part);
                Reader image(data+part->offset,part->size);
                Dword length;
                if(cursor) {
                    require(image.n>=4 && image.n<=0xffffffffu);
                    Word width=b.w(e),height=b.w(e+2);
                    require(width>0&&width<=256&&height>0&&height%2==0&&height/2<=256);
                    out.push_back(Byte(width));out.push_back(Byte(height/2));
                    put16(out,0);put16(out,image.w(0));put16(out,image.w(2));
                    length=Dword(image.n-4);
                } else {
                    require(image.n<=0xffffffffu);
                    out.insert(out.end(),b.p+e,b.p+e+8);length=Dword(image.n);
                }
                require(length<=0xffffffffu-pos);
                put32(out,length);put32(out,pos);pos+=length;
            }
            for(size_t i=0;i<parts.size();++i) {
                const Resource& part=*parts[i];
                out.insert(out.end(),data+part.offset+(cursor?4:0),data+part.offset+part.size);
            }
            return cursor?L".cur":L".ico";
        }
        // Recognize embedded standard image/file signatures without altering bytes.
        const wchar_t* ext=0;
        if(b.n>=8 && b.d(0)==0x474e5089 && b.d(4)==0x0a1a0a0d) ext=L".png";
        else if(b.n>=3&&b.p[0]==0xff&&b.p[1]==0xd8&&b.p[2]==0xff) ext=L".jpg";
        else if(b.n>=6&&b.d(0)==0x38464947&&(b.w(4)==0x6137||b.w(4)==0x6139)) ext=L".gif";
        else if(b.n>=14&&b.w(0)==0x4d42) ext=L".bmp";
        else if(!r.type.named && r.type.id==24) ext=L".manifest";
        else if(!r.type.named && r.type.id==23) ext=L".html";
        else if(!r.type.named && (r.type.id==21||r.type.id==22)) ext=L".ani";
        if(ext) {out.assign(b.p,b.p+b.n);return ext;}
    } catch(const std::exception&) {out.clear();}
    return L"";
}
}
