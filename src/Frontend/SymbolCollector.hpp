#pragma once

#include "AST.hpp"
#include "ASTBaseVisitor.hpp"
#include <bitset>
#include <cstddef>
#include <iosfwd>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

enum class TypeKind {
  I32,
  U32,
  Isize,
  Usize,
  Bool,
  Unit,
  Never,
  Error,
  MutReference,
  ImmutReference,
  Vec,
  Box,
  Array,
  Struct,
  Function,
};

enum class EvaluatedState {
  NotAccess,
  Evaluating,
  Evaluated,
};

enum class BuiltinTrait {
  Copy,
  Clone,
  PartialEq,
  Eq,
};

enum class ReceiverKind { None, Value, Shared, Mutable };

enum class FunctionKind {
  Normal,
  Clone,
  Len,
  New,
  IsEmpty,
  Push,
  Remove,
};

struct ConstValue {
  ConstExprNode *ctx = nullptr; // Array length expression saved for evaluation.
  EvaluatedState state =
      EvaluatedState::NotAccess; // Track progress during constant evaluation.
  std::variant<std::monostate, long long, bool> value =
      std::monostate{}; // On RV32, long long can represent every integer
                        // constant from the smallest signed i32 value
                        // through the largest unsigned usize value.
  ConstValue() = default;
  ConstValue(ConstValue &&other);
  ConstValue(const ConstValue &other);
  ConstValue &operator=(const ConstValue &other);
  ConstValue &operator=(ConstValue &&other);
};

struct FunctionSymbol;

struct Type {
  TypeKind kind;
  Position pos{}; // Synthetic types have a zero-initialized source range.
  std::optional<std::string> structName;
  std::optional<ConstValue> arrayLen;
  std::optional<FunctionSymbol *> functionSymbol;
  std::unique_ptr<Type>
      elementType; // Inner type of a reference, array, Vec, or Box.
  Type() = default;
  explicit Type(TypeKind kind, const Position &pos = {});
  explicit Type(const std::string &name);
  Type(const Type &other);
  Type &operator=(const Type &other);
  Type(Type &&) noexcept = default;
  Type &operator=(Type &&) noexcept = default;
  bool operator==(const Type &other) const;
};

struct LocalSymbol {
  Position varPos;
  std::string varName;
  bool isMut;
  Type varType;
  LocalSymbol(const Position &pos, const std::string &name, bool isMut,
              const Type &type);
};

class BuiltInNames {
private:
  static const std::unordered_set<std::string> typeBuiltInNames;
  static const std::unordered_set<std::string> valueBuiltInNames;
  static const std::unordered_set<std::string> deriveBuiltInNames;

public:
  // Return false for reserved type and trait names.
  static bool checkTypeName(const std::string &type);
  // Return false for built-in functions in the value namespace.
  static bool checkValueName(const std::string &value);
  // Only supported built-in traits can appear in `derive`.
  static bool isValidDerive(const std::string &derive);
};

enum class SymbolType {
  Function,
  Struct,
  Constant,
  Implementation,
};

struct GlobalSymbol {
  SymbolType type;
  Position pos{};
  explicit GlobalSymbol(SymbolType symbolType);
  virtual ~GlobalSymbol() = default;
};

struct StructSymbol : GlobalSymbol {
  enum class DependencyCheckState {
    NotAccess,
    checking,
    checked,
  };
  std::bitset<4> outAttribute; // Requested traits in BuiltinTrait order.
  std::bitset<4> traitValid;
  std::string name;
  std::vector<std::string> layoutFields;
  std::unordered_map<std::string, std::size_t> fieldIndices;
  std::unordered_map<std::string, Type> structFields;
  std::unordered_map<std::string, std::unique_ptr<GlobalSymbol>> structSymbols;
  std::vector<StructSymbol *> dependency;
  std::vector<StructSymbol *> copyDependOnThis;
  std::vector<StructSymbol *> cloneDependOnThis;
  std::vector<StructSymbol *> partialEqDependOnThis;
  std::vector<StructSymbol *> eqDependOnThis;
  DependencyCheckState dependencyChecked =
      StructSymbol::DependencyCheckState::NotAccess;
  StructSymbol(const std::string &structName);

private:
  std::optional<std::string_view> checkTraitDepend(const Type &type,
                                                   BuiltinTrait trait);

public:
  std::optional<std::string_view> checkCopyDepend(const Type &type);
  std::optional<std::string_view> checkCloneDepend(const Type &type);
  std::optional<std::string_view> checkPartialEqDepend(const Type &type);
  std::optional<std::string_view> checkEqDepend(const Type &type);
};

struct FunctionSymbol : GlobalSymbol {
  FunctionKind kind = FunctionKind::Normal;
  std::string name;
  std::string mangledName;
  Type functionalType;
  Type returnType;
  std::vector<Type> paramTypes;
  ReceiverKind receiver = ReceiverKind::None;
  StructSymbol *owner = nullptr;
  FunctionSymbol(const std::string &funcName);
  FunctionSymbol(const std::string &funcName, const Type &returnType,
                 const std::vector<Type> &funcParams);
  FunctionSymbol(const std::string &funcName,
                 const std::vector<Type> &funcParams);
  FunctionSymbol(FunctionSymbol &&other) noexcept;
};

struct ConstantSymbol : GlobalSymbol {
  std::string name;
  Type constantType;
  ConstantDeclItemNode *node = nullptr;
  ConstantSymbol *dependency = nullptr;
  ConstValue value;
  ConstantSymbol(const std::string &constantName, const Type &constantType);
};
struct ImplSymbol : GlobalSymbol {
  std::vector<Position> itemPos;
  std::string name;
  std::vector<std::unique_ptr<GlobalSymbol>> associateSymbols;
  ImplSymbol();
};

class SymbolTable {
public:
  std::unordered_map<std::string, std::unique_ptr<GlobalSymbol>> valueNameSpace;

  std::unordered_map<std::string, std::unique_ptr<GlobalSymbol>> typeNameSpace;

  std::vector<std::pair<std::string, ImplSymbol>> implementations;
};

class DiagnosticError {
private:
  std::map<Position, std::string> diagnostics;

public:
  void occur(const Position &pos, const std::string &text);
  bool hasError() const;
  std::size_t size() const;
  const std::map<Position, std::string> &all() const;
  void report(std::ostream &out) const;
};

class SymbolCollector : public ASTBaseVisitor {
public:
  SymbolTable table;
  DiagnosticError error;
  // Crate.
  virtual std::any visitCrate(CrateNode *node) override;
  // Items.
  virtual std::any visitFunctionDeclItem(FunctionDeclItemNode *node) override;

  virtual std::any visitStructDeclItem(StructDeclItemNode *node) override;

  virtual std::any visitConstantDeclItem(ConstantDeclItemNode *node) override;

  virtual std::any visitImplDeclItem(ImplDeclItemNode *node) override;

  // Types.
  virtual std::any visitUnitType(UnitTypeNode *node) override;

  virtual std::any visitPathInType(PathInTypeNode *node) override;

  virtual std::any visitReferenceType(ReferenceTypeNode *node) override;

  virtual std::any visitArrayType(ArrayTypeNode *node) override;
};
