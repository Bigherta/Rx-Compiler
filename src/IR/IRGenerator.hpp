#pragma once
#include "AST.hpp"
#include "ASTBaseVisitor.hpp"
#include "SemanticAnalyzer.hpp"
#include "SymbolCollector.hpp"
#include <any>
#include <cstddef>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace helper {
bool isSignedType(const Type &type);
bool isBooleanType(const Type &type);
} // namespace helper

enum class LLVMTypeKind {
  I32,
  I8,
  I1,
  Ptr,
  Void,
  Label,
  Array,
  Struct,
};

class IRVisitor;
struct Module {
  virtual ~Module() = default;
  virtual std::any accept(IRVisitor *visitor) = 0;
};

struct TypeModule : public Module {
  LLVMTypeKind kind;
  bool isSigned = false;
  std::optional<std::size_t> length = std::nullopt;
  std::optional<std::string> structName = std::nullopt;
  std::unique_ptr<TypeModule> innerType = nullptr;
  TypeModule(LLVMTypeKind kind);
  TypeModule(TypeModule &&other);
  TypeModule(const TypeModule &other);
  TypeModule &operator=(const TypeModule &other);
  bool operator==(const TypeModule &other) const;
  std::any accept(IRVisitor *visitor) override;
  // Lower an Rx type for RV32. Unit becomes void only in return position.
  static TypeModule lowerType(const Type *typePtr, bool isReturnType);
};

struct TypeLayout {
  std::size_t size;
  std::size_t alignment;
  std::optional<std::vector<std::size_t>> fieldOffset;
};

struct StructModule : public Module {
  std::string structName;
  std::vector<std::unique_ptr<TypeModule>> fields;
  StructModule() = default;
  StructModule(StructSymbol *symbol);
  std::any accept(IRVisitor *visitor) override;
};

struct Operand {
  struct SSA {
    std::string SSAName;
    SSA() = default;
    SSA(const std::string &name);
    SSA &operator=(const std::string &name);
    SSA(const Operand &operand);
  };
  struct Immediate {
    std::variant<long long, bool> constValue;
    Immediate(long long value);
    Immediate(std::variant<long long, bool> &&value);
    int getValue() const;
  };
  struct Unit {};
  struct Null {};
  std::variant<SSA, Immediate, Unit, Null> operand;
  Operand(long long value);
  Operand(const SSA &ssa);
  Operand(const Immediate &immediate);
  Operand(Unit unit);
  Operand(Null null);
  bool operator<(const Operand &other) const;
  friend bool operator==(const Operand &a, const Operand &b);
  friend bool operator!=(const Operand &a, const Operand &b);
  std::any accept(IRVisitor *visitor);
};

struct Instruction {
  virtual ~Instruction() = default;
  virtual std::any accept(IRVisitor *visitor) = 0;
  bool isDead = false;
};

struct BasicBlock;

struct PhiInst : public Instruction {
  std::unique_ptr<TypeModule> type;
  Operand::SSA resultSSA;
  std::vector<std::pair<Operand, BasicBlock *>> incoming;
  PhiInst(const Operand::SSA &result, std::unique_ptr<TypeModule> &&type,
          std::vector<std::pair<Operand, BasicBlock *>> &&incoming);
  std::any accept(IRVisitor *visitor) override;
};

struct AllocaInst : public Instruction {
  Operand::SSA ptrSSA;
  std::unique_ptr<TypeModule> allocaType;
  AllocaInst(const Operand::SSA &ptr, std::unique_ptr<TypeModule> &&type);
  std::any accept(IRVisitor *visitor) override;
};

struct LoadInst : public Instruction {
  std::unique_ptr<TypeModule> loadType;
  Operand::SSA ptrSSA;
  Operand::SSA resultSSA;
  // A non-null result points into heap storage. An empty Vec may yield null.
  bool resultIsHeap;
  LoadInst(std::unique_ptr<TypeModule> &&type, const Operand::SSA &ptr,
           const Operand::SSA &result, bool resultIsHeap = false);
  std::any accept(IRVisitor *visitor) override;
};

struct StoreInst : public Instruction {
  std::unique_ptr<TypeModule> storeType;
  Operand storeValue;
  Operand::SSA ptrSSA;
  std::any accept(IRVisitor *visitor) override;
  StoreInst(std::unique_ptr<TypeModule> &&type, const Operand &operand,
            const Operand::SSA &ptr);
};

enum class BinaryIntegerOperator {
  Add,
  Sub,
  Mul,
  UDiv,
  SDiv,
  URem,
  SRem,
  Shl,
  LShr,
  AShr,
  And,
  Or,
  Xor,
};
struct BinaryInst : public Instruction {
  BinaryIntegerOperator opKind;
  std::unique_ptr<TypeModule> type;
  Operand leftChild;
  Operand rightChild;
  Operand::SSA resultPtr;
  explicit BinaryInst(BinaryIntegerOperator kind,
                      std::unique_ptr<TypeModule> &&type, const Operand &left,
                      const Operand &right, const Operand::SSA &storePtr);
  std::any accept(IRVisitor *visitor) override;
};
enum class ICmpOperator {
  Eq,
  Ne,
  Ugt,
  Uge,
  Ult,
  Ule,
  Sgt,
  Sge,
  Slt,
  Sle,
};
struct ICmpInst : public Instruction {
  ICmpOperator opKind;
  std::unique_ptr<TypeModule> cmpType;
  Operand leftChild;
  Operand rightChild;
  Operand::SSA resultPtr;
  bool hasSingleUse;
  explicit ICmpInst(ICmpOperator kind, std::unique_ptr<TypeModule> &&type,
                    const Operand &left, const Operand &right,
                    const Operand::SSA &storePtr);
  std::any accept(IRVisitor *visitor) override;
};
enum class CastOperator {
  Trunc,
  ZExt,
};
struct CastInst : public Instruction {
  CastOperator opKind;
  std::unique_ptr<TypeModule> fromType;
  std::unique_ptr<TypeModule> toType;
  Operand castObj;
  Operand::SSA resultPtr;
  explicit CastInst(CastOperator kind, std::unique_ptr<TypeModule> &&from,
                    std::unique_ptr<TypeModule> &&to, const Operand &object,
                    const Operand::SSA &ssa);
  std::any accept(IRVisitor *visitor) override;
};

struct CallInst : public Instruction {
  std::unique_ptr<TypeModule> resultType;
  std::optional<Operand::SSA> resultPtr;
  std::string calleeName;
  std::vector<std::pair<std::unique_ptr<TypeModule>, Operand>> params;
  explicit CallInst(
      std::unique_ptr<TypeModule> &&resultType, const Operand::SSA &resultPtr,
      const std::string &calleeName,
      std::vector<std::pair<std::unique_ptr<TypeModule>, Operand>> &&params);
  explicit CallInst(
      std::unique_ptr<TypeModule> &&resultType, const std::string &calleeName,
      std::vector<std::pair<std::unique_ptr<TypeModule>, Operand>> &&params);
  std::any accept(IRVisitor *visitor) override;
};

struct GEPInst : public Instruction {
  Operand::SSA resultPtr;
  std::unique_ptr<TypeModule> getObjType;
  Operand::SSA initialPtr;
  std::vector<Operand> indexOfElements;
  GEPInst(const Operand::SSA &result, std::unique_ptr<TypeModule> &&objectType,
          const Operand::SSA &initial, std::vector<Operand> &&indices);
  std::any accept(IRVisitor *visitor) override;
};

struct InsertValueInst : public Instruction {
  Operand::SSA resultPtr;
  std::unique_ptr<TypeModule> aggregateType;
  Operand::SSA aggregatePtr;
  std::unique_ptr<TypeModule> newElementType;
  Operand newElementValue;
  std::vector<std::size_t> indexOfElements;
  InsertValueInst(const Operand::SSA &result,
                  std::unique_ptr<TypeModule> &&aggregate,
                  const Operand::SSA &aggregateValue,
                  std::unique_ptr<TypeModule> &&elementType,
                  const Operand &elementValue,
                  std::vector<std::size_t> &&indices);
  std::any accept(IRVisitor *visitor) override;
};

struct ExtractValueInst : public Instruction {
  Operand::SSA resultPtr;
  std::unique_ptr<TypeModule> aggregateType;
  Operand::SSA aggregateValue;
  std::vector<std::size_t> indexOfElements;
  std::unique_ptr<TypeModule> extractType;
  ExtractValueInst(std::unique_ptr<TypeModule> &&extract,
                   const Operand::SSA &result,
                   std::unique_ptr<TypeModule> &&aggregate,
                   const Operand::SSA &aggregateValue,
                   std::vector<std::size_t> &&indices);
  std::any accept(IRVisitor *visitor) override;
};

struct Terminator : Instruction {
  virtual ~Terminator() = default;
};

struct BasicBlock {
  std::string blockName;
  std::vector<std::unique_ptr<PhiInst>> phis;
  std::vector<std::unique_ptr<Instruction>> insts;
  std::unique_ptr<Terminator> terminator;
  std::vector<BasicBlock *> predecessors;
  std::vector<BasicBlock *> successors;
  explicit BasicBlock(const std::string &name);
  std::any accept(IRVisitor *visitor);
};

struct BrInst : Terminator {
  BasicBlock *jumpTarget;
  explicit BrInst(BasicBlock *jumpTarget);
  std::any accept(IRVisitor *visitor) override;
};

struct CondBrInst : Terminator {
  Operand cond;
  BasicBlock *trueTarget;
  BasicBlock *falseTarget;
  CondBrInst(const Operand &cond, BasicBlock *trueTarget,
             BasicBlock *falseTarget);
  std::any accept(IRVisitor *visitor) override;
};

struct ReturnInst : Terminator {
  std::unique_ptr<TypeModule> returnType;
  std::optional<Operand> returnValue;
  std::any accept(IRVisitor *visitor) override;
  ReturnInst(std::unique_ptr<TypeModule> &&returnType);
  ReturnInst(std::unique_ptr<TypeModule> &&returnType,
             const Operand &returnValue);
};

enum class FunctionState {
  Declared,
  Defined,
};
struct FunctionModule : public Module {
  FunctionSymbol *symbol = nullptr;
  FunctionState state;
  std::string functionName;
  std::unique_ptr<TypeModule> returnType;
  std::vector<std::pair<std::unique_ptr<TypeModule>, Operand::SSA>> paramTypes;
  std::unordered_map<std::string, std::unique_ptr<BasicBlock>> basicBlocks;
  BasicBlock *entry = nullptr;
  bool hasCall = false;
  FunctionModule(FunctionSymbol *symbol);
  FunctionModule(
      FunctionState state, const std::string &funcName,
      std::unique_ptr<TypeModule> &&returnType,
      std::vector<std::pair<std::unique_ptr<TypeModule>, Operand::SSA>>
          &&paramTypes);
  std::any accept(IRVisitor *visitor) override;
};

struct IRModules : public Module {
  std::string targetTriple = "riscv32-unknown-elf";
  std::string dataLayout = "e-m:e-p:32:32-i64:64-n32-S128";
  std::vector<std::unique_ptr<StructModule>> structs;
  std::unordered_map<std::string, StructModule *> structModuleMap;
  std::vector<std::unique_ptr<FunctionModule>> functions;
  std::unordered_map<const FunctionSymbol *, FunctionModule *>
      functionModuleMap;
  const SemanticAnalyzer *analyzer;
  std::any accept(IRVisitor *visitor) override;
  IRModules(const SemanticAnalyzer *analyzer);
  void addRxItems(const SemanticAnalyzer *);
  TypeLayout layout(const TypeModule &type);
};

enum class SSAType {
  Value,
  Addr,
};

struct FunctionContextRecord {
  std::size_t addrCounter = 0;
  std::size_t valueCounter = 0;
  std::size_t basicBlockCounter = 0;
  std::unordered_map<const LocalSymbol *, Operand::SSA> localAddressMap;
  FunctionContextRecord() = default;
  Operand::SSA makeSSA(const std::string &name, SSAType kind);
  Operand::SSA makeSSA(SSAType kind);
  std::string generateBasicBlockName();
  void clear();
};

struct LoopContextRecord {
  BasicBlock *continueTarget = nullptr;
  BasicBlock *breakTarget = nullptr;
  std::optional<std::vector<std::pair<Operand, BasicBlock *>>> phiBlocks{};
  bool willExit = false;
};
class IRGenerator : public ASTBaseVisitor {
private:
  IRModules *modules = nullptr;
  FunctionContextRecord guard;
  BasicBlock *currentBlock = nullptr;
  FunctionModule *currentFunction = nullptr;
  std::deque<LoopContextRecord> loopContext;
  std::deque<FunctionModule *> pendingBuiltinFunctions;
  std::unordered_map<std::string, const Type &> pendingEqualFunctions;
  FunctionModule *getOrCreateFunction(FunctionSymbol *symbol);
  void beginFunction(FunctionModule *module,
                     const std::vector<std::string> &parameterNames);
  // Return the adjusted value or place address. A diverging expression
  // produces no operand.
  std::optional<Operand> emitValue(ExprNode *);
  std::optional<Operand> emitPlace(ExprNode *);
  Operand::SSA emitAlloc(const Operand &size, const Operand &alignment);
  Operand::SSA emitVecPtr(const Operand::SSA &self);
  Operand::SSA emitVecLength(const Operand::SSA &self);
  Operand::SSA emitVecCapacity(const Operand::SSA &self);
  void emitEqualFunction(const std::string &, const Type &);
  void registerEqualFunction(const std::string &, const Type &);
  bool generateIfExpr(IfExprNode *, BasicBlock *, const Operand &,
                      std::vector<std::pair<Operand, BasicBlock *>> *);

public:
  explicit IRGenerator(IRModules &modules);

  void generateBuiltinFunctions();

  void generateEqualFunctions();

  // Crate.
  std::any visitCrate(CrateNode *node) override;

  // Items.
  std::any visitFunctionDeclItem(FunctionDeclItemNode *node) override;

  std::any visitImplDeclItem(ImplDeclItemNode *node) override;

  // Statements.
  std::any visitEmptyStmt(EmptyStmtNode *node) override;

  std::any visitLetStmt(LetStmtNode *node) override;

  std::any visitExpressionStmt(ExpressionStmtNode *node) override;

  // Expressions without blocks.
  std::any visitUnitExpr(UnitExprNode *node) override;

  // Lower constants to immediate values and local bindings to addresses.
  std::any visitPathInExpr(PathInExprNode *node) override;

  std::any visitLiteralExpr(LiteralExprNode *node) override;

  std::any visitUnaryExpr(UnaryExprNode *node) override;

  std::any visitBinaryExpr(BinaryExprNode *node) override;

  std::any visitComparisonExpr(ComparisonExprNode *node) override;

  std::any visitLogicExpr(LogicExprNode *node) override;

  std::any visitCastExpr(CastExprNode *node) override;

  // Borrowing yields the address of the borrowed place.
  std::any visitBorrowExpr(BorrowExprNode *node) override;

  // The pointer value is the address of the dereferenced place.
  std::any visitDereferenceExpr(DereferenceExprNode *node) override;

  std::any visitAssignmentExpr(AssignmentExprNode *node) override;

  std::any visitConstExpr(ConstExprNode *node) override;

  std::any visitArrayExpr(ArrayExprNode *node) override;

  std::any visitIndexExpr(IndexExprNode *node) override;

  std::any visitStructExpr(StructExprNode *node) override;

  std::any visitCallExpr(CallExprNode *node) override;

  std::any visitMethodCallExpr(MethodCallExprNode *node) override;

  std::any visitReturnExpr(ReturnExprNode *node) override;

  std::any visitAccessExpr(AccessExprNode *node) override;

  std::any visitContinueExpr(ContinueExprNode *node) override;

  std::any visitBreakExpr(BreakExprNode *node) override;

  // Expressions with blocks.
  std::any visitBlockExpr(BlockExprNode *node) override;

  std::any visitIfExpr(IfExprNode *node) override;

  std::any visitInfiniteLoopExpr(InfiniteLoopExprNode *node) override;

  std::any visitPredicateLoopExpr(PredicateLoopExprNode *node) override;
};
