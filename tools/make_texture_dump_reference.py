"""Extract the supplied Dolphin decoder/naming bodies unchanged for a native comparison.

Only environment shims are supplied; no decoder or naming algorithm is reimplemented.
Output is a generated build artifact, not another checked-in copy of Dolphin.
"""
from pathlib import Path
import re
import sys

def function(text, signature):
    start = text.index(signature)
    body = text.index('{', start)
    depth = 1
    end = body + 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]

def main():
    root, output = map(Path, sys.argv[1:])
    src = root / 'Source/Core/VideoCommon'
    read = lambda name: (src / name).read_text(encoding='utf-8')
    clean = lambda text: re.sub(r'^\s*#(?:include|pragma).*$', '', text, flags=re.M)
    header = read('TextureDecoder.h')
    parts = ['''// Generated from the local Dolphin source. GPL-2.0-or-later.
#include <span>
#include <optional>
#include <cassert>
#include <xxhash.h>
namespace dolphin_reference {
using u8=uint8_t; using u16=uint16_t; using u32=uint32_t; using u64=uint64_t;
namespace Common { inline u16 swap16(u16 x){return u16((x>>8)|(x<<8));} }
inline void TexDecoder_DecodeXFB(u8*,const u8*,int,int,int){throw std::runtime_error("XFB is outside the GX texture dump scope");}
#define DEBUG_ASSERT(x) assert(x)
''']
    for enum in ('TextureFormat', 'TLUTFormat'):
        parts.append(function(header, 'enum class ' + enum) + ';')
    parts += [clean(read('LookUpTables.h')), clean(read('TextureDecoder_Util.h')),
              clean(read('TextureDecoder_Generic.cpp'))]
    parts.append('''
struct TextureInfo {
  struct NameDetails {std::string base_name,texture_name,tlut_name,format_name;std::string GetFullName() const;};
  std::span<const u8> m_data,m_tlut_data;
  std::optional<u32> m_palette_size;
  u32 m_raw_width{},m_raw_height{},m_texture_size{};
  bool m_mipmaps_enabled{};
  TextureFormat m_texture_format{};
  static constexpr std::string_view format_prefix="tex1_";
  bool IsDataValid() const {return true;}
  NameDetails CalculateTextureName() const;
};
''')
    names = read('TextureInfo.cpp')
    parts += [function(names, 'std::string TextureInfo::NameDetails::GetFullName() const'),
              function(names, 'TextureInfo::NameDetails TextureInfo::CalculateTextureName() const'),
              '#undef DEBUG_ASSERT\n} // namespace dolphin_reference\n']
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text('\n'.join(parts), encoding='utf-8')

if __name__ == '__main__':
    main()
