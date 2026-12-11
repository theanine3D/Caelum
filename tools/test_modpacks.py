"""Generate private synthetic ZIP fixtures, then run the native modpack tests."""
if __name__ == '__main__':   # refuse to start when the drive is low or temp/ is over budget (tools/space_guard.py)
    import os as _sg_os, sys as _sg_sys
    _sg_sys.path.insert(0, _sg_os.path.dirname(_sg_os.path.abspath(__file__)) if _sg_os.path.basename(_sg_os.path.dirname(_sg_os.path.abspath(__file__))) == 'tools' else _sg_os.path.dirname(_sg_os.path.dirname(_sg_os.path.abspath(__file__))))
    try:
        import space_guard as _sg
    except ImportError:   # the development machine's disk guard; not part of the public repository
        _sg = None
    if _sg:_sg.check()
import pathlib, subprocess, sys, zipfile, struct
root=pathlib.Path(sys.argv[2]);root.mkdir(parents=True,exist_ok=True)
metadata='name=Example & Pack\nauthor=Test author\nwebsite=https://example.test\nversion=1.2\n'
def pack(name, entries):
    with zipfile.ZipFile(root/name,'w',zipfile.ZIP_DEFLATED) as z:
        for path,data in entries:z.writestr(path,data)
pack('good.zip',[('mod.txt',metadata),('nested/character_textures.GVM',b'abc'),('texturepack/sub/tex1_4x4_123456789abcdef0_14.png',b'png'),('texturepack/',b'') ,('empty',b'')])
pack('missing.zip',[('character.GVM',b'abc')])
pack('traversal.zip',[('mod.txt',metadata),('../x',b'abc')])
pack('absolute.zip',[('mod.txt',metadata),('C:\\x',b'abc')])
pack('duplicate.zip',[('mod.txt',metadata),('X',b'a'),('x',b'b')])
pack('badmeta.zip',[('mod.txt','name=Incomplete')])
pack('badregion.zip',[('mod.txt',metadata+'region=garbage')])
pack('region.zip',[('mod.txt',metadata+'region=japan')])
# game= (the Modkit's Episode I&II packs say game=ep12 / ep12plus; Caelum runs Episode III packs only)
pack('ep12game.zip',[('mod.txt',metadata+'game=ep12plus'),('map_ancient03.gvm',b'abc')])
pack('ep3game.zip',[('mod.txt',metadata+'game=EP3'),('x.gvm',b'abc')])
# conflicts (Catalog::conflicts): two packs replacing a file of the same name (any folder, any case); mod.txt never counts
def meta(name):return f'name={name}\nauthor=Test author\nversion=1\n'
pack('first.zip',[('mod.txt',meta('First Pack')),('Scenario/break01_E.bin',b'one'),('only_first.gvm',b'a')])
pack('second.zip',[('mod.txt',meta('Second Pack')),('other/BREAK01_e.bin',b'two'),('only_second.gvm',b'b')])
pack('third.zip',[('mod.txt',meta('Third Pack')),('only_third.gvm',b'c')])
# Editing information belongs to the Modkit, not the game's override/conflict list.
for filename in ('first.zip', 'second.zip', 'third.zip'):
    with zipfile.ZipFile(root/filename, 'a', zipfile.ZIP_DEFLATED) as archive:
        archive.writestr('caelum_modkit_metadata.json', '{"fixture":"' + filename + '"}')
        archive.writestr('caelum_modkit/objects/' + 'a' * 64, b'editing object')
# card packs (mergeable card files, 2026-11-25): different card numbers merge, the same number conflicts
def ccmg(card, text=True):
    record = struct.pack('>I', card) + bytes(0x124)
    out = b'CCMG' + struct.pack('<HHIII', 1, 0, 1, 0, 1 if text else 0) + struct.pack('<HBBBBH', 5, 0, 1, 2, 0, 0) + record
    return out + (struct.pack('<HBB', card, ord('E'), 0) + bytes(0x400) if text else b'')
def alias(card):return f'# new card -> stock card\n{card} 91\n'
pack('cards_a.zip',[('mod.txt',meta('Card Pack A')),('caelum_cards.bin',ccmg(740)),('caelum_card_alias.txt',alias(740)),('caelum_cardtex_4157.gvm',b'a')])
pack('cards_b.zip',[('mod.txt',meta('Card Pack B')),('caelum_cards.bin',ccmg(742)),('caelum_card_alias.txt',alias(742)),('caelum_cardtex_4159.gvm',b'b')])
pack('cards_c.zip',[('mod.txt',meta('Card Pack C')),('caelum_cards.bin',ccmg(740)),('caelum_card_alias.txt',alias(740)),('caelum_cardtex_4157.gvm',b'c')])
pack('nul.zip',[('mod.txt',metadata+'\0')])
good=(root/'good.zip').read_bytes();(root/'corrupt.zip').write_bytes(b'not a zip')
(root/'truncated.zip').write_bytes(good[:-7])
def mutate(name,fn):
    b=bytearray(good);fn(b);(root/name).write_bytes(b)
central=good.index(b'PK\x01\x02')
mutate('crc.zip',lambda b:struct.pack_into('<I',b,central+16,0))
mutate('encrypted.zip',lambda b:struct.pack_into('<H',b,central+8,1))
mutate('symlink.zip',lambda b:struct.pack_into('<I',b,central+38,0o120777<<16))
mutate('localname.zip',lambda b:b.__setitem__(30,ord('X')))
subprocess.run([sys.argv[1],str(root)],check=True)
