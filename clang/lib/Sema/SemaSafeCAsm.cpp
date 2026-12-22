//===--- SemaSafeCAsm.cpp - Inline assembly in Safe C and Safe C++ --------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Safe C and Safe C++ allow inline assembly that only computes integers from integers.
// Everything not recognized here is refused: an instruction missing from the
// table, a register written by name, a memory operand, a label, a directive.
//
// The table lists what each instruction does to its operands. An instruction
// belongs in it only if it cannot access memory, branch, change the stack
// pointer, set or read the condition flags, or write a register that is not
// one of its operands.
//
//===----------------------------------------------------------------------===//

#include "SemaSafeCAsm.h"
#include "clang/AST/ASTContext.h"
#include "clang/AST/Attr.h"
#include "clang/AST/Decl.h"
#include "clang/AST/Expr.h"
#include "clang/AST/Stmt.h"
#include "clang/Basic/TargetInfo.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/ADT/StringSwitch.h"
#include <utility>

using namespace clang;

/// The variable E names, if asm may use it: a local one, not a reference (which
/// may be bound to anything) or a lambda's or block's capture, and not one that
/// names a register ('register long x asm("sp")').
static const VarDecl *localVar(const Expr *E) {
  const auto *DRE = dyn_cast<DeclRefExpr>(E);
  const auto *VD = DRE ? dyn_cast<VarDecl>(DRE->getDecl()) : nullptr;
  if (!VD || !VD->hasLocalStorage() || VD->getType()->isReferenceType() ||
      DRE->refersToEnclosingVariableOrCapture() || VD->hasAttr<AsmLabelAttr>())
    return nullptr;
  return VD;
}

namespace {

/// One letter per operand:
///   D  register, written in full     M  register, read and written
///   R  register, read                B, H  register, only its low 8, 16 bits read
///   I  constant                      E  register or constant
///   S  optional 'lsl #n' (last)
/// Vec: the operands are vector registers ("w"), not general ones ("r").
struct Insn {
  const char *Ops;
  bool Vec = false;
};

std::optional<Insn> aarch64Insn(StringRef Name) {
  return llvm::StringSwitch<std::optional<Insn>>(Name)
      .Cases({"add", "sub", "and", "orr", "eor"}, Insn{"DRES"})
      .Cases({"bic", "orn", "eon"}, Insn{"DRRS"})
      .Cases({"neg", "mvn"}, Insn{"DRS"})
      .Case("mov", Insn{"DE"})
      .Cases({"movz", "movn"}, Insn{"DIS"})
      .Case("movk", Insn{"MIS"})
      .Cases({"lsl", "lsr", "asr", "ror"}, Insn{"DRE"})
      .Cases({"mul", "mneg", "smull", "umull", "smulh", "umulh"}, Insn{"DRR"})
      .Cases({"sdiv", "udiv"}, Insn{"DRR"})
      .Cases({"madd", "msub", "smaddl", "umaddl", "smsubl", "umsubl"},
             Insn{"DRRR"})
      .Cases({"ubfx", "sbfx", "ubfiz", "sbfiz"}, Insn{"DRII"})
      .Cases({"bfi", "bfxil"}, Insn{"MRII"})
      .Case("extr", Insn{"DRRI"})
      .Cases({"sxtb", "uxtb"}, Insn{"DB"})
      .Cases({"sxth", "uxth"}, Insn{"DH"})
      .Case("sxtw", Insn{"DR"})
      .Cases({"rev", "rev16", "rev32", "rbit", "clz", "cls"}, Insn{"DR"})
      .Cases({"crc32b", "crc32cb"}, Insn{"DRB"})
      .Cases({"crc32h", "crc32ch"}, Insn{"DRH"})
      .Cases({"crc32w", "crc32cw", "crc32x", "crc32cx"}, Insn{"DRR"})
      .Case("pmull", Insn{"DRR", true})
      .Cases({"cnt", "addv"}, Insn{"DR", true})
      .Cases({"nop", "yield", "isb"}, Insn{""})
      .Default(std::nullopt);
}

struct Operand {
  bool Output = false, Vec = false, Early = false;
  unsigned Size = 0; // of its C type
  unsigned Set = 0;  // low bits known to hold a value the program computed
};

class Checker {
  const ASTContext &Ctx;
  const SafeCAsm &A;
  SmallVector<Operand, 4> Operands;
  const std::string AsmText;
  std::string Why;
  bool WroteShared = false; // an output that may share an input's register

  bool no(const Twine &T) {
    if (Why.empty())
      Why = T.str();
    return false;
  }

  static std::string text(Expr *E) {
    return GCCAsmStmt::ExtractStringFromGCCAsmStmtComponent(E);
  }

  /// A local integer variable, a constant, or an integer cast of one. The other
  /// checks do not look inside asm operands, so nothing else is evaluated here.
  bool plain(const Expr *E, bool Output) {
    E = E->IgnoreParens();
    QualType T = E->getType();
    if (!T->isIntegerType() || T->isBitIntType() || T->isAtomicType() ||
        Ctx.getTypeSize(T) > 64)
      return false;
    if (const auto *DRE = dyn_cast<DeclRefExpr>(E)) {
      if (!Output && isa<EnumConstantDecl>(DRE->getDecl()))
        return true;
      return localVar(DRE);
    }
    if (Output)
      return false;
    if (isa<IntegerLiteral, CharacterLiteral>(E))
      return true;
    if (const auto *CE = dyn_cast<CastExpr>(E))
      return CE->getSubExpr()->getType()->isIntegerType() &&
             plain(CE->getSubExpr(), false);
    return false;
  }

  bool operands() {
    if (A.NumLabels)
      return no("it can jump to a label");
    if (A.NumOutputs > 1)
      return no("it has more than one output");
    for (auto [I, E] : llvm::enumerate(A.Exprs)) {
      Operand O;
      O.Output = I < A.NumOutputs;
      std::string Text = text(A.Constraints[I]);
      StringRef C = Text;
      bool ReadWrite = O.Output && C.consume_front("+");
      if (O.Output && !ReadWrite && !C.consume_front("="))
        return no("constraint '" + Text + "' is not supported");
      O.Early = O.Output && C.consume_front("&");
      if (C != "r" && C != "w")
        return no("constraint '" + Text +
                  "' is not supported; use \"r\" or \"w\" for an input and "
                  "\"=r\", \"+r\", \"=w\" or \"+w\" for an output");
      O.Vec = C == "w";
      if (!plain(E, O.Output))
        return no(O.Output ? "its output is not a local integer variable; write to "
                             "one, then assign from it"
                           : "an input is not a local integer variable or a "
                             "constant; copy it to a local variable first");
      // The compiler may assume these hold only their listed values.
      if (O.Output &&
          (E->getType()->isBooleanType() || E->getType()->isEnumeralType()))
        return no("its output is a bool or an enum; use an integer variable");
      O.Size = Ctx.getTypeSize(E->getType());
      O.Set = !O.Output || ReadWrite ? O.Size : 0;
      Operands.push_back(O);
    }
    for (Expr *E : A.Clobbers)
      if (std::string C = text(E); C != "memory" && C != "cc")
        return no("it names the register '" + C + "'");
    return true;
  }

  static bool isConstant(StringRef S) {
    S.consume_front("#");
    S.consume_front("-");
    uint64_t V;
    return !S.empty() && isDigit(S[0]) && !S.getAsInteger(0, V);
  }

  /// '%w0', '%x[name]', '%1.8b'. Sets the operand and the bits it spans.
  bool reg(StringRef S, bool Vec, bool Dest, Operand *&O, unsigned &Bits) {
    StringRef Whole = S;
    if (!S.consume_front("%"))
      return no("'" + Whole + "' is not an operand of the asm statement");
    char Mod = 0;
    if (!S.empty() && isLowercase(S[0])) {
      Mod = S[0];
      S = S.drop_front();
    }
    unsigned N = ~0u;
    if (S.consume_front("[")) {
      auto [Name, Rest] = S.split(']');
      for (unsigned I = 0; I < Operands.size(); ++I)
        if (A.Names[I] && A.Names[I]->getName() == Name)
          N = I;
      S = Rest;
    } else if (S.consumeInteger(10, N)) {
      N = ~0u;
    }
    if (N >= Operands.size())
      return no("'" + Whole + "' is not an operand of the asm statement");
    O = &Operands[N];
    if (O->Vec != Vec)
      return no("'" + Whole + "' is in the wrong kind of register");
    if (!Vec) {
      if (!S.empty() || (Mod && Mod != 'w' && Mod != 'x'))
        return no("'" + Whole + "' is not supported");
      Bits = Mod == 'w' ? 32 : 64;
      return true;
    }
    // Nothing reads past bit 64: the variable has no more than that, and the
    // rest of its register can hold anything.
    if (Mod)
      Bits = S.empty() ? llvm::StringSwitch<unsigned>(Mod == 'b'   ? "b"
                                                      : Mod == 'h' ? "h"
                                                      : Mod == 's' ? "s"
                                                      : Mod == 'd' ? "d"
                                                                   : "")
                             .Case("b", 8)
                             .Case("h", 16)
                             .Case("s", 32)
                             .Case("d", 64)
                             .Default(0)
                       : 0;
    else
      Bits = llvm::StringSwitch<unsigned>(S)
                 .Cases({".8b", ".4h", ".2s", ".1d"}, 64)
                 .Case(".1q", Dest ? 128 : 0)
                 .Default(0);
    return Bits || no("'" + Whole + "' is not supported");
  }

  bool read(StringRef S, bool Vec, unsigned Limit) {
    if (!Vec && (S == "wzr" || S == "xzr"))
      return true;
    Operand *O;
    unsigned Bits;
    if (!reg(S, Vec, /*Dest=*/false, O, Bits))
      return false;
    Bits = std::min(Bits, Limit);
    if (O->Set < Bits)
      return no(O->Set ? "'" + S + "' reads " + Twine(Bits) +
                             " bits of a value that has " + Twine(O->Set)
                       : "'" + S + "' is read before it is set");
    if (!O->Output && WroteShared)
      return no("input '" + S +
                "' is read after the output is written, and may share its "
                "register; write the output's constraint with '&'");
    return true;
  }

  bool statement(StringRef S) {
    size_t End = S.find_first_of(" \t");
    StringRef Name = S.substr(0, End);
    std::optional<Insn> I = aarch64Insn(Name);
    if (!I)
      return no("'" + Name +
                "' is not on the list of instructions known to only compute "
                "a value");
    SmallVector<StringRef, 4> Args;
    if (End != StringRef::npos && !S.substr(End).trim().empty())
      S.substr(End).split(Args, ',');
    StringRef Ops = I->Ops;
    if (Ops.ends_with("S")) {
      Ops = Ops.drop_back();
      if (Args.size() == Ops.size() + 1) {
        StringRef Shift = Args.pop_back_val().trim();
        if (!(Shift.consume_front("lsl") || Shift.consume_front("lsr") ||
              Shift.consume_front("asr") || Shift.consume_front("ror")) ||
            Shift.empty() || !StringRef(" \t#").contains(Shift[0]) ||
            !isConstant(Shift.trim()))
          return no("the last operand of '" + Name + "' is not a shift");
      }
    }
    if (Args.size() != Ops.size())
      return no("'" + Name + "' has the wrong number of operands");

    // Reads first: 'add %0, %0, %1' uses the old value.
    Operand *Dest = nullptr;
    for (auto [Kind, Raw] : llvm::zip(Ops, Args)) {
      StringRef Arg = Raw.trim();
      switch (Kind) {
      case 'D':
      case 'M': {
        unsigned Bits;
        if (Kind == 'M' && !read(Arg, I->Vec, 64))
          return false;
        if (!reg(Arg, I->Vec, /*Dest=*/true, Dest, Bits))
          return false;
        if (!Dest->Output)
          return no("it writes to '" + Arg + "', which is an input");
        break;
      }
      case 'I':
        if (!isConstant(Arg))
          return no("'" + Arg + "' is not a constant");
        break;
      case 'E':
        if (isConstant(Arg))
          break;
        [[fallthrough]];
      default:
        if (!read(Arg, I->Vec, Kind == 'B' ? 8 : Kind == 'H' ? 16 : 64))
          return false;
      }
    }
    if (Dest) {
      Dest->Set = 64; // a narrower write clears the bits above it
      WroteShared |= !Dest->Early;
    }
    return true;
  }

  /// x86-64: one 'cpuid' or 'xgetbv'. Both use registers they do not name, so
  /// each one read needs an input and each one written an output or a clobber:
  /// the compiler may be keeping a pointer in one that is left out.
  std::string x86() {
    StringRef Name = StringRef(AsmText).trim();
    // <cpuid.h> keeps rbx, and returns ebx in operand 1. The other registers
    // are all outputs or clobbers, so operand 1 is not one of them.
    bool KeepsRbx = Name == "xchg{q|}  {%%|}rbx,%q1\n  cpuid\n"
                            "  xchg{q|}  {%%|}rbx,%q1";
    if (KeepsRbx)
      Name = "cpuid";
    bool Cpuid = Name == "cpuid";
    if (!Cpuid && Name != "xgetbv")
      return "on x86-64 only a single 'cpuid' or 'xgetbv' is allowed";
    if (A.NumLabels)
      return "it can jump to a label";
    const StringRef Regs = "abcd";
    const StringRef Reads = Cpuid ? "ac" : "c", Writes = Cpuid ? "abcd" : "ad";
    auto Reg = [](char C) { return ("'e" + Twine(C) + "x'").str(); };
    bool In[4] = {}, Out[4] = {};
    SmallVector<size_t, 4> OutReg;
    SmallVector<const VarDecl *, 4> OutVars;
    for (auto [I, E] : llvm::enumerate(A.Exprs)) {
      bool Output = I < A.NumOutputs;
      std::string Text = text(A.Constraints[I]);
      StringRef C = Text;
      bool ReadWrite = Output && C.consume_front("+");
      size_t N = StringRef::npos;
      if (!Output || ReadWrite || C.consume_front("=")) {
        unsigned Tied;
        if (!Output && !C.getAsInteger(10, Tied) && Tied < OutReg.size())
          N = OutReg[Tied];
        else if (KeepsRbx && (I == 1 || C == "b"))
          N = I == 1 && Text == "=r" ? 1 : StringRef::npos;
        else if (C.size() == 1)
          N = Regs.find(C[0]);
      }
      if (N == StringRef::npos)
        return "constraint '" + Text +
               "' is not supported; name the register: \"a\", \"b\", \"c\" or "
               "\"d\"";
      if (!plain(E, Output))
        return Output ? "an output is not a local integer variable; write to "
                        "one, then assign from it"
                      : "an input is not a local integer variable or a "
                        "constant; copy it to a local variable first";
      if (Output) {
        if (E->getType()->isBooleanType() || E->getType()->isEnumeralType())
          return "an output is a bool or an enum; use an integer variable";
        const VarDecl *VD = localVar(E->IgnoreParens());
        if (llvm::is_contained(OutVars, VD))
          return "two of its outputs are the same variable";
        OutVars.push_back(VD);
        OutReg.push_back(N);
        if (!Writes.contains(Regs[N]))
          return ("'" + Name + "' does not set " + Reg(Regs[N])).str();
        if (std::exchange(Out[N], true))
          return Reg(Regs[N]) + " is an output twice";
      }
      if (!Output || ReadWrite) {
        if (!Reads.contains(Regs[N]))
          return ("'" + Name + "' does not read " + Reg(Regs[N])).str();
        if (std::exchange(In[N], true))
          return Reg(Regs[N]) + " is an input twice";
        if (Ctx.getTypeSize(E->getType()) < 32)
          return "the input in " + Reg(Regs[N]) + " has fewer than 32 bits";
      }
    }
    for (Expr *E : A.Clobbers) {
      std::string Text = text(E);
      StringRef C = Text;
      if (C == "memory" || C == "cc")
        continue;
      C.consume_front("%");
      size_t N = C.size() == 3 && (C[0] == 'e' || C[0] == 'r') && C[2] == 'x'
                     ? Regs.find(C[1])
                     : StringRef::npos;
      if (N == StringRef::npos || !Writes.contains(Regs[N]) ||
          (KeepsRbx && N == 1))
        return "it names the register '" + Text + "'";
      Out[N] = true;
    }
    for (size_t N = 0; N < Regs.size(); ++N) {
      if (Reads.contains(Regs[N]) && !In[N])
        return ("'" + Name + "' reads " + Reg(Regs[N]) +
                ", which has no input; give it one, such as 0")
            .str();
      if (Writes.contains(Regs[N]) && !Out[N])
        return ("'" + Name + "' changes " + Reg(Regs[N]) +
                ", which is not an output or a clobber")
            .str();
    }
    return "";
  }

public:
  Checker(const ASTContext &Ctx, const SafeCAsm &A)
      : Ctx(Ctx), A(A), AsmText(text(A.AsmString)) {}

  std::string check() {
    const llvm::Triple &T = Ctx.getTargetInfo().getTriple();
    if (T.getArch() == llvm::Triple::x86_64)
      return x86();
    if (!T.isAArch64())
      return "instructions are checked only for 64-bit ARM and x86-64 so far";
    if (!operands())
      return Why;
    // Neither ';' (a comment on Apple targets, a separator elsewhere) nor '$',
    // '{' and '|' (special to LLVM) are in the list.
    for (char C : AsmText)
      if (!isLowercase(C) && !isDigit(C) &&
          !StringRef("% \t\n,.#[]_-").contains(C) && !isUppercase(C))
        return ("'" + Twine(C) + "' is not supported in it" +
                (C == ';' ? "; separate instructions with '\\n'" : ""))
            .str();
    SmallVector<StringRef, 4> Lines;
    StringRef(AsmText).split(Lines, '\n');
    for (StringRef L : Lines)
      if (!L.trim().empty() && !statement(L.trim()))
        return Why;
    for (const Operand &O : Operands)
      if (O.Output && O.Set < O.Size)
        return "it does not set its output";
    return "";
  }
};

} // namespace

/// An asm statement with no instructions only stops the compiler from optimizing
/// across it: a fence (asm volatile("" ::: "memory")) or a value barrier
/// (asm("" : "+r"(x))). The operands are local variables in registers, so
/// nothing is evaluated here that the other checks would miss. There is at most
/// one output, and it has to be "+r" on an integer: "=r" would store a
/// register's old contents, or with a tied input assign a variable (a
/// '__counted_by' length) unchecked.
static bool emptyAsmAllowed(const ASTContext &Ctx, const SafeCAsm &A) {
  auto Text = [](Expr *E) {
    return GCCAsmStmt::ExtractStringFromGCCAsmStmtComponent(E);
  };
  if (A.NumLabels || A.NumOutputs > 1)
    return false;
  for (unsigned I = 0; I < A.Exprs.size(); ++I) {
    bool IsOutput = I < A.NumOutputs;
    if (Text(A.Constraints[I]) != (IsOutput ? "+r" : "r"))
      return false;
    const VarDecl *VD = localVar(A.Exprs[I]->IgnoreParenImpCasts());
    if (!VD)
      return false;
    QualType T = VD->getType();
    // Safe C++'s borrow checker has no rule for a pointer given to asm.
    if (!T->isIntegralOrEnumerationType() &&
        (IsOutput || Ctx.getLangOpts().SafeCXX ||
         !(T->isPointerType() || T->isArrayType())))
      return false;
  }
  return llvm::all_of(A.Clobbers, [&](Expr *C) {
    std::string Name = Text(C);
    return Name == "memory" || Name == "cc";
  });
}

std::optional<std::string>
clang::whySafeAsmRefused(const ASTContext &Ctx, const SafeCAsm &A) {
  if (GCCAsmStmt::ExtractStringFromGCCAsmStmtComponent(A.AsmString).empty())
    return emptyAsmAllowed(Ctx, A) ? std::nullopt
                                   : std::optional<std::string>("");
  std::string Why = Checker(Ctx, A).check();
  return Why.empty() ? std::nullopt : std::optional<std::string>(Why);
}
