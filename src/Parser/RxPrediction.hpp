#pragma once

#include "RxParser.h"
#include <utility>
#include <vector>

// Keep the generated rules and their parse trees intact. Only replace the
// lookahead used to choose between alternatives in grammar/Parser.g4.
class RxPrediction final : public antlr4::atn::ParserATNSimulator {
  using P = RxParser;
  using State = antlr4::atn::ATNStateType;
  using Mode = antlr4::atn::PredictionMode;

  enum class Angle : unsigned char { None, Less, LeftShift, RightShift };
  struct Suffix {
    bool semicolon = false;
    bool blockDot = false;
    bool less = false;
    bool shift = false;
    bool lessAfterBlock = false;
    bool shiftAfterBlock = false;
    Angle afterPostfix = Angle::None;
  };
  std::vector<Suffix> suffix;

public:
  RxPrediction(P &parser, ParserATNSimulator &original)
      : ParserATNSimulator(&parser, parser.getATN(), original.decisionToDFA,
                           original.getSharedContextCache()) {}

  // A nested group is opaque to its parent. Keep raw token indices so that
  // CommonTokenStream::index() works even across hidden whitespace/comments.
  bool indexTokens(antlr4::CommonTokenStream &tokens) {
    tokens.fill();
    suffix.resize(tokens.size());
    const auto &names =
        atn.nextTokens(atn.ruleToStartState[P::RulePathIdentSegment]);
    const auto &literals =
        atn.nextTokens(atn.ruleToStartState[P::RuleLiteralExpression]);
    const auto &unary =
        atn.nextTokens(atn.ruleToStartState[P::RuleUnaryOperator]);
    std::vector<std::pair<size_t, Suffix>> outer;
    std::vector<Suffix> angles;
    Suffix rest;
    size_t next = antlr4::Token::EOF;
    for (size_t i = suffix.size(); i-- > 0;) {
      auto *token = tokens.get(i);
      if (token->getChannel() != antlr4::Token::DEFAULT_CHANNEL)
        continue;
      const auto t = token->getType();
      // Skip nested angles in ::<...>. A bare '<' may be a comparison.
      if (next == P::LT) {
        if (t != P::PATHSEP)
          rest.less = true;
        else if (!angles.empty())
          rest = angles.back();
        if (!angles.empty())
          angles.pop_back();
      }
      if (t == P::GT || t == P::GT_SECOND)
        angles.push_back(rest);
      const auto after = rest.afterPostfix;
      if (t == P::RBRACE || t == P::RBRACKET || t == P::RPAREN) {
        angles.clear();
        if (t == P::RBRACE && next == P::DOT)
          rest.blockDot = true;
        outer.emplace_back(t, rest);
        rest = {};
      } else if (t == P::LBRACE || t == P::LBRACKET || t == P::LPAREN) {
        angles.clear();
        const auto close = t == P::LBRACE     ? P::RBRACE
                           : t == P::LBRACKET ? P::RBRACKET
                                              : P::RPAREN;
        if (outer.empty() || outer.back().first != close)
          return false;
        rest = outer.back().second;
        outer.pop_back();
        if (t == P::LBRACE) {
          rest.afterPostfix = Angle::None;
          rest.lessAfterBlock = rest.less;
          rest.shiftAfterBlock = rest.shift;
        }
      } else if (t == P::IF || t == P::WHILE) {
        // Operators inside the condition belong to its own expression.
        rest.less = rest.lessAfterBlock;
        rest.shift = rest.shiftAfterBlock;
        rest.afterPostfix = Angle::None;
      } else if (t == P::SEMI) {
        angles.clear();
        rest = {.semicolon = true};
      } else if (t == P::LT) {
        rest.afterPostfix = Angle::Less;
      } else if (t == P::SHL || (t == P::GT_SECOND && next != P::SHR_EQ)) {
        // Only the lexer can form GT GT_SECOND. A trailing SHR_EQ makes >>=.
        rest.shift = true;
        rest.afterPostfix = t == P::SHL ? Angle::LeftShift : Angle::RightShift;
      } else if (t != P::DOT && !names.contains(t) && !literals.contains(t) &&
                 !(t == P::GT && next == P::GT_SECOND)) {
        // Carry an immediately following operator across names, literals,
        // calls and indices. Leave casts, generics and other operators to LL.
        rest.afterPostfix = Angle::None;
      }
      suffix[i] = rest;
      // Prefix operators extend an operand only when parsing starts here.
      if (unary.contains(t))
        suffix[i].afterPostfix = after;
      next = t;
    }
    return outer.empty();
  }

  size_t adaptivePredict(antlr4::TokenStream *input, size_t decision,
                         antlr4::ParserRuleContext *ctx) override {
    const auto *state = atn.getDecisionState(decision);
    const auto rule = state->ruleIndex;
    const auto t = input->LA(1);
    const auto &rest = suffix[input->index()];
    const bool loop = state->getStateType() == State::STAR_LOOP_ENTRY;
    // Distinguish whole-rule choices from decisions inside the same rule
    // without relying on generated ATN state or decision numbers.
    const bool entry =
        atn.ruleToStartState[rule]->transitions.front()->target == state;
    const auto greedy = [&] {
      const auto &first = atn.nextTokens(state->transitions.front()->target);
      return first.contains(t) ? 1 : 2;
    };
    auto mode = Mode::LL;
    switch (rule) {
    case P::RuleTypePathSegment:
      if (t == P::LT)
        return 1;
      [[fallthrough]];
    case P::RulePathExprSegment:
      return t == P::PATHSEP && input->LA(2) == P::LT ? 1 : 2;
    case P::RuleCallArguments:
    case P::RuleArrayExpression:
    case P::RuleStructExprFields:
      if (loop) {
        if (t != P::COMMA)
          return 2;
        const auto next = input->LA(2);
        return next == P::RPAREN || next == P::RBRACKET || next == P::RBRACE
                   ? 2
                   : 1;
      }
      break;
    case P::RuleBlockExpression:
    case P::RuleStatement: {
      const bool block =
          t == P::LBRACE || t == P::IF || t == P::WHILE || t == P::LOOP;
      // A leading block is a statement even without ';', unless it continues
      // with a dot suffix. Leave such chains to the full predictor.
      if (loop && rest.semicolon)
        return 1; // A tail expression cannot precede a top-level semicolon.
      if (block && rest.blockDot)
        break;
      if (loop)
        return block ? 1 : 2;
      if (!entry)
        return t == P::SEMI ? 1 : 2; // expressionWithBlock SEMI?
      if (t == P::SEMI || t == P::LET)
        return t == P::SEMI ? 1 : 2;
      return block ? 3 : 4;
    }
    case P::RuleComparisonExpression:
    case P::RuleStatementComparisonExpression:
    case P::RuleConditionComparisonExpression:
    case P::RuleConditionBreakComparisonExpression:
      // Only the second outer alternative needs the closed* rules before '<'.
      if (!entry) {
        // A complete >> or >>= is never a comparison.
        return t == P::GT && input->LA(2) == P::GT_SECOND ? 2 : greedy();
      }
      // Give break/return operands the first chance to consume a comparison.
      if (!rest.less ||
          ((t == P::RETURN || t == P::BREAK) && input->LA(2) != P::LT))
        return 1;
      if (rest.afterPostfix == Angle::Less)
        return 2;
      break;
    case P::RuleShiftExpression:
    case P::RuleClosedShiftExpression:
    case P::RuleStatementShiftExpression:
    case P::RuleStatementClosedShiftExpression:
    case P::RuleConditionShiftExpression:
    case P::RuleConditionClosedShiftExpression:
    case P::RuleConditionBreakShiftExpression:
    case P::RuleConditionBreakClosedShiftExpression:
      // End the repetition or take the no-shift alternative.
      if ((!rest.shift || rest.afterPostfix == Angle::Less) && (loop || entry))
        return loop ? 2 : 1;
      if (rest.afterPostfix == Angle::LeftShift ||
          rest.afterPostfix == Angle::RightShift) {
        if (loop || entry)
          return loop ? 1 : 2;
        return rest.afterPostfix == Angle::LeftShift ? 1 : 2;
      }
      mode = Mode::SLL;
      break;
    case P::RuleClosedBitOrExpression:
    case P::RuleClosedBitXorExpression:
    case P::RuleClosedBitAndExpression:
    case P::RuleConditionClosedBitOrExpression:
    case P::RuleConditionClosedBitXorExpression:
    case P::RuleConditionClosedBitAndExpression:
    case P::RuleStatementClosedBitOrExpression:
    case P::RuleStatementClosedBitXorExpression:
    case P::RuleStatementClosedBitAndExpression:
    case P::RuleConditionBreakClosedBitOrExpression:
    case P::RuleConditionBreakClosedBitXorExpression:
    case P::RuleConditionBreakClosedBitAndExpression:
      if (rest.afterPostfix != Angle::Less)
        break;
      [[fallthrough]];
    case P::RuleClosedAdditiveExpression:
    case P::RuleClosedMultiplicativeExpression:
    case P::RuleClosedCastExpression:
    case P::RuleConditionClosedAdditiveExpression:
    case P::RuleConditionClosedMultiplicativeExpression:
    case P::RuleConditionClosedCastExpression:
    case P::RuleStatementClosedAdditiveExpression:
    case P::RuleStatementClosedMultiplicativeExpression:
    case P::RuleStatementClosedCastExpression:
    case P::RuleConditionBreakClosedAdditiveExpression:
    case P::RuleConditionBreakClosedMultiplicativeExpression:
    case P::RuleConditionBreakClosedCastExpression:
      // A postfix operand immediately before < or << is already closed.
      if (rest.afterPostfix == Angle::Less ||
          rest.afterPostfix == Angle::LeftShift)
        return loop ? 2 : 1;
      break;
    case P::RuleCastExpression:
    case P::RuleStatementCastExpression:
    case P::RuleConditionCastExpression:
    case P::RuleConditionBreakCastExpression:
      // A closedCastExpression can reserve the final 'as' for closedCastType.
      if (t == P::AS && (rest.less || rest.shift))
        break;
      return t == P::AS ? 1 : 2;
    case P::RuleAssignmentExpression:
    case P::RuleConditionAssignmentExpression:
    case P::RuleConditionBreakAssignmentExpression:
      if (t == P::GT) {
        const bool assign =
            input->LA(2) == P::GT_SECOND && input->LA(3) == P::SHR_EQ;
        return assign ? 1 : 2;
      }
      return greedy();
    case P::RuleNonBlockPrimary:
      // The two adaptive decisions are the operands of break and return.
      return greedy();
    case P::RuleDotSuffix: {
      // DOT name ( ... ) is a method call; DOT name ::<...> also requires one.
      const auto afterName = input->LA(3);
      return afterName == P::LPAREN || afterName == P::PATHSEP ? 1 : 2;
    }
    default:
      // The remaining expression loops start with an operator or postfix
      // delimiter. Shift and closed* loops start with an operand (above).
      if (loop && rule >= P::RuleLogicalOrExpression &&
          rule <= P::RuleStatementPostfixExpression)
        return greedy();
    }
    setPredictionMode(mode);
    return ParserATNSimulator::adaptivePredict(input, decision, ctx);
  }
};
