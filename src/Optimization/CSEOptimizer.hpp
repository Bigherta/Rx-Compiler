#pragma once
#include "IRGenerator.hpp"
#include <cstddef>
#include <optional>
#include <string>
#include <variant>
#include <vector>

class DominatorTreeBuilder;

class CSEOptimizer {
public:
  // Reuse dominating expressions after scalar promotion. The CFG is unchanged.
  CSEOptimizer(FunctionModule &function, const DominatorTreeBuilder &tree);

private:
  // GEP has no sub-opcode. The variant distinguishes the other opcode families.
  using Opcode = std::variant<BinaryIntergerOperator, ICmpOperator,
                              CastOperator, std::monostate>;
  enum class SpecialValue { Unit, Null };
  using ValueKey =
      std::variant<std::string, decltype(Operand::Immediate::constValue),
                   SpecialValue>;

  struct Expression {
    Opcode opcode;
    const TypeModule *type;
    std::vector<ValueKey> operands;
    const TypeModule *toType = nullptr;

    bool operator==(const Expression &other) const;
  };

  struct ExpressionHash {
    std::size_t operator()(const Expression &expr) const;
  };

  struct Candidate {
    const Operand::SSA &result;
    Expression expr;
  };

  static ValueKey valueKey(const Operand &operand);
  static bool sameType(const TypeModule *a, const TypeModule *b);
  static std::optional<Candidate> getExpression(const Instruction *inst);
};
