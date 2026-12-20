#include "ASTBuilder.hpp"
#include "ASTPrinter.hpp"
#include "IR/IRGenerator.hpp"
#include "IR/IRPrinter.hpp"
#include "InstructionEliminator.hpp"
#include "Optimization/CFGOptimizer.hpp"
#include "Optimization/CSEOptimizer.hpp"
#include "Optimization/DCEOptimizer.hpp"
#include "Optimization/Mem2RegPromoter.hpp"
#include "Optimization/ReplacementOptimizer.hpp"
#include "Optimization/TailRecursionEliminator.hpp"
#include "RegisterManager.hpp"
#include "RxLexer.h"
#include "RxParser.h"
#include "SemanticAnalyzer.hpp"
#include "SymbolCollector.hpp"
#include "backend/Assemble.hpp"
#include "backend/AssemblePrinter.hpp"
#include "backend/CodeGenerator.hpp"
#include <fstream>
#include <iostream>
#include <string>
#include <utility>

int main(int argc, char **argv) {
  // Exit codes: 0 = accepted, 1 = source error, 2 = argument or file error.

  // Parse command-line arguments.
  bool printAst = false;
  bool checkOnly = false;
  bool emitIR = false;
  const char *path = nullptr;
  const char *outputPath = nullptr;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--ast") {
      printAst = true;
    } else if (arg == "--check") {
      checkOnly = true;
    } else if (arg == "--emit-ir") {
      emitIR = true;
    } else if (arg == "-o") {
      if (outputPath || ++i == argc) {
        return 2;
      }
      outputPath = argv[i];
    } else if (arg.starts_with('-')) {
      return 2;
    } else if (path == nullptr) {
      path = argv[i];
    } else {
      return 2;
    }
  }
  if (path == nullptr || (checkOnly && (outputPath || emitIR))) {
    return 2;
  }
  if (!outputPath) {
    outputPath = emitIR ? "IR.ll" : "rx.s";
  }

  // Read the source file.
  std::ifstream file(path);
  if (!file) {
    std::cerr << "File error: could not open source file `" << path
              << "` for reading\n";
    return 2;
  }
  antlr4::ANTLRInputStream input;
  input.load(file);

  // Run lexical analysis and parse the crate.
  RxLexer lexer(&input);
  antlr4::CommonTokenStream tokens(&lexer);
  RxParser parser(&tokens);
  auto *tree = parser.crate();
  const std::size_t syntaxErrors =
      lexer.getNumberOfSyntaxErrors() + parser.getNumberOfSyntaxErrors();
  if (syntaxErrors != 0 || tree == nullptr) {
    std::cerr << syntaxErrors
              << (syntaxErrors == 1
                      ? " lexical or syntax error; compilation stopped\n"
                      : " lexical or syntax errors; compilation stopped\n");
    return 1;
  }

  // Build the AST and optionally print it.
  ASTBuilder builder;
  auto crate = builder.visitCrate(tree);
  if (!crate) {
    std::cerr << "AST error: failed to construct the syntax tree "
                 "from the parsed source\n";
    return 1;
  }

  if (printAst) {
    ASTPrinter printer;
    crate->accept(&printer);
  }

  // Build the symbol table before starting semantic analysis.
  SymbolCollector collector;
  crate->accept(&collector);
  if (collector.error.hasError()) {
    collector.error.report(std::cerr);
    return 1;
  }

  SemanticAnalyzer analyzer(std::move(collector));

  // Evaluate constants first because array lengths can refer to them.
  analyzer.checkConstant();
  if (analyzer.error.hasError()) {
    analyzer.error.report(std::cerr);
    return 1;
  }

  // Resolve each array length in the scope of its declaration.
  analyzer.preprocessArrayLengths();
  if (analyzer.error.hasError()) {
    analyzer.error.report(std::cerr);
    return 1;
  }

  // Resolve and check the types in item declarations.
  analyzer.checkItemType();
  if (analyzer.error.hasError()) {
    analyzer.error.report(std::cerr);
    return 1;
  }

  // Check struct dependencies and derived traits after resolving `Self`.
  analyzer.checkStruct();
  if (analyzer.error.hasError()) {
    analyzer.error.report(std::cerr);
    return 1;
  }

  // Check function bodies and record semantic information on the AST.
  crate->accept(&analyzer);
  if (analyzer.error.hasError()) {
    analyzer.error.report(std::cerr);
    return 1;
  }

  if (checkOnly) {
    return 0;
  }

  // Build the IR shared by the LLVM printer and the RV32 code generator.
  IRModules modules(&analyzer);
  std::ofstream outputFile(outputPath);
  if (!outputFile) {
    std::cerr << "File error: could not open `" << outputPath
              << "` for writing\n";
    return 2;
  }
  IRGenerator generator(modules);
  crate->accept(&generator);
  generator.generateBuiltinFunctions();
  generator.generateEqualFunctions();

  ReplacementOptimizer replacementOptimizer;
  replacementOptimizer.visitIRModules(&modules);

  for (auto &function : modules.functions) {
    CFGBuilder cfg(*function);
    DominatorTreeBuilder domTree(*function);
    Mem2RegPromoter mem2reg(function.get(), domTree);
    CSEOptimizer cse(*function, domTree);
  }

  DCEOptimizer dceOptimizer;
  dceOptimizer.visitIRModules(&modules);

  for (auto &function : modules.functions) {
    TailRecursionEliminator tre(*function);
  }

  if (emitIR) {
    IRPrinter printer(outputFile);
    modules.accept(&printer);
  } else {
    RegisterManager manager(modules);
    manager.allocateRegisters();
    manager.generateCallingConvention();
    manager.solveSaveRegs();

    Assemble assembly;
    CodeGenerator codegen(assembly, manager);
    codegen.generateWrapperMainFunction();
    modules.accept(&codegen);

    InstructionEliminator optimizer;
    assembly.accept(&optimizer);

    AssemblePrinter printer(outputFile);
    assembly.accept(&printer);
  }
  outputFile.close();
  if (!outputFile) {
    std::cerr << "File error: failed to write `" << outputPath << "`\n";
    return 2;
  }

  return 0;
}
