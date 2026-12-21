#pragma once
#include "IRGenerator.hpp"
#include <cstddef>
#include <functional>
#include <optional>
#include <variant>
#include <vector>

class DominatorTreeBuilder;

class CSEOptimizer {
public:
  // Reuse dominating expressions after scalar promotion. The CFG is unchanged.
  CSEOptimizer(FunctionModule &function,
               const DominatorTreeBuilder &dominatorTree);

private:
  struct Expression {
    // GEP uses monostate because it has no sub-opcode.
    std::variant<BinaryIntegerOperator, ICmpOperator, CastOperator,
                 std::monostate>
        opcode;
    const TypeModule *type;
    std::vector<Operand> operands;
    const TypeModule *toType = nullptr;

    bool operator==(const Expression &other) const;
  };

  friend struct std::hash<Expression>;

  struct Candidate {
    const Operand::SSA &resultSSA;
    Expression expression;
  };

  static bool sameType(const TypeModule *leftType, const TypeModule *rightType);
  static std::optional<Candidate> getExpression(const Instruction *instruction);

  static bool isCommutative(BinaryIntegerOperator operatorKind) {
    switch (operatorKind) {
    case BinaryIntegerOperator::Add:
    case BinaryIntegerOperator::Mul:
    case BinaryIntegerOperator::And:
    case BinaryIntegerOperator::Or:
    case BinaryIntegerOperator::Xor:
      return true;
    default:
      return false;
    }
  }

  static bool isCommutative(ICmpOperator operatorKind) {
    return operatorKind == ICmpOperator::Eq || operatorKind == ICmpOperator::Ne;
  }

  // Give a + b and b + a the same key without changing the IR instruction.
  static std::vector<Operand>
  makeBinaryOperands(const Operand &left, const Operand &right, bool canSwap) {
    if (canSwap && right < left) {
      return {right, left};
    }
    return {left, right};
  }
};

template <> struct std::hash<CSEOptimizer::Expression> {
  std::size_t
  operator()(const CSEOptimizer::Expression &expression) const noexcept;

private:
  template <typename T>
  static void hashCombine(std::size_t &seed, const T &value) noexcept {
    const auto valueHash = std::hash<T>{}(value);
    seed ^= valueHash + 0x9e3779b9 + (seed << 6) + (seed >> 2);
  }

  static void hashType(std::size_t &seed, const TypeModule *type) noexcept {
    while (type) {
      hashCombine(seed, type->kind);
      hashCombine(seed, type->isSigned);
      hashCombine(seed, type->length);
      hashCombine(seed, type->structName);
      type = type->innerType.get();
    }
  }

  static void hashOperand(std::size_t &seed, const Operand &operand) noexcept {
    const auto &value = operand.operand;
    hashCombine(seed, value.index());
    if (const auto *ssa = std::get_if<Operand::SSA>(&value)) {
      hashCombine(seed, ssa->SSAName);
    } else if (const auto *immediate =
                   std::get_if<Operand::Immediate>(&value)) {
      hashCombine(seed, immediate->constValue.index());
      hashCombine(seed, immediate->getValue());
    }
  }
};
