"""Static recompiler: libKaeruMain.so (ARMv5TE, ARM + Thumb-1, soft-float) -> C.

Usage: python tools/lift.py <libKaeruMain.so> <out_dir>

Each guest function becomes `void f_<vaddr>(CPU *c)`. Registers live in c->r[];
NZCV are C locals (the AAPCS never carries flags across a call or return).
Returns compare the branch target with the lr seen on entry (`ret_lr`); any other
target is an indirect tail jump through call_indirect().

Outputs in <out_dir>:
  gen_prelude.h      flag/shift helpers used by the generated code
  funcs.h            prototypes for f_*, imp_* and ovr_*
  gen_NN.c           the lifted functions
  funcs.inc          F(vaddr, thumb, fn): every lifted or overridden entry, for the dispatch table
                     (vaddr is unbased: guest address = IMG_BASE + vaddr)
  overrides.inc      OVR(vaddr, name): guest functions the runtime implements as ovr_<name>
  imports.inc        IMPF(name) for imported functions, IMPD(name) for imported data
  jni.inc            JNI(java_name, fn)
  lift_report.txt    coverage and gaps
"""
import os
import sys
import struct
from collections import defaultdict

import capstone as cs
from capstone import arm as A

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from elf32 import Elf32, R_ARM_RELATIVE, R_ARM_JUMP_SLOT, R_ARM_GLOB_DAT  # noqa: E402

IMG_BASE = 0x10000000
HERE = os.path.dirname(os.path.abspath(__file__))

CC = {A.ARM_CC_EQ: "Z", A.ARM_CC_NE: "!Z", A.ARM_CC_HS: "C", A.ARM_CC_LO: "!C",
      A.ARM_CC_MI: "N", A.ARM_CC_PL: "!N", A.ARM_CC_VS: "V", A.ARM_CC_VC: "!V",
      A.ARM_CC_HI: "(C && !Z)", A.ARM_CC_LS: "(!C || Z)", A.ARM_CC_GE: "(N == V)",
      A.ARM_CC_LT: "(N != V)", A.ARM_CC_GT: "(!Z && N == V)", A.ARM_CC_LE: "(Z || N != V)"}

REGNAMES = {**{f"r{i}": i for i in range(16)}, "sb": 9, "sl": 10, "fp": 11, "ip": 12,
            "sp": 13, "lr": 14, "pc": 15}

NORETURN = ("abort", "__stack_chk_fail", "__assert2", "__cxa_throw", "__cxa_rethrow",
            "_Unwind_Resume", "__gnu_Unwind_Resume", "__cxa_call_unexpected",
            "__cxa_bad_cast", "__cxa_bad_typeid", "_ZSt9terminatev", "__cxa_pure_virtual")

I = A  # instruction ids
DP_ARITH = {I.ARM_INS_ADD, I.ARM_INS_ADC, I.ARM_INS_SUB, I.ARM_INS_SBC, I.ARM_INS_RSB,
            I.ARM_INS_RSC, I.ARM_INS_CMP, I.ARM_INS_CMN}
DP_LOGIC = {I.ARM_INS_AND, I.ARM_INS_ORR, I.ARM_INS_EOR, I.ARM_INS_BIC, I.ARM_INS_MOV,
            I.ARM_INS_MVN, I.ARM_INS_TST, I.ARM_INS_TEQ}
SHIFT_INS = {I.ARM_INS_LSL: "lsl", I.ARM_INS_LSR: "lsr", I.ARM_INS_ASR: "asr",
             I.ARM_INS_ROR: "ror"}
SFT_IMM = {A.ARM_SFT_LSL: "lsl", A.ARM_SFT_LSR: "lsr", A.ARM_SFT_ASR: "asr", A.ARM_SFT_ROR: "ror"}
SFT_REG = {A.ARM_SFT_LSL_REG: "lsl", A.ARM_SFT_LSR_REG: "lsr", A.ARM_SFT_ASR_REG: "asr",
           A.ARM_SFT_ROR_REG: "ror"}
LOADS = {I.ARM_INS_LDR: ("ld32", 4, None), I.ARM_INS_LDRB: ("ld8", 1, None),
         I.ARM_INS_LDRH: ("ld16", 2, None), I.ARM_INS_LDRSB: ("ld8", 1, "int8_t"),
         I.ARM_INS_LDRSH: ("ld16", 2, "int16_t")}
STORES = {I.ARM_INS_STR: ("st32", "uint32_t"), I.ARM_INS_STRB: ("st8", "uint8_t"),
          I.ARM_INS_STRH: ("st16", "uint16_t")}
LDM = {I.ARM_INS_LDM: "ia", I.ARM_INS_LDMIB: "ib", I.ARM_INS_LDMDA: "da", I.ARM_INS_LDMDB: "db"}
STM = {I.ARM_INS_STM: "ia", I.ARM_INS_STMIB: "ib", I.ARM_INS_STMDA: "da", I.ARM_INS_STMDB: "db"}


def h(x):
    return f"0x{x & 0xFFFFFFFF:08x}u"


class Lifter:
    def __init__(self, path):
        self.e = Elf32(path)
        e = self.e
        self.text = e.section(".text")
        self.plt = e.section(".plt")
        self.md = {}
        for thumb, mode in ((True, cs.CS_MODE_THUMB), (False, cs.CS_MODE_ARM)):
            m = cs.Cs(cs.CS_ARCH_ARM, mode)
            m.detail = True
            self.md[thumb] = m
        self.overrides = set()
        with open(os.path.join(HERE, "overrides.txt")) as f:
            for line in f:
                line = line.split("#")[0].strip()
                if line:
                    self.overrides.add(line)
        self.syms = {}  # addr (no thumb bit) -> Symbol
        for s in e.functions():
            self.syms.setdefault(s.addr, s)
        self.imports = e.imports()
        self.plt_map = self._map_plt()
        self.entries = {}  # addr -> thumb
        for a, s in self.syms.items():
            self.entries[a] = s.is_thumb
        self.noreturn = {a for a, s in self.syms.items() if s.name in NORETURN
                         or s.name.startswith("_ZSt") and "__stl_throw" in s.name}
        self.noreturn_imports = {n for n in NORETURN}
        self.report = defaultdict(int)
        self.gaps = []
        self._data_entries()
        self._exidx_entries()

    # ---- discovery -------------------------------------------------------
    def in_text(self, a):
        return self.text.addr <= a < self.text.addr + self.text.size

    def _map_plt(self):
        """PLT entry address -> import name, by decoding each 12-byte stub."""
        e = self.e
        got_to_name = {}
        for r in e.relocs:
            if r.type == R_ARM_JUMP_SLOT:
                got_to_name[r.offset] = e.dynsym[r.sym].name
        out = {}
        md = cs.Cs(cs.CS_ARCH_ARM, cs.CS_MODE_ARM)
        md.detail = True
        a = self.plt.addr + 20
        while a < self.plt.addr + self.plt.size:
            ins = list(md.disasm(e.read(a, 12), a))
            ip = a + 8 + ins[0].operands[2].imm
            ip += ins[1].operands[2].imm
            got = ip + ins[2].operands[1].mem.disp
            out[a] = got_to_name[got]
            a += 12
        return out

    def _data_entries(self):
        """Code pointers stored in data (vtables, callback tables)."""
        for r in self.e.relocs:
            if r.type == R_ARM_RELATIVE:
                v = self.e.u32(r.offset)
                if self.in_text(v & ~1):
                    self.entries.setdefault(v & ~1, bool(v & 1))

    def _exidx_entries(self):
        """Every function with unwind info has an .ARM.exidx entry (prel31 start). Some start
        on 2-byte padding (`movs r0, r0`) in front of a static function. Mode comes from the
        nearest preceding symbol."""
        x = self.e.section(".ARM.exidx")
        if not x:
            return
        sym_addrs = sorted(self.syms)
        import bisect
        for off in range(x.addr, x.addr + x.size, 8):
            w = self.e.u32(off)
            p = w & 0x7FFFFFFF
            if p & 0x40000000:
                p -= 0x80000000
            a = (off + p) & 0xFFFFFFFF
            if not self.in_text(a) or a in self.entries:
                continue
            k = bisect.bisect_right(sym_addrs, a) - 1
            thumb = self.syms[sym_addrs[k]].is_thumb if k >= 0 else True
            if thumb:
                while self.e.read(a, 2) == b"\0\0":
                    a += 2
            if a not in self.entries and self.in_text(a):
                self.entries[a] = thumb
                self.report["exidx_entries"] += 1

    def fname(self, a):
        s = self.syms.get(a)
        if s and s.name in self.overrides:
            return f"ovr_{s.name}"
        return f"f_{a:08x}"

    # ---- decoding --------------------------------------------------------
    def decode(self, a, thumb):
        code = self.e.read(a, 4)
        if code is None or len(code) < 2:
            return None
        for i in self.md[thumb].disasm(code, a, 1):
            return i
        return None

    def func_end(self, a):
        s = self.syms.get(a)
        if s and s.size:
            return a + s.size
        nxt = [x for x in self.entries if x > a]
        return min(nxt) if nxt else self.text.addr + self.text.size

    def is_tail(self, target, fstart, fend):
        if fstart <= target < fend:
            return False
        return target in self.entries or target in self.plt_map or not self.in_text(target)

    # ---- per-function lift ----------------------------------------------
    def lift_function(self, fa, thumb):
        fend = self.func_end(fa)
        insns = {}
        self.cont = {}
        labels = {fa}
        switches = {}
        work = [fa]
        lit = {}  # (block-local-ish) reg -> literal value, for code pointer discovery
        while work:
            a = work.pop()
            while a not in insns:
                i = self.decode(a, thumb)
                if i is None:
                    insns[a] = None
                    break
                insns[a] = i
                succ, cont = self.successors(i, thumb, fa, fend, insns, switches)
                self.cont[a] = cont
                self.track_codeptr(i, thumb, lit)
                for s in succ:
                    if s not in labels:
                        labels.add(s)
                        work.append(s)
                if not cont:
                    break
                a = i.address + i.size
                if a in insns:
                    labels.add(a)
        return insns, labels, switches

    def track_codeptr(self, i, thumb, lit):
        ops = i.operands
        if i.id == I.ARM_INS_LDR and len(ops) == 2 and ops[1].type == A.ARM_OP_MEM \
                and ops[1].mem.base == A.ARM_REG_PC and ops[1].mem.index == 0:
            pc = ((i.address + 4) & ~3) if thumb else i.address + 8
            v = self.e.u32(pc + ops[1].mem.disp)
            lit[ops[0].reg] = v
        elif i.id == I.ARM_INS_ADD and len(ops) >= 2 and ops[0].type == A.ARM_OP_REG:
            regs = [o.reg for o in ops if o.type == A.ARM_OP_REG]
            if A.ARM_REG_PC in regs[1:]:
                other = [r for r in regs[1:] if r != A.ARM_REG_PC] or [ops[0].reg]
                if other[0] in lit:
                    pc = i.address + (4 if thumb else 8)
                    v = (lit.pop(other[0]) + pc) & 0xFFFFFFFF
                    # Thumb targets carry bit 0; ARM code computes word-aligned ARM targets
                    # (e.g. __emutls_get_address's pthread_once callback, which has no symbol)
                    if self.in_text(v & ~1) and (v & 1 or (v & ~1) in self.syms
                                                 or (not thumb and v & 3 == 0)):
                        if (v & ~1) not in self.entries:
                            self.entries[v & ~1] = bool(v & 1)
                            self.report["codeptr_entries"] += 1

    def successors(self, i, thumb, fa, fend, insns, switches):
        """(branch successors inside this function, falls through?)"""
        nxt = i.address + i.size
        ops = i.operands
        cond = i.cc != A.ARM_CC_AL and i.cc != A.ARM_CC_INVALID
        iid = i.id
        if iid == I.ARM_INS_B:
            t = ops[0].imm
            if self.is_tail(t, fa, fend):
                return [], cond
            return [t], cond
        if iid in (I.ARM_INS_BL, I.ARM_INS_BLX) and ops[0].type == A.ARM_OP_IMM:
            t = ops[0].imm
            tthumb = thumb if iid == I.ARM_INS_BL else not thumb
            s = self.syms.get(t)
            if s and s.name == "__gnu_thumb1_case_sqi":
                n = self.switch_size(i, insns)
                tbl = nxt
                targets = []
                for k in range(n):
                    off = struct.unpack("b", self.e.read(tbl + k, 1))[0]
                    targets.append(tbl + 2 * off)
                switches[i.address] = targets
                return targets, False
            if t in self.plt_map:
                return [], self.plt_map[t] not in self.noreturn_imports or cond
            if iid == I.ARM_INS_BL and fa < t < fend and t not in self.entries:
                return [t], cond  # Thumb-1 far jump via bl
            if t not in self.entries and self.in_text(t):
                self.entries[t] = tthumb
                self.report["call_entries"] += 1
            return [], (t not in self.noreturn) or cond
        if iid in (I.ARM_INS_BX, I.ARM_INS_BLX):
            return [], cond or iid == I.ARM_INS_BLX
        if iid == I.ARM_INS_POP or (iid in LDM and any(o.reg == A.ARM_REG_PC for o in ops[1:])):
            if any(o.reg == A.ARM_REG_PC for o in ops):
                return [], cond
        if ops and ops[0].type == A.ARM_OP_REG and ops[0].reg == A.ARM_REG_PC and \
                iid not in (I.ARM_INS_CMP, I.ARM_INS_CMN, I.ARM_INS_TST, I.ARM_INS_TEQ) \
                and iid not in STORES and iid not in STM and iid != I.ARM_INS_PUSH:
            # write to pc: ARM jump table `add pc, pc, rX, lsl #2`, or computed jump
            if iid == I.ARM_INS_ADD and len(ops) == 3 and ops[1].reg == A.ARM_REG_PC and \
                    ops[2].type == A.ARM_OP_REG and ops[2].shift.type == A.ARM_SFT_LSL and \
                    ops[2].shift.value == 2 and not thumb:
                n = self.switch_size(i, insns)
                targets = [i.address + 8 + 4 * k for k in range(n)]
                switches[i.address] = targets
                return targets, cond
            return [], cond
        if iid in (I.ARM_INS_SVC, I.ARM_INS_UDF, I.ARM_INS_BKPT):
            return [], False
        return [], True

    def switch_size(self, i, insns):
        """Find `cmp rX, #N` just before a jump table: N + 1 entries."""
        a = i.address
        for back in range(2, 14, 2):
            p = insns.get(a - back)
            if p is not None and p.id == I.ARM_INS_CMP and p.operands[1].type == A.ARM_OP_IMM:
                return p.operands[1].imm + 1
        self.gaps.append(f"{a:08x}: jump table without cmp bound")
        return 1

    # ---- C emission ------------------------------------------------------
    def reg(self, r):
        return REGNAMES[self.cur.reg_name(r)]

    def rd(self, r):
        n = self.reg(r)
        if n == 15:
            return h(IMG_BASE + self.cur.address + (4 if self.thumb else 8))
        return f"c->r[{n}]"

    def op2(self, o, want_carry):
        """Value of a flexible second operand; with want_carry the shifter updates C."""
        if o.type == A.ARM_OP_IMM:
            return h(o.imm)
        v = self.rd(o.reg)
        st, sv = o.shift.type, o.shift.value
        if st == A.ARM_SFT_INVALID or (st == A.ARM_SFT_LSL and sv == 0):
            return v
        if st == A.ARM_SFT_RRX:
            return f"sh_rrx({v}, &C)" if want_carry else f"sh_rrx_nc({v}, C)"
        if st in SFT_IMM:
            fn = SFT_IMM[st]
            amt = str(sv)
        else:
            fn = SFT_REG[st]
            amt = f"({self.rd_regid(sv)} & 0xff)"
        return f"sh_{fn}({v}, {amt}, {'&C' if want_carry else '0'})"

    def rd_regid(self, capreg):
        return self.rd(capreg)

    def wr(self, r, val, lines):
        n = self.reg(r)
        if n == 15:
            lines.append(f"JUMP({val});")
        else:
            lines.append(f"c->r[{n}] = {val};")

    def addr_expr(self, i, mem_op, post_op):
        m = mem_op.mem
        base = self.rd(m.base)
        if self.reg(m.base) == 15 and self.thumb:
            base = h(IMG_BASE + ((i.address + 4) & ~3))
        if post_op is not None:
            return base, self._offset(post_op)
        off = None
        if m.index:
            idx = self.rd(m.index)
            if mem_op.shift.type != A.ARM_SFT_INVALID and mem_op.shift.value:
                idx = f"sh_{SFT_IMM[mem_op.shift.type]}({idx}, {mem_op.shift.value}, 0)"
            off = f"- {idx}" if mem_op.subtracted else f"+ {idx}"
        elif m.disp:
            off = f"- {h(-m.disp)}" if m.disp < 0 else f"+ {h(m.disp)}"
        return f"({base} {off})" if off else base, None

    def _offset(self, o):
        if o.type == A.ARM_OP_IMM:
            v = o.imm
            neg = o.subtracted or v < 0
            return f"- {h(abs(v))}" if neg else f"+ {h(v)}"
        v = self.rd(o.reg)
        if o.shift.type != A.ARM_SFT_INVALID and o.shift.value:
            v = f"sh_{SFT_IMM[o.shift.type]}({v}, {o.shift.value}, 0)"
        return f"- {v}" if o.subtracted else f"+ {v}"

    def emit_call(self, t, tthumb, i, lines):
        ret = IMG_BASE + i.address + i.size + (1 if self.thumb else 0)
        lines.append(f"c->r[14] = {h(ret)};")
        if t in self.plt_map:
            lines.append(f"imp_{self.plt_map[t]}(c);")
            self.used_imports.add(self.plt_map[t])
        else:
            lines.append(f"{self.fname(t)}(c);")
            self.called.add(t)

    def emit_tail(self, t, lines):
        if t in self.plt_map:
            lines.append(f"imp_{self.plt_map[t]}(c); return;")
            self.used_imports.add(self.plt_map[t])
        elif self.in_text(t):
            lines.append(f"{self.fname(t)}(c); return;")
            self.called.add(t)
        else:
            lines.append(f"guest_trap(c, {h(IMG_BASE + self.cur.address)}, \"branch out of text\"); return;")

    def emit_insn(self, i, switches, fa, fend):
        self.cur = i
        ops = i.operands
        iid = i.id
        L = []
        S = i.update_flags
        if iid == I.ARM_INS_B:
            t = ops[0].imm
            if self.is_tail(t, fa, fend):
                self.emit_tail(t, L)
            else:
                L.append(f"goto L_{t:08x};")
        elif iid in (I.ARM_INS_BL, I.ARM_INS_BLX) and ops[0].type == A.ARM_OP_IMM:
            t = ops[0].imm
            if i.address in switches:
                L.append("switch (c->r[0]) {")
                for k, tg in enumerate(switches[i.address]):
                    L.append(f"case {k}: goto L_{tg:08x};")
                L.append(f"default: guest_trap(c, {h(IMG_BASE + i.address)}, \"switch index\"); return;")
                L.append("}")
            elif iid == I.ARM_INS_BL and fa < t < fend and t not in self.entries:
                L.append(f"c->r[14] = {h(IMG_BASE + i.address + 4 + 1)}; goto L_{t:08x};")
            else:
                self.emit_call(t, None, i, L)
        elif iid == I.ARM_INS_BLX:
            ret = IMG_BASE + i.address + i.size + (1 if self.thumb else 0)
            L.append(f"{{ uint32_t t = {self.rd(ops[0].reg)}; c->r[14] = {h(ret)}; call_indirect(c, t); }}")
        elif iid == I.ARM_INS_BX:
            L.append(f"JUMP({self.rd(ops[0].reg)});")
        elif iid in DP_ARITH or iid in DP_LOGIC:
            self.emit_dp(i, L)
        elif iid in SHIFT_INS or iid == I.ARM_INS_RRX:
            self.emit_shift(i, L)
        elif iid == I.ARM_INS_ADR:
            pc = ((i.address + 4) & ~3) if self.thumb else i.address + 8
            self.wr(ops[0].reg, h(IMG_BASE + pc + ops[1].imm), L)
        elif iid in (I.ARM_INS_MUL, I.ARM_INS_MLA):
            v = f"{self.rd(ops[1].reg)} * {self.rd(ops[2].reg)}"
            if iid == I.ARM_INS_MLA:
                v += f" + {self.rd(ops[3].reg)}"
            L.append(f"{{ uint32_t t = {v};")
            if S:
                L.append("N = t >> 31; Z = t == 0;")
            self.wr(ops[0].reg, "t", L)
            L.append("}")
        elif iid in (I.ARM_INS_UMULL, I.ARM_INS_UMLAL, I.ARM_INS_SMULL, I.ARM_INS_SMLAL):
            signed = iid in (I.ARM_INS_SMULL, I.ARM_INS_SMLAL)
            ty = "int64_t)(int32_t" if signed else "uint64_t)(uint32_t"
            v = f"(uint64_t)(({ty}){self.rd(ops[2].reg)} * ({ty}){self.rd(ops[3].reg)})"
            if iid in (I.ARM_INS_UMLAL, I.ARM_INS_SMLAL):
                v += f" + (((uint64_t){self.rd(ops[1].reg)} << 32) | {self.rd(ops[0].reg)})"
            L.append(f"{{ uint64_t t = {v};")
            if S:
                L.append("N = (uint32_t)(t >> 63); Z = t == 0;")
            self.wr(ops[0].reg, "(uint32_t)t", L)
            self.wr(ops[1].reg, "(uint32_t)(t >> 32)", L)
            L.append("}")
        elif iid == I.ARM_INS_CLZ:
            L.append(f"{{ uint32_t t = {self.rd(ops[1].reg)}; t = t ? (uint32_t)__builtin_clz(t) : 32;")
            self.wr(ops[0].reg, "t", L)
            L.append("}")
        elif iid in LOADS or iid in STORES or iid in (I.ARM_INS_LDRD, I.ARM_INS_STRD):
            self.emit_mem(i, L)
        elif iid in LDM or iid in STM or iid in (I.ARM_INS_PUSH, I.ARM_INS_POP):
            self.emit_multi(i, L)
        elif iid in (I.ARM_INS_NOP, I.ARM_INS_HINT):
            pass
        else:
            self.report["unhandled"] += 1
            self.gaps.append(f"{i.address:08x}: {i.mnemonic} {i.op_str}")
            L.append(f"guest_trap(c, {h(IMG_BASE + i.address)}, \"{i.mnemonic} {i.op_str}\"); return;")
        if i.cc not in (A.ARM_CC_AL, A.ARM_CC_INVALID) and L:
            L = [f"if ({CC[i.cc]}) {{"] + L + ["}"]
        return L

    def emit_dp(self, i, L):
        ops = i.operands
        iid = i.id
        S = i.update_flags
        logic = iid in DP_LOGIC
        if iid in (I.ARM_INS_MOV, I.ARM_INS_MVN):
            dst, a, b = ops[0], None, ops[1]
        elif iid in (I.ARM_INS_CMP, I.ARM_INS_CMN, I.ARM_INS_TST, I.ARM_INS_TEQ):
            dst, a, b = None, ops[0], ops[1]
            S = True
        elif len(ops) == 2:
            dst, a, b = ops[0], ops[0], ops[1]
        else:
            dst, a, b = ops[0], ops[1], ops[2]
        bv = self.op2(b, S and logic)
        av = self.rd(a.reg) if a is not None else None
        if logic:
            expr = {I.ARM_INS_AND: f"{av} & {bv}", I.ARM_INS_TST: f"{av} & {bv}",
                    I.ARM_INS_ORR: f"{av} | {bv}", I.ARM_INS_EOR: f"{av} ^ {bv}",
                    I.ARM_INS_TEQ: f"{av} ^ {bv}", I.ARM_INS_BIC: f"{av} & ~({bv})",
                    I.ARM_INS_MOV: bv, I.ARM_INS_MVN: f"~({bv})"}[iid]
            L.append(f"{{ uint32_t t = {expr};")
            if S:
                L.append("N = t >> 31; Z = t == 0;")
        else:
            if S:
                fn = {I.ARM_INS_ADD: f"add_f({av}, {bv}, 0", I.ARM_INS_CMN: f"add_f({av}, {bv}, 0",
                      I.ARM_INS_ADC: f"add_f({av}, {bv}, C", I.ARM_INS_SUB: f"add_f({av}, ~({bv}), 1",
                      I.ARM_INS_CMP: f"add_f({av}, ~({bv}), 1", I.ARM_INS_SBC: f"add_f({av}, ~({bv}), C",
                      I.ARM_INS_RSB: f"add_f({bv}, ~({av}), 1", I.ARM_INS_RSC: f"add_f({bv}, ~({av}), C"}[iid]
                L.append(f"{{ uint32_t t = {fn}, &N, &Z, &C, &V);")
            else:
                expr = {I.ARM_INS_ADD: f"{av} + {bv}", I.ARM_INS_CMN: None,
                        I.ARM_INS_ADC: f"{av} + {bv} + C", I.ARM_INS_SUB: f"{av} - {bv}",
                        I.ARM_INS_SBC: f"{av} - {bv} - !C", I.ARM_INS_RSB: f"{bv} - {av}",
                        I.ARM_INS_RSC: f"{bv} - {av} - !C"}[iid]
                L.append(f"{{ uint32_t t = {expr};")
        if dst is not None:
            if self.reg(dst.reg) == 15:
                L.append("JUMP(t);")
            else:
                self.wr(dst.reg, "t", L)
        else:
            L.append("(void)t;")
        L.append("}")

    def emit_shift(self, i, L):
        ops = i.operands
        S = i.update_flags
        if i.id == I.ARM_INS_RRX:
            v = f"sh_rrx({self.rd(ops[1].reg)}, &C)" if S else f"sh_rrx_nc({self.rd(ops[1].reg)}, C)"
        elif len(ops) == 2 and ops[1].type == A.ARM_OP_REG and ops[1].shift.type != A.ARM_SFT_INVALID:
            v = self.op2(ops[1], S)  # ARM `movs rd, rm, lsl #n` shown as `lsls rd, rm, #n`
        else:
            fn = SHIFT_INS[i.id]
            if len(ops) == 2:
                src, amt = ops[0], ops[1]
            else:
                src, amt = ops[1], ops[2]
            a = str(amt.imm) if amt.type == A.ARM_OP_IMM else f"({self.rd(amt.reg)} & 0xff)"
            v = f"sh_{fn}({self.rd(src.reg)}, {a}, {'&C' if S else '0'})"
        L.append(f"{{ uint32_t t = {v};")
        if S:
            L.append("N = t >> 31; Z = t == 0;")
        self.wr(ops[0].reg, "t", L)
        L.append("}")

    def emit_mem(self, i, L):
        ops = i.operands
        iid = i.id
        pair = iid in (I.ARM_INS_LDRD, I.ARM_INS_STRD)
        nregs = 2 if pair else 1
        mem = ops[nregs]
        post = ops[nregs + 1] if len(ops) > nregs + 1 else None
        ea, poff = self.addr_expr(i, mem, post)
        wb = post is not None or i.writeback
        L.append(f"{{ uint32_t ea = {ea};")
        if iid in STORES or iid == I.ARM_INS_STRD:
            if pair:
                L.append(f"st32(ea, {self.rd(ops[0].reg)}); st32(ea + 4, {self.rd(ops[1].reg)});")
            else:
                fn, ty = STORES[iid]
                L.append(f"{fn}(ea, ({ty}){self.rd(ops[0].reg)});")
            if wb:
                self.wr(mem.mem.base, f"ea {poff}" if poff else "ea", L)
        else:
            if pair:
                L.append("uint32_t v0 = ld32(ea), v1 = ld32(ea + 4);")
            else:
                fn, _, sx = LOADS[iid]
                L.append(f"uint32_t v0 = (uint32_t){'(int32_t)(' + sx + ')' if sx else ''}{fn}(ea);")
            if wb:
                self.wr(mem.mem.base, f"ea {poff}" if poff else "ea", L)
            if pair:
                self.wr(ops[0].reg, "v0", L)
                self.wr(ops[1].reg, "v1", L)
            else:
                self.wr(ops[0].reg, "v0", L)
        L.append("}")

    def emit_multi(self, i, L):
        ops = i.operands
        iid = i.id
        if iid in (I.ARM_INS_PUSH, I.ARM_INS_POP):
            base, regs, wb = A.ARM_REG_SP, ops, True
            mode = "db" if iid == I.ARM_INS_PUSH else "ia"
            load = iid == I.ARM_INS_POP
        else:
            base, regs, wb = ops[0].reg, ops[1:], i.writeback
            mode = LDM.get(iid) or STM.get(iid)
            load = iid in LDM
        nums = sorted(self.reg(o.reg) for o in regs)
        n = len(nums)
        start = {"ia": "b", "ib": "b + 4", "da": f"b - {4 * n - 4}", "db": f"b - {4 * n}"}[mode]
        newb = f"b + {4 * n}" if mode in ("ia", "ib") else f"b - {4 * n}"
        bn = self.reg(base)
        L.append(f"{{ uint32_t b = c->r[{bn}], a = {start};")
        jump = None
        if load:
            for k, r in enumerate(nums):
                if r == 15:
                    jump = f"ld32(a + {4 * k})"
                elif r != bn:
                    L.append(f"c->r[{r}] = ld32(a + {4 * k});")
            if wb and bn not in nums:
                L.append(f"c->r[{bn}] = {newb};")
            if bn in nums:
                L.append(f"c->r[{bn}] = ld32(a + {4 * nums.index(bn)});")
            if jump:
                L.append(f"JUMP({jump});")
        else:
            for k, r in enumerate(nums):
                v = h(IMG_BASE + i.address + (4 if self.thumb else 8)) if r == 15 else f"c->r[{r}]"
                L.append(f"st32(a + {4 * k}, {v});")
            if wb:
                L.append(f"c->r[{bn}] = {newb};")
        L.append("(void)a; }")

    def emit_function(self, fa, thumb):
        self.thumb = thumb
        fend = self.func_end(fa)
        insns, labels, switches = self.lift_function(fa, thumb)
        s = self.syms.get(fa)
        out = [f"/* {s.name if s else 'sub'} ({'thumb' if thumb else 'arm'}) */",
               f"void {self.fname(fa)}(CPU *c) {{",
               "uint32_t N = 0, Z = 0, C = 0, V = 0; const uint32_t ret_lr = c->r[14];",
               "(void)N; (void)Z; (void)C; (void)V; (void)ret_lr;"]
        order = sorted(insns)
        for k, a in enumerate(order):
            if insns[a] is not None and self.cont.get(a):
                fall = a + insns[a].size
                if k + 1 >= len(order) or order[k + 1] != fall:
                    labels.add(fall)
        if order[0] != fa:
            out.append(f"goto L_{fa:08x};")
        prev_falls = None
        for k, a in enumerate(order):
            if prev_falls is not None and prev_falls != a:
                out.append(f"goto L_{prev_falls:08x};")
            prev_falls = None
            if a in labels or a == fa:
                out.append(f"L_{a:08x}:;")
            i = insns[a]
            self.report["insns"] += 1
            if i is None:
                self.report["undecodable"] += 1
                out.append(f"guest_trap(c, {h(IMG_BASE + a)}, \"undecodable\"); return;")
                continue
            out.extend(self.emit_insn(i, switches, fa, fend))
            if self.cont.get(a):
                prev_falls = a + i.size
        if prev_falls is not None:
            if prev_falls in insns:
                out.append(f"goto L_{prev_falls:08x};")
            else:
                out.append(f"guest_trap(c, {h(IMG_BASE + prev_falls)}, \"fell off function\"); return;")
        out.append("}")
        return "\n".join(out)

    # ---- driver ----------------------------------------------------------
    def run(self, out_dir):
        os.makedirs(out_dir, exist_ok=True)
        self.called = set()
        self.used_imports = set()
        done = {}
        pending = sorted(self.entries)
        while pending:
            a = pending.pop()
            if a in done:
                continue
            s = self.syms.get(a)
            if s and s.name in self.overrides:
                done[a] = None
                continue
            thumb = self.entries[a]
            body = self.emit_function(a, thumb)
            done[a] = body
            for x in sorted(self.entries):
                if x not in done and x not in pending:
                    pending.append(x)
        self.write(out_dir, done)

    def write(self, out_dir, done):
        names = []
        bodies = []
        for a in sorted(done):
            if done[a] is None:
                continue
            bodies.append(done[a])
            names.append(self.fname(a))
        per = 120
        files = []
        for k in range(0, len(bodies), per):
            fn = f"gen_{k // per:02d}.c"
            files.append(fn)
            with open(os.path.join(out_dir, fn), "w", newline="\n") as f:
                f.write("/* Generated by tools/lift.py from libKaeruMain.so. Do not edit. */\n")
                f.write('#include "gen_prelude.h"\n#include "funcs.h"\n\n')
                f.write("\n\n".join(bodies[k:k + per]))
                f.write("\n")
        ovr = sorted(a for a in done if done[a] is None)
        with open(os.path.join(out_dir, "funcs.h"), "w", newline="\n") as f:
            f.write("#pragma once\n#include \"cpu.h\"\n")
            for n in names:
                f.write(f"void {n}(CPU *c);\n")
            for a in ovr:
                f.write(f"void ovr_{self.syms[a].name}(CPU *c);\n")
            for n in sorted(set(self.plt_map.values())):
                f.write(f"void imp_{n}(CPU *c);\n")
        with open(os.path.join(out_dir, "funcs.inc"), "w", newline="\n") as f:
            for a in sorted(done):
                f.write(f"F({h(a)}, {int(self.entries[a])}, {self.fname(a)})\n")
        with open(os.path.join(out_dir, "imports.inc"), "w", newline="\n") as f:
            for s in sorted(self.imports, key=lambda s: s.name):
                kind = "IMPF" if s.name in self.plt_map.values() else "IMPD"
                f.write(f"{kind}({s.name})\n")
        with open(os.path.join(out_dir, "overrides.inc"), "w", newline="\n") as f:
            for a in ovr:
                f.write(f"OVR({h(a)}, {self.syms[a].name})\n")
        with open(os.path.join(out_dir, "jni.inc"), "w", newline="\n") as f:
            for a, s in sorted(self.syms.items()):
                if s.name.startswith("Java_"):
                    f.write(f"JNI(\"{s.name}\", {self.fname(a)})\n")
        with open(os.path.join(out_dir, "gen_prelude.h"), "w", newline="\n") as f:
            f.write(PRELUDE)
        with open(os.path.join(out_dir, "lift_report.txt"), "w", newline="\n") as f:
            f.write(f"functions lifted: {len(names)}\noverrides: {len(ovr)}\n")
            for k, v in sorted(self.report.items()):
                f.write(f"{k}: {v}\n")
            f.write("\n".join(self.gaps) + "\n")
        print(f"lifted {len(names)} functions, {len(ovr)} overrides, {len(files)} files;",
              dict(self.report), f"{len(self.gaps)} gaps")


PRELUDE = r"""/* Generated by tools/lift.py. Helpers for lifted ARM code. */
#pragma once
#include "cpu.h"

#define JUMP(target) do { uint32_t jt_ = (target); if (jt_ == ret_lr) return; \
    call_indirect(c, jt_); return; } while (0)

static inline uint32_t add_f(uint32_t a, uint32_t b, uint32_t cin,
                             uint32_t *N, uint32_t *Z, uint32_t *C, uint32_t *V) {
    uint64_t r = (uint64_t)a + b + cin;
    uint32_t t = (uint32_t)r;
    *C = (uint32_t)(r >> 32);
    *V = ((a ^ t) & (b ^ t)) >> 31;
    *N = t >> 31;
    *Z = t == 0;
    return t;
}

/* Shifts with ARM semantics; c != 0 receives the shifter carry-out (unchanged for amount 0). */
static inline uint32_t sh_lsl(uint32_t v, uint32_t n, uint32_t *c) {
    if (n == 0) return v;
    if (n < 32) { if (c) *c = (v >> (32 - n)) & 1; return v << n; }
    if (c) *c = n == 32 ? (v & 1) : 0;
    return 0;
}
static inline uint32_t sh_lsr(uint32_t v, uint32_t n, uint32_t *c) {
    if (n == 0) return v;
    if (n < 32) { if (c) *c = (v >> (n - 1)) & 1; return v >> n; }
    if (c) *c = n == 32 ? (v >> 31) : 0;
    return 0;
}
static inline uint32_t sh_asr(uint32_t v, uint32_t n, uint32_t *c) {
    if (n == 0) return v;
    if (n < 32) { if (c) *c = (v >> (n - 1)) & 1; return (uint32_t)((int32_t)v >> n); }
    if (c) *c = v >> 31;
    return (uint32_t)((int32_t)v >> 31);
}
static inline uint32_t sh_ror(uint32_t v, uint32_t n, uint32_t *c) {
    if (n == 0) return v;
    n &= 31;
    if (n == 0) { if (c) *c = v >> 31; return v; }
    v = (v >> n) | (v << (32 - n));
    if (c) *c = v >> 31;
    return v;
}
static inline uint32_t sh_rrx(uint32_t v, uint32_t *c) {
    uint32_t r = (v >> 1) | (*c << 31);
    *c = v & 1;
    return r;
}
static inline uint32_t sh_rrx_nc(uint32_t v, uint32_t c) { return (v >> 1) | (c << 31); }
"""


if __name__ == "__main__":
    Lifter(sys.argv[1]).run(sys.argv[2])
