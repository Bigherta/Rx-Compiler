#include "IRGenerator.hpp"
#include "Optimization/DCEOptimizer.hpp"
#include "Optimization/ReplacementOptimizer.hpp"
#include <algorithm>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

const Operand::SSA predicate("predicate");
const Operand::SSA widened("widened");
const Operand::SSA condition("condition");

std::unique_ptr<TypeModule> type(llvmTypeKind kind) {
  return std::make_unique<TypeModule>(kind);
}

void expect(bool result, std::string_view message) {
  if (!result) {
    throw std::runtime_error(std::string(message));
  }
}

struct BranchIR {
  FunctionModule function{
      functionState::Defined, "branch_test", type(llvmTypeKind::Void), {}};
  BasicBlock &entry = addBlock("entry");
  BasicBlock &check = addBlock("check");
  BasicBlock &onTrue = addBlock("on_true");
  BasicBlock &onFalse = addBlock("on_false");

  BranchIR() {
    function.entry = &entry;
    entry.terminator = std::make_unique<BrInst>(&check);
    check.terminator = std::make_unique<CondInst>(condition, &onTrue, &onFalse);
    onTrue.terminator = std::make_unique<ReturnInst>(type(llvmTypeKind::Void));
    onFalse.terminator = std::make_unique<ReturnInst>(type(llvmTypeKind::Void));
  }

  void addWidenedComparison() {
    const Operand::SSA left("left");
    const Operand::SSA right("right");
    function.paramTypes.emplace_back(type(llvmTypeKind::I32), left);
    function.paramTypes.emplace_back(type(llvmTypeKind::I32), right);
    entry.insts.emplace_back(std::make_unique<ICmpInst>(
        ICmpOperator::Slt, type(llvmTypeKind::I32), left, right, predicate));
    // The zext definition is in the block preceding its use.
    entry.insts.emplace_back(
        std::make_unique<CastInst>(CastOperator::ZExt, type(llvmTypeKind::I1),
                                   type(llvmTypeKind::I8), predicate, widened));
  }

  void addByteCompare(ICmpOperator op, const Operand &left,
                      const Operand &right) {
    check.insts.emplace_back(std::make_unique<ICmpInst>(
        op, type(llvmTypeKind::I8), left, right, condition));
  }

  void addTrunc() {
    check.insts.emplace_back(
        std::make_unique<CastInst>(CastOperator::Trunc, type(llvmTypeKind::I8),
                                   type(llvmTypeKind::I1), widened, condition));
  }

  void expectBranch(const Operand::SSA &expected) const {
    const auto *branch = dynamic_cast<const CondInst *>(check.terminator.get());
    expect(branch != nullptr, "the conditional branch must remain");
    expect(branch->cond == Operand(expected),
           "expected the branch to use %" + expected.SSAName);
    expect(branch->trueTarget == &onTrue && branch->falseTarget == &onFalse,
           "both branch successors must be preserved");
  }

  void expectFolded() const {
    expectBranch(predicate);
    expect(check.insts.empty(), "DCE must remove the unused i1 conversion");
    expect(!entry.insts.empty(), "the original comparison must remain");
    const auto *compare =
        dynamic_cast<const ICmpInst *>(entry.insts.front().get());
    expect(compare && compare->resultPtr.SSAName == predicate.SSAName,
           "the branch must still refer to the original comparison");
  }

private:
  BasicBlock &addBlock(const std::string &name) {
    auto position =
        function.basicBlocks.emplace(name, std::make_unique<BasicBlock>(name))
            .first;
    return *position->second;
  }
};

void optimize(BranchIR &ir) {
  ReplacementOptimizer replacement;
  ir.function.accept(&replacement);
  DCEOptimizer dce;
  ir.function.accept(&dce);
}

void testByteCompare(ICmpOperator op, const Operand &left, const Operand &right,
                     bool folds) {
  BranchIR ir;
  ir.addWidenedComparison();
  ir.addByteCompare(op, left, right);
  optimize(ir);

  if (folds) {
    ir.expectFolded();
    expect(ir.entry.insts.size() == 1, "DCE must remove the unused zext");
  } else {
    ir.expectBranch(condition);
    expect(ir.check.insts.size() == 1 && ir.entry.insts.size() == 2,
           "the byte comparison and its operands must remain");
  }
}

void testTrunc() {
  BranchIR ir;
  ir.addWidenedComparison();
  ir.addTrunc();
  optimize(ir);

  ir.expectFolded();
  expect(ir.entry.insts.size() == 1, "DCE must remove the unused zext");
}

void testSharedZext() {
  BranchIR ir;
  ir.addWidenedComparison();
  ir.addByteCompare(ICmpOperator::Ne, widened, 0);

  const Operand::SSA result("result");
  ir.function.returnType = type(llvmTypeKind::I8);
  ir.onTrue.terminator = std::make_unique<BrInst>(&ir.onFalse);
  std::vector<std::pair<Operand, BasicBlock *>> incoming{{widened, &ir.check},
                                                         {1, &ir.onTrue}};
  ir.onFalse.phis.emplace_back(std::make_unique<PhiInst>(
      result, type(llvmTypeKind::I8), std::move(incoming)));
  ir.onFalse.terminator =
      std::make_unique<ReturnInst>(type(llvmTypeKind::I8), result);
  optimize(ir);

  ir.expectFolded();
  expect(ir.entry.insts.size() == 2, "the phi use must keep the zext alive");
  const auto *zext =
      dynamic_cast<const CastInst *>(ir.entry.insts.back().get());
  expect(zext && zext->opKind == CastOperator::ZExt &&
             zext->resultPtr.SSAName == widened.SSAName,
         "the phi must still have a zext definition");
  expect(ir.onFalse.phis.size() == 1, "the i8 phi must remain");
  const auto &phi = *ir.onFalse.phis.front();
  bool usesWidened = std::ranges::any_of(phi.incoming, [&](const auto &edge) {
    return edge.second == &ir.check && edge.first == Operand(widened);
  });
  expect(phi.type->kind == llvmTypeKind::I8 && usesWidened,
         "the phi must still use the widened value on the false edge");
}

void testFunctionScope() {
  BranchIR first;
  first.addWidenedComparison();
  first.addByteCompare(ICmpOperator::Ne, widened, 0);
  ReplacementOptimizer replacement;
  first.function.accept(&replacement);
  first.expectBranch(predicate);

  // The second function has the same SSA name, but it denotes an i8 parameter.
  BranchIR second;
  second.function.paramTypes.emplace_back(type(llvmTypeKind::I8), widened);
  second.addByteCompare(ICmpOperator::Ne, widened, 0);
  second.function.accept(&replacement);
  second.expectBranch(condition);
}

void testPlainByteTrunc() {
  BranchIR ir;
  ir.function.paramTypes.emplace_back(type(llvmTypeKind::I8), widened);
  ir.addTrunc();
  optimize(ir);
  ir.expectBranch(condition);
  expect(ir.check.insts.size() == 1, "trunc of an arbitrary i8 must remain");
}

struct TestCase {
  std::string_view name;
  void (*run)();
};

constexpr TestCase cases[] = {
    {"icmp_ne", [] { testByteCompare(ICmpOperator::Ne, widened, 0, true); }},
    {"icmp_ne_zero_first",
     [] { testByteCompare(ICmpOperator::Ne, 0, widened, true); }},
    {"trunc", testTrunc},
    {"shared_zext", testSharedZext},
    {"icmp_eq", [] { testByteCompare(ICmpOperator::Eq, widened, 0, false); }},
    {"icmp_eq_zero_first",
     [] { testByteCompare(ICmpOperator::Eq, 0, widened, false); }},
    {"icmp_ne_one",
     [] { testByteCompare(ICmpOperator::Ne, widened, 1, false); }},
    {"function_scope", testFunctionScope},
    {"trunc_plain_i8", testPlainByteTrunc},
};

} // namespace

int main(int argc, char **argv) {
  if (argc != 2) {
    std::cerr << "expected one icmp_cond test name\n";
    return 2;
  }
  for (const auto &test : cases) {
    if (test.name == argv[1]) {
      try {
        test.run();
      } catch (const std::exception &error) {
        std::cerr << test.name << ": " << error.what() << '\n';
        return 1;
      }
      return 0;
    }
  }
  std::cerr << "unknown icmp_cond test: " << argv[1] << '\n';
  return 2;
}
