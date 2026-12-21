#include "CSEOptimizer.hpp"
#include "DominatorTreeBuilder.hpp"
#include "SSAReplacer.hpp"
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

bool CSEOptimizer::sameType(const TypeModule *leftType,
                            const TypeModule *rightType) {
  while (leftType && rightType) {
    if (leftType->kind != rightType->kind ||
        leftType->isSigned != rightType->isSigned) {
      return false;
    }
    if (leftType->length != rightType->length ||
        leftType->structName != rightType->structName) {
      return false;
    }
    leftType = leftType->innerType.get();
    rightType = rightType->innerType.get();
  }
  return leftType == rightType;
}

bool CSEOptimizer::Expression::operator==(const Expression &other) const {
  return opcode == other.opcode && operands == other.operands &&
         sameType(type, other.type) && sameType(toType, other.toType);
}

std::size_t std::hash<CSEOptimizer::Expression>::operator()(
    const CSEOptimizer::Expression &expression) const noexcept {
  auto seed = std::hash<decltype(expression.opcode)>{}(expression.opcode);
  hashType(seed, expression.type);
  hashType(seed, expression.toType);
  for (const auto &operand : expression.operands) {
    hashOperand(seed, operand);
  }
  return seed;
}

std::optional<CSEOptimizer::Candidate>
CSEOptimizer::getExpression(const Instruction *instruction) {
  Expression expression{};

  if (const auto *binaryInst = dynamic_cast<const BinaryInst *>(instruction)) {
    expression.opcode = binaryInst->opKind;
    expression.type = binaryInst->type.get();
    expression.operands =
        makeBinaryOperands(binaryInst->leftChild, binaryInst->rightChild,
                           isCommutative(binaryInst->opKind));
    return Candidate{binaryInst->resultPtr, std::move(expression)};
  }

  if (const auto *icmpInst = dynamic_cast<const ICmpInst *>(instruction)) {
    expression.opcode = icmpInst->opKind;
    expression.type = icmpInst->cmpType.get();
    expression.operands =
        makeBinaryOperands(icmpInst->leftChild, icmpInst->rightChild,
                           isCommutative(icmpInst->opKind));
    return Candidate{icmpInst->resultPtr, std::move(expression)};
  }

  if (const auto *castInst = dynamic_cast<const CastInst *>(instruction)) {
    expression.opcode = castInst->opKind;
    expression.type = castInst->fromType.get();
    expression.toType = castInst->toType.get();
    expression.operands.push_back(castInst->castObj);
    return Candidate{castInst->resultPtr, std::move(expression)};
  }

  if (const auto *gepInst = dynamic_cast<const GEPInst *>(instruction)) {
    expression.opcode = std::monostate{};
    expression.type = gepInst->getObjType.get();

    const auto &indices = gepInst->indexOfElements;
    auto &operands = expression.operands;
    operands.reserve(1 + indices.size());
    operands.emplace_back(gepInst->initialPtr);
    operands.insert(operands.end(), indices.begin(), indices.end());
    return Candidate{gepInst->resultPtr, std::move(expression)};
  }

  return std::nullopt;
}

CSEOptimizer::CSEOptimizer(FunctionModule &function,
                           const DominatorTreeBuilder &dominatorTree) {
  if (!function.entry) {
    return;
  }

  std::unordered_map<Expression, Operand::SSA> availableExpressions;
  std::unordered_map<std::string, Operand> ssaReplacements;
  SSAReplacer ssaReplacer(ssaReplacements);

  auto dfs = [&](this auto &&self, BasicBlock *block) -> void {
    // Pointers to map keys stay valid across rehashes in child blocks.
    std::vector<const Expression *> insertedExpressions;
    for (auto &instruction : block->insts) {
      instruction->accept(&ssaReplacer);
      auto candidate = getExpression(instruction.get());
      if (!candidate) {
        continue;
      }

      auto &[resultSSA, expression] = *candidate;
      const auto *operatorKind =
          std::get_if<BinaryIntegerOperator>(&expression.opcode);
      const bool isSelfSubtraction =
          operatorKind && *operatorKind == BinaryIntegerOperator::Sub &&
          expression.operands[0] == expression.operands[1];
      if (isSelfSubtraction) {
        ssaReplacements.emplace(resultSSA.SSAName, 0);
      } else {
        auto [expressionIterator, isInserted] =
            availableExpressions.try_emplace(std::move(expression), resultSSA);
        if (isInserted) {
          insertedExpressions.push_back(&expressionIterator->first);
          continue;
        }
        ssaReplacements.emplace(resultSSA.SSAName, expressionIterator->second);
      }
      instruction.reset();
    }

    std::erase(block->insts, nullptr);
    block->terminator->accept(&ssaReplacer);
    for (auto *child : dominatorTree.domChildren.at(block)) {
      self(child);
    }

    // Sibling blocks cannot reuse expressions defined in this subtree.
    for (const auto *expression : insertedExpressions) {
      availableExpressions.erase(*expression);
    }
  };
  dfs(function.entry);

  // Incoming values can be defined on backedges visited after the phi's block.
  for (auto *block : dominatorTree.reversePostOrder) {
    for (auto &phi : block->phis) {
      phi->accept(&ssaReplacer);
    }
  }
}
