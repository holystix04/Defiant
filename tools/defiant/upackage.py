"""Read Unreal packages (.u) far enough to list their classes and what the
script compiler's C++ header shows of them: properties, functions, structs,
enums and constants (tools/gen_classes is the user). Package
version 64 and later.

Script bytecode is walked only to find where it ends; default properties
are skipped.
"""

from __future__ import annotations

import struct
from dataclasses import dataclass, field
from pathlib import Path

SIGNATURE = 0x9E2A83C1

RF_NATIVE = 0x04000000

CPF_NET = 0x20
CPF_PARM = 0x80
CPF_OUT_PARM = 0x100
CPF_RETURN_PARM = 0x400

FUNC_NET = 0x40
FUNC_NATIVE = 0x400
FUNC_EVENT = 0x800

CLASS_ABSTRACT = 0x0001
CLASS_CONFIG = 0x0004
CLASS_TRANSIENT = 0x0008
CLASS_LOCALIZED = 0x0020
CLASS_SAFE_REPLACE = 0x0040
CLASS_NO_EXPORT = 0x0100
CLASS_PER_OBJECT_CONFIG = 0x0400
CLASS_NATIVE_REPLICATION = 0x0800


class Reader:
    def __init__(self, data: bytes, pos: int = 0):
        self.data, self.pos = data, pos

    def u8(self) -> int:
        v = self.data[self.pos]
        self.pos += 1
        return v

    def u16(self) -> int:
        v = struct.unpack_from("<H", self.data, self.pos)[0]
        self.pos += 2
        return v

    def u32(self) -> int:
        v = struct.unpack_from("<I", self.data, self.pos)[0]
        self.pos += 4
        return v

    def i32(self) -> int:
        v = struct.unpack_from("<i", self.data, self.pos)[0]
        self.pos += 4
        return v

    def index(self) -> int:
        """FCompactIndex."""
        b = self.u8()
        neg, v = b & 0x80, b & 0x3F
        if b & 0x40:
            shift = 6
            while True:
                b = self.u8()
                v |= (b & 0x7F) << shift
                shift += 7
                if not b & 0x80:
                    break
        return -v if neg else v

    def string(self) -> str:
        """FString, 8-bit: length with the terminator, then the characters."""
        n = self.index()
        s = self.data[self.pos:self.pos + max(n - 1, 0)].decode("latin-1")
        self.pos += n
        return s


@dataclass
class Export:
    index: int  # 1-based object reference
    class_ref: int
    super_ref: int
    outer_ref: int
    name: str
    flags: int
    size: int
    offset: int


@dataclass
class Property:
    name: str
    kind: str  # class name without "Property"
    array_dim: int
    flags: int
    category: str
    target: str | None = None  # enum, struct, class or inner property
    next_ref: int = 0
    target_ref: int = 0
    inner: "Property | None" = None  # an array's element


@dataclass
class Enum:
    name: str
    names: list[str]


@dataclass
class Const:
    name: str
    value: str


@dataclass
class Function:
    name: str
    flags: int
    native: int
    properties: list[Property]
    super_ref: int = 0  # the function it overrides

    @property
    def parms(self) -> list[Property]:
        return [p for p in self.properties if p.flags & CPF_PARM and not p.flags & CPF_RETURN_PARM]

    @property
    def result(self) -> Property | None:
        return next((p for p in self.properties if p.flags & CPF_RETURN_PARM), None)


@dataclass
class Struct:
    name: str
    super_name: str | None
    properties: list[Property]
    native: bool = False


@dataclass
class Class:
    name: str
    super_name: str | None
    super_package: str | None
    flags: int
    within: str | None
    config: str
    native: bool
    fields: list[Property | Enum | Const | Function | Struct]  # in field-list order


@dataclass
class _StructHeader:
    """UField and UStruct, as stored."""
    super_ref: int
    next_ref: int
    children: int
    end: int  # file offset after the script


@dataclass
class Package:
    path: Path
    version: int
    names: list[str]
    imports: list[tuple[str, str, int, str]]  # class package, class, outer, name
    exports: list[Export] = field(default_factory=list)
    data: bytes = b""

    def ref_name(self, ref: int) -> str | None:
        if ref > 0:
            return self.exports[ref - 1].name
        if ref < 0:
            return self.imports[-ref - 1][3]
        return None

    def ref_class(self, ref: int) -> str:
        if ref > 0:
            return self.ref_name(self.exports[ref - 1].class_ref) or "Class"
        if ref < 0:
            return self.imports[-ref - 1][1]
        return "Class"

    def ref_package(self, ref: int) -> str | None:
        """The package an object reference's object lives in."""
        if ref > 0:
            return self.path.stem
        while ref < 0:
            outer = self.imports[-ref - 1][2]
            if not outer:
                return self.imports[-ref - 1][3]
            ref = outer
        return None

    def find(self, name: str, cls: str = "Class") -> Export | None:
        for e in self.exports:
            if e.name.lower() == name.lower() and self.ref_class(e.index) == cls:
                return e
        return None

    # UObject: tagged properties end with the name None. Classes have none.
    def _object(self, e: Export) -> Reader:
        r = Reader(self.data, e.offset)
        if e.class_ref and self.names[r.index()] != "None":
            raise ValueError(f"{e.name}: properties with tagged values are not supported")
        return r

    def read_property(self, e: Export) -> Property:
        r = self._object(e)
        r.index()  # UField::SuperField
        nxt = r.index()  # UField::Next
        dim = r.i32()
        flags = r.u32()
        category = self.names[r.index()]
        if flags & CPF_NET:
            r.u16()
        kind = self.ref_class(e.index).removesuffix("Property")
        target, ref, inner = None, 0, None
        if kind in ("Byte", "Object", "Class", "Struct", "Array", "FixedArray", "Map"):
            ref = r.index()
            if kind == "Class":
                r.index()  # the metaclass: C++ knows only UClass
            elif kind in ("Array", "FixedArray") and ref > 0:
                inner = self.read_property(self.exports[ref - 1])
            target = self.ref_name(ref)
        return Property(e.name, kind, dim, flags, category, target, nxt, ref, inner)

    def _struct(self, e: Export, r: Reader) -> _StructHeader:
        sup, nxt = r.index(), r.index()
        r.index()  # ScriptText
        children = r.index()
        r.index()  # FriendlyName
        r.u32()  # Line
        r.u32()  # TextPos
        size = r.u32()
        self._skip_script(r, size, e)
        return _StructHeader(sup, nxt, children, r.pos)

    def _fields(self, head: int) -> list[Export]:
        out = []
        while head:
            e = self.exports[head - 1]
            out.append(e)
            r = self._object(e)
            r.index()
            head = r.index()
        return out

    def properties(self, class_name: str, kind: str = "Class") -> list[Property]:
        """A class's (or, with kind "Struct", a struct's) own properties, in
        declaration order."""
        cls = self.find(class_name, kind)
        if cls is None:
            raise KeyError(class_name)
        head = self._struct(cls, self._object(cls))
        return self._properties(head.children)

    def _properties(self, head: int) -> list[Property]:
        return [self.read_property(e) for e in self._fields(head)
                if self.ref_class(e.index).endswith("Property")]

    def read_function(self, e: Export) -> Function:
        h = self._struct(e, self._object(e))
        r = Reader(self.data, h.end)
        native = r.u16()
        r.u8()  # operator precedence
        flags = r.u32()
        if flags & FUNC_NET:
            r.u16()
        if r.pos != e.offset + e.size:
            raise ValueError(f"function {e.name}: {e.offset + e.size - r.pos} bytes left over")
        return Function(e.name, flags, native, self._properties(h.children), h.super_ref)

    def read_struct(self, e: Export) -> Struct:
        h = self._struct(e, self._object(e))
        return Struct(e.name, self.ref_name(h.super_ref), self._properties(h.children),
                      bool(e.flags & RF_NATIVE))

    def read_enum(self, e: Export) -> Enum:
        r = self._object(e)
        r.index()
        r.index()
        return Enum(e.name, [self.names[r.index()] for _ in range(r.index())])

    def read_const(self, e: Export) -> Const:
        r = self._object(e)
        r.index()
        r.index()
        return Const(e.name, r.string())

    def read_class(self, name: str) -> Class:
        e = self.find(name)
        if e is None:
            raise KeyError(name)
        h = self._struct(e, self._object(e))
        r = Reader(self.data, h.end)
        r.pos += 8 + 8 + 2 + 4  # UState: probe and ignore masks, label table, flags
        flags = r.u32()
        r.pos += 16  # GUID
        for _ in range(r.index()):  # dependencies
            r.index()
            r.u32()
            r.u32()
        for _ in range(r.index()):  # package imports
            r.index()
        within = self.ref_name(r.index())
        config = self.names[r.index()]
        fields: list[Property | Enum | Const | Function | Struct] = []
        for f in self._fields(h.children):
            cls = self.ref_class(f.index)
            if cls.endswith("Property"):
                fields.append(self.read_property(f))
            elif cls == "Function":
                fields.append(self.read_function(f))
            elif cls == "Struct":
                fields.append(self.read_struct(f))
            elif cls == "Enum":
                fields.append(self.read_enum(f))
            elif cls == "Const":
                fields.append(self.read_const(f))
        return Class(e.name, self.ref_name(h.super_ref), self.ref_package(h.super_ref), flags, within,
                     config, bool(e.flags & RF_NATIVE), fields)

    # -- bytecode ---------------------------------------------------------

    def _skip_script(self, r: Reader, size: int, e: Export) -> None:
        """Move past `size` bytes of script, counted as they are in memory:
        references there take four bytes, in the file a compact index."""
        start, saved = r.pos, 0

        def ref() -> None:
            nonlocal saved
            p = r.pos
            r.index()
            saved += 4 - (r.pos - p)

        def parms() -> None:
            while expr() != 0x16:
                pass

        def expr() -> int:
            op = r.u8()
            if op >= 0x70:  # native function, one-byte index
                parms()
            elif op >= 0x60:  # native function, two-byte index
                r.u8()
                parms()
            elif op in (0x00, 0x01, 0x02, 0x20, 0x21, 0x29):  # variable, object or name
                ref()
            elif op in (0x04, 0x0D, 0x0E, 0x2D) or 0x39 <= op < 0x60:  # one expression, conversions
                expr()
            elif op == 0x05:  # switch
                r.u8()
                expr()
            elif op == 0x06:  # jump
                r.u16()
            elif op in (0x07, 0x09, 0x18):  # conditional jump, assert, skip
                r.u16()
                expr()
            elif op == 0x0A:  # case
                if r.u16() != 0xFFFF:
                    expr()
            elif op == 0x0C:  # label table
                while True:
                    p = r.pos
                    name = self.names[r.index()]
                    nonlocal saved
                    saved += 4 - (r.pos - p)
                    r.u32()
                    if name == "None":
                        break
            elif op in (0x0F, 0x10, 0x14, 0x1A):  # let, array element, let bool
                expr()
                expr()
            elif op == 0x11:  # new
                for _ in range(4):
                    expr()
            elif op in (0x12, 0x19):  # (class) context
                expr()
                r.u16()
                r.u8()
                expr()
            elif op in (0x13, 0x2E, 0x36):  # casts, struct member
                ref()
                expr()
            elif op in (0x1B, 0x1C, 0x38):  # virtual, final, global function
                ref()
                parms()
            elif op in (0x1D, 0x1E):  # int and float constants
                r.u32()
            elif op == 0x1F:  # string constant
                while r.u8():
                    pass
            elif op in (0x22, 0x23):  # rotation and vector constants
                r.pos += 12
            elif op in (0x24, 0x2C):  # byte constants
                r.u8()
            elif op == 0x2F:  # iterator
                expr()
                r.u16()
            elif op in (0x32, 0x33):  # struct comparison
                ref()
                expr()
                expr()
            elif op not in (0x08, 0x0B, 0x16, 0x17, 0x25, 0x26, 0x27, 0x28, 0x2A, 0x30, 0x31):
                raise ValueError(f"{e.name}: unknown script token {op:#x} at {r.pos - 1:#x}")
            return op

        while r.pos - start + saved < size:
            expr()
        if r.pos - start + saved != size:
            raise ValueError(f"{e.name}: script size {size}, walked {r.pos - start + saved}")


def load(path: Path) -> Package:
    data = path.read_bytes()
    r = Reader(data)
    if r.u32() != SIGNATURE:
        raise ValueError(f"{path}: not an Unreal package")
    version = r.u16()
    r.u16()  # licensee
    r.u32()  # package flags
    name_count, name_off = r.u32(), r.u32()
    export_count, export_off = r.u32(), r.u32()
    import_count, import_off = r.u32(), r.u32()
    names = []
    r.pos = name_off
    for _ in range(name_count):
        names.append(r.string())
        r.u32()
    imports = []
    r.pos = import_off
    for _ in range(import_count):
        cp, cn, outer, on = r.index(), r.index(), r.i32(), r.index()
        imports.append((names[cp], names[cn], outer, names[on]))
    pkg = Package(path, version, names, imports, [], data)
    r.pos = export_off
    for i in range(export_count):
        cls, sup, outer = r.index(), r.index(), r.i32()
        name = names[r.index()]
        flags = r.u32()
        size = r.index()
        offset = r.index() if size > 0 else 0
        pkg.exports.append(Export(i + 1, cls, sup, outer, name, flags, size, offset))
    return pkg
