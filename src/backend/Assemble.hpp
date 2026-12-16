#pragma once

#include <any>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <variant>
#include <vector>

// Each enum value matches its RV32 register number (x0 through x31).
enum class Register {
  zero = 0,
  ra = 1,
  sp = 2,
  gp = 3,
  tp = 4,
  t0 = 5,
  t1 = 6,
  t2 = 7,
  s0 = 8,
  s1 = 9,
  a0 = 10,
  a1 = 11,
  a2 = 12,
  a3 = 13,
  a4 = 14,
  a5 = 15,
  a6 = 16,
  a7 = 17,
  s2 = 18,
  s3 = 19,
  s4 = 20,
  s5 = 21,
  s6 = 22,
  s7 = 23,
  s8 = 24,
  s9 = 25,
  s10 = 26,
  s11 = 27,
  t3 = 28,
  t4 = 29,
  t5 = 30,
  t6 = 31,
};

struct Location {
  std::variant<Register, std::size_t> location;
  Location(const Register &reg) : location(reg) {}
  Location(const std::size_t offset) : location(offset) {}
  friend bool operator==(const Location &a, const Location &b) {
    return a.location == b.location;
  }
  friend bool operator!=(const Location &a, const Location &b) {
    return a.location != b.location;
  }
  const Register *getRegister() const {
    return std::get_if<Register>(&location);
  }
  const std::size_t * getOffset() const {
    return std::get_if<std::size_t>(&location);
  }
};

template <> struct std::hash<Location> {
  std::size_t operator()(const Location &loc) const noexcept {
    return std::hash<decltype(loc.location)>{}(loc.location);
  }
};

struct AssembleVisitor;

struct RV32IM_Inst {
  virtual ~RV32IM_Inst() = default;
  virtual std::any accept(AssembleVisitor *visitor) = 0;
};

// RV32I arithmetic and logic with register operands.

struct RV32IM_R_Inst : RV32IM_Inst {
  Register rs1;
  Register rs2;
  Register rd;
  RV32IM_R_Inst(Register rs1, Register rs2, Register rd)
      : rs1(rs1), rs2(rs2), rd(rd) {}
};
struct RV32IM_AddInst : RV32IM_R_Inst {
  RV32IM_AddInst(Register rs1, Register rs2, Register rd)
      : RV32IM_R_Inst(rs1, rs2, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_SubInst : RV32IM_R_Inst {
  RV32IM_SubInst(Register rs1, Register rs2, Register rd)
      : RV32IM_R_Inst(rs1, rs2, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_SllInst : RV32IM_R_Inst {
  RV32IM_SllInst(Register rs1, Register rs2, Register rd)
      : RV32IM_R_Inst(rs1, rs2, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_SltInst : RV32IM_R_Inst {
  RV32IM_SltInst(Register rs1, Register rs2, Register rd)
      : RV32IM_R_Inst(rs1, rs2, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_SltuInst : RV32IM_R_Inst {
  RV32IM_SltuInst(Register rs1, Register rs2, Register rd)
      : RV32IM_R_Inst(rs1, rs2, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_XorInst : RV32IM_R_Inst {
  RV32IM_XorInst(Register rs1, Register rs2, Register rd)
      : RV32IM_R_Inst(rs1, rs2, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_SrlInst : RV32IM_R_Inst {
  RV32IM_SrlInst(Register rs1, Register rs2, Register rd)
      : RV32IM_R_Inst(rs1, rs2, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_SraInst : RV32IM_R_Inst {
  RV32IM_SraInst(Register rs1, Register rs2, Register rd)
      : RV32IM_R_Inst(rs1, rs2, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_OrInst : RV32IM_R_Inst {
  RV32IM_OrInst(Register rs1, Register rs2, Register rd)
      : RV32IM_R_Inst(rs1, rs2, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_AndInst : RV32IM_R_Inst {
  RV32IM_AndInst(Register rs1, Register rs2, Register rd)
      : RV32IM_R_Inst(rs1, rs2, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};

// RV32I arithmetic and logic with immediate operands.
struct RV32IM_I_Inst : RV32IM_Inst {
  Register rs1;
  int imm;
  Register rd;
  RV32IM_I_Inst(Register rs1, int imm, Register rd)
      : rs1(rs1), imm(imm), rd(rd) {}
};
struct RV32IM_AddiInst : RV32IM_I_Inst {
  RV32IM_AddiInst(Register rs1, int imm, Register rd)
      : RV32IM_I_Inst(rs1, imm, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_SltiInst : RV32IM_I_Inst {
  RV32IM_SltiInst(Register rs1, int imm, Register rd)
      : RV32IM_I_Inst(rs1, imm, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_SltiuInst : RV32IM_I_Inst {
  RV32IM_SltiuInst(Register rs1, int imm, Register rd)
      : RV32IM_I_Inst(rs1, imm, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_XoriInst : RV32IM_I_Inst {
  RV32IM_XoriInst(Register rs1, int imm, Register rd)
      : RV32IM_I_Inst(rs1, imm, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_OriInst : RV32IM_I_Inst {
  RV32IM_OriInst(Register rs1, int imm, Register rd)
      : RV32IM_I_Inst(rs1, imm, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_AndiInst : RV32IM_I_Inst {
  RV32IM_AndiInst(Register rs1, int imm, Register rd)
      : RV32IM_I_Inst(rs1, imm, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_SlliInst : RV32IM_I_Inst {
  RV32IM_SlliInst(Register rs1, int imm, Register rd)
      : RV32IM_I_Inst(rs1, imm, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_SrliInst : RV32IM_I_Inst {
  RV32IM_SrliInst(Register rs1, int imm, Register rd)
      : RV32IM_I_Inst(rs1, imm, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_SraiInst : RV32IM_I_Inst {
  RV32IM_SraiInst(Register rs1, int imm, Register rd)
      : RV32IM_I_Inst(rs1, imm, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};

// RV32I upper-immediate instructions.
struct RV32IM_U_Inst : RV32IM_Inst {
  int imm;
  Register rd;
  RV32IM_U_Inst(int imm, Register rd) : imm(imm), rd(rd) {}
};
struct RV32IM_LuiInst : RV32IM_U_Inst {
  RV32IM_LuiInst(int imm, Register rd) : RV32IM_U_Inst(imm, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_AuipcInst : RV32IM_U_Inst {
  RV32IM_AuipcInst(int imm, Register rd) : RV32IM_U_Inst(imm, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};

// RV32I jumps.
struct RV32IM_J_Inst : RV32IM_Inst {
  Register rd;
  std::string label;
  RV32IM_J_Inst(Register rd, const std::string &label) : rd(rd), label(label) {}
};
struct RV32IM_JalInst : RV32IM_J_Inst {
  RV32IM_JalInst(Register rd, const std::string &label)
      : RV32IM_J_Inst(rd, label) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_JalrInst : RV32IM_I_Inst {
  RV32IM_JalrInst(Register rs1, int imm, Register rd)
      : RV32IM_I_Inst(rs1, imm, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};

// RV32I conditional branches.
struct RV32IM_B_Inst : RV32IM_Inst {
  Register rs1;
  Register rs2;
  std::string label;
  RV32IM_B_Inst(Register rs1, Register rs2, const std::string &label)
      : rs1(rs1), rs2(rs2), label(label) {}
};
struct RV32IM_BeqInst : RV32IM_B_Inst {
  RV32IM_BeqInst(Register rs1, Register rs2, const std::string &label)
      : RV32IM_B_Inst(rs1, rs2, label) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_BneInst : RV32IM_B_Inst {
  RV32IM_BneInst(Register rs1, Register rs2, const std::string &label)
      : RV32IM_B_Inst(rs1, rs2, label) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_BltInst : RV32IM_B_Inst {
  RV32IM_BltInst(Register rs1, Register rs2, const std::string &label)
      : RV32IM_B_Inst(rs1, rs2, label) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_BgeInst : RV32IM_B_Inst {
  RV32IM_BgeInst(Register rs1, Register rs2, const std::string &label)
      : RV32IM_B_Inst(rs1, rs2, label) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_BltuInst : RV32IM_B_Inst {
  RV32IM_BltuInst(Register rs1, Register rs2, const std::string &label)
      : RV32IM_B_Inst(rs1, rs2, label) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_BgeuInst : RV32IM_B_Inst {
  RV32IM_BgeuInst(Register rs1, Register rs2, const std::string &label)
      : RV32IM_B_Inst(rs1, rs2, label) {}
  std::any accept(AssembleVisitor *visitor) override;
};

// RV32I loads.
struct RV32IM_LbInst : RV32IM_I_Inst {
  RV32IM_LbInst(Register rs1, int imm, Register rd)
      : RV32IM_I_Inst(rs1, imm, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_LhInst : RV32IM_I_Inst {
  RV32IM_LhInst(Register rs1, int imm, Register rd)
      : RV32IM_I_Inst(rs1, imm, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_LwInst : RV32IM_I_Inst {
  RV32IM_LwInst(Register rs1, int imm, Register rd)
      : RV32IM_I_Inst(rs1, imm, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_LbuInst : RV32IM_I_Inst {
  RV32IM_LbuInst(Register rs1, int imm, Register rd)
      : RV32IM_I_Inst(rs1, imm, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_LhuInst : RV32IM_I_Inst {
  RV32IM_LhuInst(Register rs1, int imm, Register rd)
      : RV32IM_I_Inst(rs1, imm, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};

// RV32I stores.
struct RV32IM_S_Inst : RV32IM_Inst {
  Register rs2;
  int imm;
  Register rs1;
  RV32IM_S_Inst(Register rs1, Register rs2, int imm)
      : rs2(rs2), imm(imm), rs1(rs1) {}
};
struct RV32IM_SbInst : RV32IM_S_Inst {
  RV32IM_SbInst(Register rs1, Register rs2, int imm)
      : RV32IM_S_Inst(rs1, rs2, imm) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_ShInst : RV32IM_S_Inst {
  RV32IM_ShInst(Register rs1, Register rs2, int imm)
      : RV32IM_S_Inst(rs1, rs2, imm) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_SwInst : RV32IM_S_Inst {
  RV32IM_SwInst(Register rs1, Register rs2, int imm)
      : RV32IM_S_Inst(rs1, rs2, imm) {}
  std::any accept(AssembleVisitor *visitor) override;
};

// RV32M integer multiplication, division, and remainder.
struct RV32IM_MulInst : RV32IM_R_Inst {
  RV32IM_MulInst(Register rs1, Register rs2, Register rd)
      : RV32IM_R_Inst(rs1, rs2, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_DivInst : RV32IM_R_Inst {
  RV32IM_DivInst(Register rs1, Register rs2, Register rd)
      : RV32IM_R_Inst(rs1, rs2, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_DivuInst : RV32IM_R_Inst {
  RV32IM_DivuInst(Register rs1, Register rs2, Register rd)
      : RV32IM_R_Inst(rs1, rs2, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_RemInst : RV32IM_R_Inst {
  RV32IM_RemInst(Register rs1, Register rs2, Register rd)
      : RV32IM_R_Inst(rs1, rs2, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_RemuInst : RV32IM_R_Inst {
  RV32IM_RemuInst(Register rs1, Register rs2, Register rd)
      : RV32IM_R_Inst(rs1, rs2, rd) {}
  std::any accept(AssembleVisitor *visitor) override;
};

// Pseudoinstructions for setting register values.
struct RV32IM_NegInst : RV32IM_Inst {
  Register rd;
  Register rs;
  RV32IM_NegInst(Register rd, Register rs) : rd(rd), rs(rs) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_NotInst : RV32IM_Inst {
  Register rd;
  Register rs;
  RV32IM_NotInst(Register rd, Register rs) : rd(rd), rs(rs) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_MvInst : RV32IM_Inst {
  Register rd;
  Register rs;
  RV32IM_MvInst(Register rd, Register rs) : rd(rd), rs(rs) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_LiInst : RV32IM_Inst {
  Register rd;
  int imm;
  RV32IM_LiInst(Register rd, int imm) : rd(rd), imm(imm) {}
  std::any accept(AssembleVisitor *visitor) override;
};

// Pseudoinstructions for branches that compare a register with zero.
struct RV32IM_BZ_Inst : RV32IM_Inst {
  Register rs;
  std::string label;
  RV32IM_BZ_Inst(Register rs, const std::string &label)
      : rs(rs), label(label) {}
};
struct RV32IM_BeqzInst : RV32IM_BZ_Inst {
  RV32IM_BeqzInst(Register rs, const std::string &label)
      : RV32IM_BZ_Inst(rs, label) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_BnezInst : RV32IM_BZ_Inst {
  RV32IM_BnezInst(Register rs, const std::string &label)
      : RV32IM_BZ_Inst(rs, label) {}
  std::any accept(AssembleVisitor *visitor) override;
};

// Pseudoinstructions for jumps, calls, and returns.
struct RV32IM_JInst : RV32IM_Inst {
  std::string symbol;
  RV32IM_JInst(const std::string &symbol) : symbol(symbol) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_CallInst : RV32IM_Inst {
  std::string symbol;
  RV32IM_CallInst(const std::string &symbol) : symbol(symbol) {}
  std::any accept(AssembleVisitor *visitor) override;
};
struct RV32IM_RetInst : RV32IM_Inst {
  using RV32IM_Inst::RV32IM_Inst;
  std::any accept(AssembleVisitor *visitor) override;
};

struct RV32IM_BasicBlock {
  std::string blockName;
  std::vector<std::unique_ptr<RV32IM_Inst>> insts;
  RV32IM_BasicBlock(const std::string &name) : blockName(name) {}
  std::any accept(AssembleVisitor *visitor);
};

struct RV32IM_Function {
  std::string functionName;
  std::vector<std::unique_ptr<RV32IM_Inst>> insts;
  std::vector<std::unique_ptr<RV32IM_BasicBlock>> blocks;
  RV32IM_Function(const std::string &name) : functionName(name) {}
  std::any accept(AssembleVisitor *visitor);
};

struct Assemble {
  std::vector<std::unique_ptr<RV32IM_Function>> functions;
  Assemble() = default;
  std::any accept(AssembleVisitor *visitor);
};
