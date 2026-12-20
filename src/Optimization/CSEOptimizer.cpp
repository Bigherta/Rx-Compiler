#include "CSEOptimizer.hpp"
#include "Mem2RegPromoter.hpp"
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

CSEOptimizer::ValueKey CSEOptimizer::valueKey(const Operand &operand) {
  if (const auto *ssa = std::get_if<Operand::SSA>(&operand.operand)) {
    return ssa->SSAName;
  }
  if (const auto *imm = std::get_if<Operand::Immediate>(&operand.operand)) {
    return imm->constValue;
  }
  return std::holds_alternative<Operand::Unit>(operand.operand)
             ? SpecialValue::Unit
             : SpecialValue::Null;
}

bool CSEOptimizer::sameType(const TypeModule *a, const TypeModule *b) {
  while (a && b) {
    if (a->kind != b->kind || a->isSigned != b->isSigned ||
        a->length != b->length || a->structName != b->structName) {
      return false;
    }
    a = a->innerType.get();
    b = b->innerType.get();
  }
  return a == b;
}

bool CSEOptimizer::Expression::operator==(const Expression &other) const {
  return opcode == other.opcode && operands == other.operands &&
         sameType(type, other.type) && sameType(toType, other.toType);
}

std::size_t
CSEOptimizer::ExpressionHash::operator()(const Expression &expr) const {
  std::size_t hash = std::hash<Opcode>{}(expr.opcode);
  auto mix = [&]<typename T>(const T &value) {
    hash ^= std::hash<T>{}(value) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
  };
  for (auto *type : {expr.type, expr.toType}) {
    for (; type; type = type->innerType.get()) {
      mix(type->kind);
      mix(type->isSigned);
      mix(type->length);
      mix(type->structName);
    }
  }
  for (const auto &operand : expr.operands) {
    mix(operand);
  }
  return hash;
}

std::optional<CSEOptimizer::Candidate>
CSEOptimizer::getExpression(const Instruction *inst) {
  auto binary = [](const auto *op, const TypeModule *type, bool commutative) {
    Expression expr{
        op->opKind, type, {valueKey(op->leftChild), valueKey(op->rightChild)}};
    auto &args = expr.operands;
    if (commutative && args[1] < args[0]) {
      std::swap(args[0], args[1]);
    }
    return Candidate{op->resultPtr, std::move(expr)};
  };
  if (auto *op = dynamic_cast<const BinaryInst *>(inst)) {
    using enum BinaryIntergerOperator;
    const auto kind = op->opKind;
    return binary(op, op->type.get(),
                  kind == Add || kind == Mul || kind == And || kind == Or ||
                      kind == Xor);
  }
  if (auto *op = dynamic_cast<const ICmpInst *>(inst)) {
    return binary(op, op->cmpType.get(),
                  op->opKind == ICmpOperator::Eq ||
                      op->opKind == ICmpOperator::Ne);
  }
  if (auto *cast = dynamic_cast<const CastInst *>(inst)) {
    return Candidate{cast->resultPtr,
                     {cast->opKind,
                      cast->fromType.get(),
                      {valueKey(cast->castObj)},
                      cast->toType.get()}};
  }
  if (auto *gep = dynamic_cast<const GEPInst *>(inst)) {
    Expression expr{std::monostate{}, gep->getObjType.get(), {}};
    expr.operands.reserve(1 + gep->indexOfElements.size());
    expr.operands.emplace_back(gep->initialPtr.SSAName);
    for (const auto &index : gep->indexOfElements) {
      expr.operands.push_back(valueKey(index));
    }
    return Candidate{gep->resultPtr, std::move(expr)};
  }
  return std::nullopt;
}

CSEOptimizer::CSEOptimizer(FunctionModule &function,
                           const DominatorTreeBuilder &tree) {
  if (!function.entry) {
    return;
  }
  std::unordered_map<Expression, Operand::SSA, ExpressionHash> available;
  std::unordered_map<std::string, Operand> replacements;
  Mem2RegReplacer replacer(replacements);
  auto dfs = [&](this auto &&self, BasicBlock *block) -> void {
    // Pointers to map keys stay valid across rehashes in child blocks.
    std::vector<const Expression *> inserted;
    for (auto &inst : block->insts) {
      inst->accept(&replacer);
      auto candidate = getExpression(inst.get());
      if (!candidate) {
        continue;
      }
      auto &[result, expr] = *candidate;
      if (expr.opcode == Opcode{BinaryIntergerOperator::Sub} &&
          expr.operands[0] == expr.operands[1]) {
        replacements.emplace(result.SSAName, 0);
      } else {
        auto [it, fresh] = available.try_emplace(std::move(expr), result);
        if (fresh) {
          inserted.push_back(&it->first);
          continue;
        }
        replacements.emplace(result.SSAName, it->second);
      }
      inst.reset();
    }
    std::erase(block->insts, nullptr);
    block->terminator->accept(&replacer);
    for (auto *child : tree.domChildren.at(block)) {
      self(child);
    }
    for (const auto *expr : inserted) {
      available.erase(*expr);
    }
  };
  dfs(function.entry);

  // Incoming values can be defined on backedges visited after the phi's block.
  for (auto *block : tree.reversePostOrder) {
    for (auto &phi : block->phis) {
      phi->accept(&replacer);
    }
  }
}
