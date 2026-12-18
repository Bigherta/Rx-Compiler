#include "AST.hpp"
#include "../Frontend/ASTVisitor.hpp"
#include "../Frontend/SemanticResult.hpp"

bool position::operator==(const position &other) const {
  return startLine == other.startLine && startColumn == other.startColumn &&
         endLine == other.endLine && endColumn == other.endColumn;
}

bool position::operator<(const position &other) const {
  if (startLine != other.startLine) {
    return startLine < other.startLine;
  } else if (startColumn != other.startColumn) {
    return startColumn < other.startColumn;
  } else if (endLine != other.endLine) {
    return endLine < other.endLine;
  } else {
    return endColumn < other.endColumn;
  }
}

ASTNode::ASTNode(const position &pos) : pos(pos) {}

ASTNode::ASTNode(position &&pos) : pos(std::move(pos)) {}

TypeNode::TypeNode(const position &pos) : ASTNode(pos) {}

TypeNode::TypeNode(TypeNode &&) noexcept = default;

TypeNode &TypeNode::operator=(TypeNode &&) noexcept = default;

// The out-of-line destructor is TypeNode's key function. Defining it here
// ensures that this translation unit emits the vtable and type information.
TypeNode::~TypeNode() = default;

ExprNode::ExprNode(const position &pos) : ASTNode(pos) {}

ExprNode::ExprNode(ExprNode &&) noexcept = default;

ExprNode &ExprNode::operator=(ExprNode &&) noexcept = default;

ExprNode::~ExprNode() = default;

StmtNode::StmtNode(const position &pos) : ASTNode(pos) {}

StmtNode::StmtNode(StmtNode &&) noexcept = default;

StmtNode &StmtNode::operator=(StmtNode &&) noexcept = default;

StmtNode::~StmtNode() = default;

PathInExprNode::PathInExprNode(const position &pos)
    : ExprWithoutBlockNode(pos) {
  kind = nodeKind::PathInExpr;
}

PathInExprNode::PathInExprNode(PathInExprNode &&) noexcept = default;

PathInExprNode &PathInExprNode::operator=(PathInExprNode &&) noexcept = default;

PathInExprNode::~PathInExprNode() = default;

GenericArg::GenericArg(std::unique_ptr<TypeNode> type)
    : genericArgType(std::move(type)) {}

UnitTypeNode::UnitTypeNode(const position &pos) : TypeNode(pos) {
  kind = nodeKind::UnitType;
}

PathInTypeNode::PathInTypeNode(const position &pos) : TypeNode(pos) {
  kind = nodeKind::PathInType;
}

ReferenceTypeNode::ReferenceTypeNode(const position &pos, bool isMutable,
                                     std::unique_ptr<TypeNode> type)
    : TypeNode(pos), isMut(isMutable), refType(std::move(type)) {
  this->kind = nodeKind::ReferenceType;
}

OuterAttributeNode::OuterAttributeNode(const position &pos,
                                       std::vector<Attribute> &&attributes)
    : ASTNode(pos) {
  outerAttributes = std::move(attributes);
  kind = nodeKind::OuterAttribute;
}

UnitExprNode::UnitExprNode(const position &pos) : ExprWithoutBlockNode(pos) {
  kind = nodeKind::UnitExpr;
}

LiteralExprNode::LiteralExprNode(const position &pos, const std::string &value)
    : ExprWithoutBlockNode(pos), literalValue(value) {
  kind = nodeKind::LiteralExpr;
}

UnaryExprNode::UnaryExprNode(const position &pos, UnaryOperator op,
                             std::unique_ptr<ExprNode> expr)
    : ExprWithoutBlockNode(pos), op(op), childExpr(std::move(expr)) {
  kind = nodeKind::UnaryExpr;
}

BinaryExprNode::BinaryExprNode(const position &pos, BinaryOperator op,
                               std::unique_ptr<ExprNode> leftExpr,
                               std::unique_ptr<ExprNode> rightExpr)
    : ExprWithoutBlockNode(pos), op(op), leftChildExpr(std::move(leftExpr)),
      rightChildExpr(std::move(rightExpr)) {
  kind = nodeKind::BinaryExpr;
}

ComparisonExprNode::ComparisonExprNode(const position &pos,
                                       ComparisonOperator op,
                                       std::unique_ptr<ExprNode> leftExpr,
                                       std::unique_ptr<ExprNode> rightExpr)
    : ExprWithoutBlockNode(pos), op(op), leftChildExpr(std::move(leftExpr)),
      rightChildExpr(std::move(rightExpr)) {
  kind = nodeKind::ComparisonExpr;
}

LogicExprNode::LogicExprNode(const position &pos, LogicOperator op,
                             std::unique_ptr<ExprNode> leftExpr,
                             std::unique_ptr<ExprNode> rightExpr)
    : ExprWithoutBlockNode(pos), op(op), leftChildExpr(std::move(leftExpr)),
      rightChildExpr(std::move(rightExpr)) {
  kind = nodeKind::LogicExpr;
}

CastExprNode::CastExprNode(const position &pos, std::unique_ptr<TypeNode> type,
                           std::unique_ptr<ExprNode> value)
    : ExprWithoutBlockNode(pos), castType(std::move(type)),
      castValue(std::move(value)) {
  kind = nodeKind::CastExpr;
}

BorrowExprNode::BorrowExprNode(const position &pos, bool isMut,
                               std::unique_ptr<ExprNode> expr)
    : ExprWithoutBlockNode(pos), isMut(isMut), borrowExpr(std::move(expr)) {
  kind = nodeKind::BorrowExpr;
}

DereferenceExprNode::DereferenceExprNode(const position &pos,
                                         std::unique_ptr<ExprNode> expr)
    : ExprWithoutBlockNode(pos), dereferenceExpr(std::move(expr)) {
  kind = nodeKind::DereferenceExpr;
}

AssignmentExprNode::AssignmentExprNode(const position &pos,
                                       AssignmentOperator op,
                                       std::unique_ptr<ExprNode> leftExpr,
                                       std::unique_ptr<ExprNode> rightExpr)
    : ExprWithoutBlockNode(pos), leftChildExpr(std::move(leftExpr)),
      rightChildExpr(std::move(rightExpr)), assignmentOp(op) {
  kind = nodeKind::AssignmentExpr;
}

MagnitudeExprNode::MagnitudeExprNode(const position &pos)
    : ExprWithoutBlockNode(pos) {
  kind = nodeKind::MagnitudeExpr;
}

ConstExprNode::ConstExprNode(const position &pos, bool isNeg)
    : ExprWithoutBlockNode(pos), isNegative(isNeg) {
  kind = nodeKind::ConstExpr;
}

ArrayTypeNode::ArrayTypeNode(const position &pos,
                             std::unique_ptr<TypeNode> param,
                             std::unique_ptr<ConstExprNode> len)
    : TypeNode(pos), typeParam(std::move(param)), length(std::move(len)) {
  kind = nodeKind::ArrayType;
}

ArrayExprNode::ArrayExprNode(const position &pos) : ExprWithoutBlockNode(pos) {
  kind = nodeKind::ArrayExpr;
}

IndexExprNode::IndexExprNode(const position &pos,
                             std::unique_ptr<ExprNode> arrayExpr,
                             std::unique_ptr<ExprNode> indexExpr)
    : PostfixExprNode(pos), arrayExpr(std::move(arrayExpr)),
      indexExpr(std::move(indexExpr)) {
  kind = nodeKind::IndexExpr;
}

StructExprNode::StructExprNode(const position &pos,
                               std::unique_ptr<PathInExprNode> path)
    : ExprWithoutBlockNode(pos), path(std::move(path)) {
  kind = nodeKind::StructExpr;
}

CallExprNode::CallExprNode(const position &pos,
                           std::unique_ptr<ExprNode> callee)
    : PostfixExprNode(pos), callee(std::move(callee)) {
  kind = nodeKind::CallExpr;
}

MethodCallExprNode::MethodCallExprNode(const position &pos,
                                       std::unique_ptr<ExprNode> callee,
                                       PathSegment &&seg)
    : PostfixExprNode(pos), callee(std::move(callee)),
      callMethod(std::move(seg)) {
  kind = nodeKind::MethodCallExpr;
}

ReturnExprNode::ReturnExprNode(const position &pos)
    : ExprWithoutBlockNode(pos), returnValue(std::nullopt) {
  kind = nodeKind::ReturnExpr;
}

ReturnExprNode::ReturnExprNode(const position &pos,
                               std::unique_ptr<ExprNode> value)
    : ExprWithoutBlockNode(pos), returnValue(std::move(value)) {
  kind = nodeKind::ReturnExpr;
}

AccessExprNode::AccessExprNode(const position &pos,
                               std::unique_ptr<ExprNode> obj,
                               const std::string &name)
    : ExprWithoutBlockNode(pos), accessObject(std::move(obj)),
      identifier(name) {
  kind = nodeKind::AccessExpr;
}

ContinueExprNode::ContinueExprNode(const position &pos)
    : ExprWithoutBlockNode(pos) {
  kind = nodeKind::ContinueExpr;
}

BreakExprNode::BreakExprNode(const position &pos)
    : ExprWithoutBlockNode(pos), loopValue(std::make_unique<UnitExprNode>(pos)),
      hasExplicitValue(false) {
  kind = nodeKind::BreakExpr;
}

BreakExprNode::BreakExprNode(const position &pos,
                             std::unique_ptr<ExprNode> value)
    : ExprWithoutBlockNode(pos), loopValue(std::move(value)),
      hasExplicitValue(true) {
  kind = nodeKind::BreakExpr;
}

EmptyStmtNode::EmptyStmtNode(const position &pos) : StmtNode(pos) {
  kind = nodeKind::EmptyStmt;
}

LetStmtNode::LetStmtNode(const position &pos, bool isMutable,
                         std::unique_ptr<ExprNode> valueExpr)
    : StmtNode(pos), isMut(isMutable), value(std::move(valueExpr)) {
  kind = nodeKind::LetStmt;
}

ExpressionStmtNode::ExpressionStmtNode(const position &pos) : StmtNode(pos) {
  kind = nodeKind::ExpressionStmt;
}

BlockExprNode::BlockExprNode(const position &pos) : ExprWithBlockNode(pos) {
  kind = nodeKind::BlockExpr;
}

IfExprNode::IfExprNode(const position &pos, std::unique_ptr<ExprNode> cond,
                       std::unique_ptr<BlockExprNode> body)
    : ExprWithBlockNode(pos), conditions(std::move(cond)),
      body(std::move(body)) {
  elseExpr = std::nullopt;
  elseIfExpr = std::nullopt;
  kind = nodeKind::IfExpr;
}

InfiniteLoopExprNode::InfiniteLoopExprNode(const position &pos)
    : ExprWithBlockNode(pos) {
  kind = nodeKind::InfiniteLoopExpr;
}

PredicateLoopExprNode::PredicateLoopExprNode(const position &pos)
    : ExprWithBlockNode(pos) {
  kind = nodeKind::PredicateLoopExpr;
}

CrateNode::CrateNode(const position &pos) : ASTNode(pos) {
  kind = nodeKind::Crate;
}

FunctionDeclItemNode::FunctionDeclItemNode(const position &pos,
                                           const std::string &name,
                                           std::unique_ptr<BlockExprNode> expr)
    : ItemNode(pos), identifier(name), functionBody(std::move(expr)) {
  kind = nodeKind::FunctionDeclItem;
}

StructDeclItemNode::StructDeclItemNode(const position &pos,
                                       const std::string &name)
    : ItemNode(pos), identifier(name) {
  kind = nodeKind::StructDeclItem;
}

ConstantDeclItemNode::ConstantDeclItemNode(const position &pos,
                                           const std::string &name,
                                           std::unique_ptr<TypeNode> type,
                                           std::unique_ptr<ConstExprNode> value)
    : ItemNode(pos), identifier(name), constType(std::move(type)),
      constValue(std::move(value)) {
  kind = nodeKind::ConstantDeclItem;
}

ImplDeclItemNode::ImplDeclItemNode(const position &pos) : ItemNode(pos) {
  kind = nodeKind::ImplDeclItem;
}

std::any CrateNode::accept(ASTVisitor *visitor) {
  return visitor->visitCrate(this);
}

std::any OuterAttributeNode::accept(ASTVisitor *visitor) {
  return visitor->visitOuterAttribute(this);
}

std::any UnitTypeNode::accept(ASTVisitor *visitor) {
  return visitor->visitUnitType(this);
}

std::any PathInTypeNode::accept(ASTVisitor *visitor) {
  return visitor->visitPathInType(this);
}

std::any ReferenceTypeNode::accept(ASTVisitor *visitor) {
  return visitor->visitReferenceType(this);
}

std::any ArrayTypeNode::accept(ASTVisitor *visitor) {
  return visitor->visitArrayType(this);
}

std::any FunctionDeclItemNode::accept(ASTVisitor *visitor) {
  return visitor->visitFunctionDeclItem(this);
}

std::any StructDeclItemNode::accept(ASTVisitor *visitor) {
  return visitor->visitStructDeclItem(this);
}

std::any ConstantDeclItemNode::accept(ASTVisitor *visitor) {
  return visitor->visitConstantDeclItem(this);
}

std::any ImplDeclItemNode::accept(ASTVisitor *visitor) {
  return visitor->visitImplDeclItem(this);
}

std::any EmptyStmtNode::accept(ASTVisitor *visitor) {
  return visitor->visitEmptyStmt(this);
}

std::any LetStmtNode::accept(ASTVisitor *visitor) {
  return visitor->visitLetStmt(this);
}

std::any ExpressionStmtNode::accept(ASTVisitor *visitor) {
  return visitor->visitExpressionStmt(this);
}

std::any UnitExprNode::accept(ASTVisitor *visitor) {
  return visitor->visitUnitExpr(this);
}

std::any PathInExprNode::accept(ASTVisitor *visitor) {
  return visitor->visitPathInExpr(this);
}

std::any LiteralExprNode::accept(ASTVisitor *visitor) {
  return visitor->visitLiteralExpr(this);
}

std::any UnaryExprNode::accept(ASTVisitor *visitor) {
  return visitor->visitUnaryExpr(this);
}

std::any BinaryExprNode::accept(ASTVisitor *visitor) {
  return visitor->visitBinaryExpr(this);
}

std::any ComparisonExprNode::accept(ASTVisitor *visitor) {
  return visitor->visitComparisonExpr(this);
}

std::any LogicExprNode::accept(ASTVisitor *visitor) {
  return visitor->visitLogicExpr(this);
}

std::any CastExprNode::accept(ASTVisitor *visitor) {
  return visitor->visitCastExpr(this);
}

std::any BorrowExprNode::accept(ASTVisitor *visitor) {
  return visitor->visitBorrowExpr(this);
}

std::any DereferenceExprNode::accept(ASTVisitor *visitor) {
  return visitor->visitDereferenceExpr(this);
}

std::any AssignmentExprNode::accept(ASTVisitor *visitor) {
  return visitor->visitAssignmentExpr(this);
}

std::any MagnitudeExprNode::accept(ASTVisitor *visitor) {
  return visitor->visitMagnitudeExpr(this);
}

std::any ConstExprNode::accept(ASTVisitor *visitor) {
  return visitor->visitConstExpr(this);
}

std::any ArrayExprNode::accept(ASTVisitor *visitor) {
  return visitor->visitArrayExpr(this);
}

std::any IndexExprNode::accept(ASTVisitor *visitor) {
  return visitor->visitIndexExpr(this);
}

std::any StructExprNode::accept(ASTVisitor *visitor) {
  return visitor->visitStructExpr(this);
}

std::any CallExprNode::accept(ASTVisitor *visitor) {
  return visitor->visitCallExpr(this);
}

std::any MethodCallExprNode::accept(ASTVisitor *visitor) {
  return visitor->visitMethodCallExpr(this);
}

std::any ReturnExprNode::accept(ASTVisitor *visitor) {
  return visitor->visitReturnExpr(this);
}

std::any AccessExprNode::accept(ASTVisitor *visitor) {
  return visitor->visitAccessExpr(this);
}

std::any ContinueExprNode::accept(ASTVisitor *visitor) {
  return visitor->visitContinueExpr(this);
}

std::any BreakExprNode::accept(ASTVisitor *visitor) {
  return visitor->visitBreakExpr(this);
}

std::any BlockExprNode::accept(ASTVisitor *visitor) {
  return visitor->visitBlockExpr(this);
}

std::any IfExprNode::accept(ASTVisitor *visitor) {
  return visitor->visitIfExpr(this);
}

std::any InfiniteLoopExprNode::accept(ASTVisitor *visitor) {
  return visitor->visitInfiniteLoopExpr(this);
}

std::any PredicateLoopExprNode::accept(ASTVisitor *visitor) {
  return visitor->visitPredicateLoopExpr(this);
}
