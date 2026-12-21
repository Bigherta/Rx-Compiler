#pragma once
#include <any>
#include <cctype>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

struct Position {
  std::size_t startLine;
  std::size_t startColumn;
  std::size_t endLine;
  std::size_t endColumn;
  bool operator==(const Position &other) const;
  bool operator<(const Position &other) const;
}; // Source ranges use the half-open interval [start, end).

enum class NodeKind {
  // Crate and outer attributes.
  Crate,
  OuterAttribute,

  // Types.
  UnitType,
  PathInType,
  ReferenceType,
  ArrayType,

  // Items.
  FunctionDeclItem,
  StructDeclItem,
  ConstantDeclItem,
  ImplDeclItem,

  // Statements.
  EmptyStmt,
  LetStmt,
  ExpressionStmt,

  // Expressions without blocks.
  UnitExpr,
  PathInExpr,
  LiteralExpr,
  UnaryExpr,
  BinaryExpr,
  ComparisonExpr,
  LogicExpr,
  CastExpr,
  BorrowExpr,
  DereferenceExpr,
  AssignmentExpr,
  MagnitudeExpr,
  ConstExpr,
  ArrayExpr,
  IndexExpr,
  StructExpr,
  CallExpr,
  MethodCallExpr,
  ReturnExpr,
  AccessExpr,
  ContinueExpr,
  BreakExpr,

  // Expressions with blocks.
  BlockExpr,
  IfExpr,
  InfiniteLoopExpr,
  PredicateLoopExpr,
};

class ASTVisitor;

class ASTNode {
public:
  NodeKind kind;
  Position pos;
  ASTNode(const Position &pos);
  ASTNode(Position &&pos);
  virtual ~ASTNode() = default;
  virtual std::any accept(ASTVisitor *visitor) = 0;
};

struct TypeSemantic;
class TypeNode : public ASTNode {
public:
  std::unique_ptr<TypeSemantic> semantic;
  TypeNode(const Position &pos);
  TypeNode(TypeNode &&) noexcept;
  TypeNode &operator=(TypeNode &&) noexcept;
  virtual ~TypeNode();
};

class ItemNode : public ASTNode {
public:
  using ASTNode::ASTNode;
  virtual ~ItemNode() = default;
};

struct ExprSemantic;
class ExprNode : public ASTNode {
public:
  std::unique_ptr<ExprSemantic> semantic;
  ExprNode(const Position &pos);
  ExprNode(ExprNode &&) noexcept;
  ExprNode &operator=(ExprNode &&) noexcept;
  virtual ~ExprNode();
};

class ExprWithBlockNode : public ExprNode {
public:
  using ExprNode::ExprNode;
  ExprWithBlockNode(ExprWithBlockNode &&) noexcept = default;
  ExprWithBlockNode &operator=(ExprWithBlockNode &&) noexcept = default;
  virtual ~ExprWithBlockNode() = default;
};

class ExprWithoutBlockNode : public ExprNode {
public:
  using ExprNode::ExprNode;
  ExprWithoutBlockNode(ExprWithoutBlockNode &&) noexcept = default;
  ExprWithoutBlockNode &operator=(ExprWithoutBlockNode &&) noexcept = default;
  virtual ~ExprWithoutBlockNode() = default;
};

struct StmtSemantic;
class StmtNode : public ASTNode {
public:
  std::unique_ptr<StmtSemantic> semantic;
  StmtNode(const Position &pos);
  StmtNode(StmtNode &&) noexcept;
  StmtNode &operator=(StmtNode &&) noexcept;
  virtual ~StmtNode();
};

struct GenericArg {
  std::unique_ptr<TypeNode> genericArgType;
  GenericArg(std::unique_ptr<TypeNode> type);
};

struct GenericArgs {
  std::vector<GenericArg> genericArgs;
  bool hasLifeTime = false;
};

struct PathSegment {
  std::string pathIdentSegment; // An identifier, `self`, or `Self`.
  GenericArgs args;
  PathSegment() = default;
  PathSegment(PathSegment &&) noexcept = default;
  PathSegment &operator=(PathSegment &&) noexcept = default;
};

struct PathNode {
  std::vector<PathSegment> segments;
};

class UnitTypeNode : public TypeNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  UnitTypeNode(const Position &pos);
};

enum class ContainerTypeKeyword {
  vec,
  box,
};

class PathInTypeNode : public TypeNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  PathNode path;
  PathInTypeNode(const Position &pos);
};

class ReferenceTypeNode : public TypeNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  bool isMut;
  std::unique_ptr<TypeNode> refType;
  ReferenceTypeNode(const Position &pos, bool isMutable,
                    std::unique_ptr<TypeNode> type);
};

enum class Attribute {
  Copy,
  Clone,
  PartialEq,
  Eq,
};
class OuterAttributeNode : public ASTNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  std::vector<Attribute> outerAttributes;
  OuterAttributeNode(const Position &pos, std::vector<Attribute> &&attributes);
};
class UnitExprNode : public ExprWithoutBlockNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  UnitExprNode(const Position &pos);
};

class PathInExprNode : public ExprWithoutBlockNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  PathNode path;
  PathInExprNode(const Position &pos);
  PathInExprNode(PathInExprNode &&) noexcept;
  PathInExprNode &operator=(PathInExprNode &&) noexcept;
  virtual ~PathInExprNode();
};

class LiteralExprNode : public ExprWithoutBlockNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  std::string literalValue;
  LiteralExprNode(const Position &pos, const std::string &value);
};

enum class UnaryOperator {
  NEG,
  NOT,
};

class UnaryExprNode : public ExprWithoutBlockNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  UnaryOperator op;
  std::unique_ptr<ExprNode> childExpr;
  UnaryExprNode(const Position &pos, UnaryOperator op,
                std::unique_ptr<ExprNode> expr);
};

enum class BinaryOperator {
  Add,
  Sub,
  Mul,
  Div,
  Mod,

  BitAnd,
  BitOr,
  BitXor,

  ShiftLeft,
  ShiftRight
};

class BinaryExprNode : public ExprWithoutBlockNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  BinaryOperator op;
  std::unique_ptr<ExprNode> leftChildExpr;
  std::unique_ptr<ExprNode> rightChildExpr;
  BinaryExprNode(const Position &pos, BinaryOperator op,
                 std::unique_ptr<ExprNode> leftExpr,
                 std::unique_ptr<ExprNode> rightExpr);
};

enum class ComparisonOperator {
  equal,
  notEqual,
  greaterThan,
  lessThan,
  greaterThanOrEqual,
  lessThanOrEqual,
};

class ComparisonExprNode : public ExprWithoutBlockNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  ComparisonOperator op;
  std::unique_ptr<ExprNode> leftChildExpr;
  std::unique_ptr<ExprNode> rightChildExpr;
  ComparisonExprNode(const Position &pos, ComparisonOperator op,
                     std::unique_ptr<ExprNode> leftExpr,
                     std::unique_ptr<ExprNode> rightExpr);
};

enum class LogicOperator {
  LogicAnd,
  LogicOr,
};

class LogicExprNode : public ExprWithoutBlockNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  LogicOperator op;
  std::unique_ptr<ExprNode> leftChildExpr;
  std::unique_ptr<ExprNode> rightChildExpr;
  LogicExprNode(const Position &pos, LogicOperator op,
                std::unique_ptr<ExprNode> leftExpr,
                std::unique_ptr<ExprNode> rightExpr);
};

class CastExprNode : public ExprWithoutBlockNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  std::unique_ptr<TypeNode> castType;
  std::unique_ptr<ExprNode> castValue;
  CastExprNode(const Position &pos, std::unique_ptr<TypeNode> type,
               std::unique_ptr<ExprNode> value);
};

class BorrowExprNode : public ExprWithoutBlockNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  bool isMut;
  std::unique_ptr<ExprNode> borrowExpr;
  BorrowExprNode(const Position &pos, bool isMut,
                 std::unique_ptr<ExprNode> expr);
};

class DereferenceExprNode : public ExprWithoutBlockNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  std::unique_ptr<ExprNode> dereferenceExpr;
  DereferenceExprNode(const Position &pos, std::unique_ptr<ExprNode> expr);
};

enum class AssignmentOperator {
  Assignment,
  additionAssignment,
  subtractionAssignment,
  multiplicationAssignment,
  divisionAssignment,
  moduloAssignment,
  ANDAssignment,
  ORAssignment,
  XORAssignment,
  leftShiftAssignment,
  rightShiftAssignment,
};
class AssignmentExprNode : public ExprWithoutBlockNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  std::unique_ptr<ExprNode> leftChildExpr;
  std::unique_ptr<ExprNode> rightChildExpr;
  AssignmentOperator assignmentOp;
  AssignmentExprNode(const Position &pos, AssignmentOperator op,
                     std::unique_ptr<ExprNode> leftExpr,
                     std::unique_ptr<ExprNode> rightExpr);
};

class MagnitudeExprNode : public ExprWithoutBlockNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  std::variant<std::string, std::unique_ptr<PathInExprNode>> magnitude;
  MagnitudeExprNode(const Position &pos);
};

class ConstExprNode : public ExprWithoutBlockNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  bool isNegative;
  std::variant<std::unique_ptr<LiteralExprNode>,
               std::unique_ptr<PathInExprNode>,
               std::unique_ptr<MagnitudeExprNode>>
      constValue;
  ConstExprNode(const Position &pos, bool isNeg);
};

class ArrayTypeNode : public TypeNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  std::unique_ptr<TypeNode> typeParam;
  std::unique_ptr<ConstExprNode> length;
  ArrayTypeNode(const Position &pos, std::unique_ptr<TypeNode> param,
                std::unique_ptr<ConstExprNode> len);
};

class ArrayExprNode : public ExprWithoutBlockNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  std::variant<
      std::vector<std::unique_ptr<ExprNode>>,
      std::pair<std::unique_ptr<ExprNode>, std::unique_ptr<ConstExprNode>>>
      arrayEntries;
  ArrayExprNode(const Position &pos);
};

class PostfixExprNode : public ExprWithoutBlockNode {
public:
  using ExprWithoutBlockNode::ExprWithoutBlockNode;
};

class IndexExprNode : public PostfixExprNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  std::unique_ptr<ExprNode> arrayExpr;
  std::unique_ptr<ExprNode> indexExpr;
  IndexExprNode(const Position &pos, std::unique_ptr<ExprNode> arrayExpr,
                std::unique_ptr<ExprNode> indexExpr);
};

struct StructExprField {
  std::string identifier;
  std::unique_ptr<ExprNode> fieldExpr;
  StructExprField() = default;
  StructExprField(StructExprField &&) noexcept = default;
  StructExprField &operator=(StructExprField &&) noexcept = default;
};

class StructExprNode : public ExprWithoutBlockNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  std::unique_ptr<PathInExprNode> path;
  std::vector<StructExprField> structExprFields;
  StructExprNode(const Position &pos, std::unique_ptr<PathInExprNode> path);
};

class CallExprNode : public PostfixExprNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  std::unique_ptr<ExprNode> callee;
  std::vector<std::unique_ptr<ExprNode>> callParams;
  CallExprNode(const Position &pos, std::unique_ptr<ExprNode> callee);
};

class MethodCallExprNode : public PostfixExprNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  std::unique_ptr<ExprNode> callee;
  PathSegment callMethod;
  std::vector<std::unique_ptr<ExprNode>> callParams;
  MethodCallExprNode(const Position &pos, std::unique_ptr<ExprNode> callee,
                     PathSegment &&seg);
};

class ReturnExprNode : public ExprWithoutBlockNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  std::optional<std::unique_ptr<ExprNode>> returnValue;
  ReturnExprNode(const Position &pos);
  ReturnExprNode(const Position &pos, std::unique_ptr<ExprNode> value);
};

class AccessExprNode : public ExprWithoutBlockNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  std::unique_ptr<ExprNode> accessObject;
  std::string identifier;
  AccessExprNode(const Position &pos, std::unique_ptr<ExprNode> obj,
                 const std::string &name);
};

class ContinueExprNode : public ExprWithoutBlockNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  ContinueExprNode(const Position &pos);
};

class BreakExprNode : public ExprWithoutBlockNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  std::unique_ptr<ExprNode> loopValue;
  // A while loop permits bare `break` but rejects `break ()`.
  bool hasExplicitValue;
  BreakExprNode(const Position &pos);
  BreakExprNode(const Position &pos, std::unique_ptr<ExprNode> value);
};

class EmptyStmtNode : public StmtNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  EmptyStmtNode(const Position &pos);
};

class LetStmtNode : public StmtNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  bool isMut;
  std::string identifier;
  std::optional<std::unique_ptr<TypeNode>> type;
  std::unique_ptr<ExprNode> value;
  LetStmtNode(const Position &pos, bool isMutable,
              std::unique_ptr<ExprNode> valueExpr);
};

class ExpressionStmtNode : public StmtNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  std::unique_ptr<ExprNode> expr;
  bool hasSemicolon;
  ExpressionStmtNode(const Position &pos);
};

class BlockExprNode : public ExprWithBlockNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  std::vector<std::unique_ptr<StmtNode>> statements;
  std::optional<std::unique_ptr<ExprNode>>
      tailExpr; // The tail expression, if present, supplies the block's value.
  BlockExprNode(const Position &pos);
};

class IfExprNode : public ExprWithBlockNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  std::unique_ptr<ExprNode> conditions;
  std::unique_ptr<BlockExprNode> body;
  std::optional<std::unique_ptr<BlockExprNode>> elseExpr;
  std::optional<std::unique_ptr<IfExprNode>> elseIfExpr;
  IfExprNode(const Position &pos, std::unique_ptr<ExprNode> cond,
             std::unique_ptr<BlockExprNode> body);
  IfExprNode(IfExprNode &&) noexcept = default;
  IfExprNode &operator=(IfExprNode &&) noexcept = default;
};

class InfiniteLoopExprNode : public ExprWithBlockNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  std::unique_ptr<BlockExprNode> body;
  InfiniteLoopExprNode(const Position &pos);
};

class PredicateLoopExprNode : public ExprWithBlockNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  std::unique_ptr<ExprNode> conditions;
  std::unique_ptr<BlockExprNode> body;
  PredicateLoopExprNode(const Position &pos);
};

class CrateNode : public ASTNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  std::vector<std::unique_ptr<ItemNode>> items;
  CrateNode(const Position &pos);
};
struct LocalSymbol;
struct FunctionSymbol;
struct SelfParam {
  bool isRef;
  bool isMut;
  const  LocalSymbol* paramSymbol = nullptr;
};
struct FunctionParam {
  bool isMut;
  std::string identifier;
  std::unique_ptr<TypeNode> paramType;
  const  LocalSymbol* paramSymbol = nullptr;
};
class FunctionDeclItemNode : public ItemNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  // The symbol table owns the function symbol referenced here.
  const FunctionSymbol *functionSymbol = nullptr;
  std::string identifier;
  GenericArgs args;
  std::optional<std::unique_ptr<TypeNode>> returnType;
  std::optional<SelfParam> selfParam;
  std::vector<FunctionParam> functionParam;
  std::unique_ptr<BlockExprNode> functionBody;
  FunctionDeclItemNode(const Position &pos, const std::string &name,
                       std::unique_ptr<BlockExprNode> expr);
};

struct StructField {
  std::string identifier;
  std::unique_ptr<TypeNode> fieldType;
};

class StructDeclItemNode : public ItemNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  std::vector<std::unique_ptr<OuterAttributeNode>> outerAttribute;
  std::string identifier;
  std::vector<StructField> structFields;
  StructDeclItemNode(const Position &pos, const std::string &name);
};

class ConstantDeclItemNode : public ItemNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  std::string identifier;
  std::unique_ptr<TypeNode> constType;
  std::unique_ptr<ConstExprNode> constValue;
  ConstantDeclItemNode(const Position &pos, const std::string &name,
                       std::unique_ptr<TypeNode> type,
                       std::unique_ptr<ConstExprNode> value);
};

class ImplDeclItemNode : public ItemNode {
public:
  virtual std::any accept(ASTVisitor *visitor) override;
  std::unique_ptr<TypeNode> implType;
  std::vector<std::variant<std::unique_ptr<ConstantDeclItemNode>,
                           std::unique_ptr<FunctionDeclItemNode>>>
      associatedItems;
  ImplDeclItemNode(const Position &pos);
};
