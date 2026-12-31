"""Minimal ELF32 little-endian reader for libKaeruMain.so (ARM, ET_DYN).

Only what the lifter needs: sections, segments, dynamic symbols, relocations.
No third-party dependencies.
"""
import struct
from dataclasses import dataclass, field


@dataclass
class Section:
    name: str
    type: int
    flags: int
    addr: int
    offset: int
    size: int
    link: int
    info: int
    entsize: int


@dataclass
class Segment:
    type: int
    offset: int
    vaddr: int
    filesz: int
    memsz: int
    flags: int


@dataclass
class Symbol:
    name: str
    value: int
    size: int
    bind: int
    type: int
    shndx: int

    @property
    def is_func(self):
        return self.type == 2

    @property
    def is_thumb(self):
        return bool(self.value & 1)

    @property
    def addr(self):
        return self.value & ~1


@dataclass
class Reloc:
    offset: int
    type: int
    sym: int  # index into dynsym


R_ARM_ABS32 = 2
R_ARM_REL32 = 3
R_ARM_GLOB_DAT = 21
R_ARM_JUMP_SLOT = 22
R_ARM_RELATIVE = 23


class Elf32:
    def __init__(self, path):
        with open(path, "rb") as f:
            self.data = f.read()
        d = self.data
        assert d[:4] == b"\x7fELF" and d[4] == 1 and d[5] == 1, "not ELF32 LE"
        (self.e_type, self.e_machine, _, self.e_entry, self.e_phoff, self.e_shoff,
         self.e_flags, _, self.e_phentsize, self.e_phnum, self.e_shentsize,
         self.e_shnum, self.e_shstrndx) = struct.unpack_from("<HHIIIIIHHHHHH", d, 16)
        self.sections = []
        for i in range(self.e_shnum):
            f = struct.unpack_from("<IIIIIIIIII", d, self.e_shoff + i * self.e_shentsize)
            self.sections.append(Section("", f[1], f[2], f[3], f[4], f[5], f[6], f[7], f[9]))
        shstr = self.sections[self.e_shstrndx]
        for s, i in zip(self.sections, range(self.e_shnum)):
            nameoff = struct.unpack_from("<I", d, self.e_shoff + i * self.e_shentsize)[0]
            s.name = self._cstr(shstr.offset + nameoff)
        self.segments = []
        for i in range(self.e_phnum):
            f = struct.unpack_from("<IIIIIIII", d, self.e_phoff + i * self.e_phentsize)
            self.segments.append(Segment(f[0], f[1], f[2], f[4], f[5], f[6]))
        self.dynsym = self._read_syms(".dynsym", ".dynstr")
        self.symtab = self._read_syms(".symtab", ".strtab") if self.section(".symtab") else []
        self.relocs = []
        for name in (".rel.dyn", ".rel.plt"):
            s = self.section(name)
            if not s:
                continue
            for off in range(s.offset, s.offset + s.size, 8):
                r_off, r_info = struct.unpack_from("<II", d, off)
                self.relocs.append(Reloc(r_off, r_info & 0xFF, r_info >> 8))

    def _cstr(self, off):
        end = self.data.index(b"\0", off)
        return self.data[off:end].decode("latin-1")

    def section(self, name):
        for s in self.sections:
            if s.name == name:
                return s
        return None

    def _read_syms(self, symname, strname):
        s = self.section(symname)
        st = self.section(strname)
        if not s or not st:
            return []
        out = []
        for off in range(s.offset, s.offset + s.size, 16):
            n, v, sz, info, _, shndx = struct.unpack_from("<IIIBBH", self.data, off)
            out.append(Symbol(self._cstr(st.offset + n), v, sz, info >> 4, info & 0xF, shndx))
        return out

    def vaddr_to_off(self, va):
        for seg in self.segments:
            if seg.type == 1 and seg.vaddr <= va < seg.vaddr + seg.filesz:
                return seg.offset + (va - seg.vaddr)
        return None

    def read(self, va, n):
        off = self.vaddr_to_off(va)
        return self.data[off:off + n]

    def u32(self, va):
        return struct.unpack("<I", self.read(va, 4))[0]

    def functions(self):
        """Defined function symbols, de-duplicated by address, sorted."""
        seen = {}
        for s in self.dynsym + self.symtab:
            if s.is_func and s.shndx != 0 and s.value != 0:
                seen.setdefault(s.value, s)
        return sorted(seen.values(), key=lambda s: s.addr)

    def imports(self):
        return [s for s in self.dynsym if s.shndx == 0 and s.name]
