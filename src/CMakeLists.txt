cmake_minimum_required(VERSION 3.28)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Initialize dependencies when src is used as the top-level project.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  # Select GCC 14 before project() enables compiler detection.
  if(NOT DEFINED CMAKE_C_COMPILER)
    set(CMAKE_C_COMPILER gcc-14 CACHE STRING "C compiler")
  endif()
  if(NOT DEFINED CMAKE_CXX_COMPILER)
    set(CMAKE_CXX_COMPILER g++-14 CACHE STRING "C++ compiler")
  endif()
  set(CMAKE_USER_MAKE_RULES_OVERRIDE_CXX
    "${CMAKE_CURRENT_SOURCE_DIR}/../cmake/GccCxx26Compat.cmake")

  project(rx_compiler LANGUAGES CXX)

  set(CMAKE_CXX_STANDARD 26)
  set(CMAKE_CXX_STANDARD_REQUIRED ON)

  include("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/AntlrRuntime.cmake")
endif()

add_library(rx_parser STATIC
  Parser/RxLexer.cpp
  Parser/RxLexer.h
  Parser/RxParser.cpp
  Parser/RxParser.h
  Parser/RxParserListener.cpp
  Parser/RxParserListener.h
  Parser/RxParserBaseListener.cpp
  Parser/RxParserBaseListener.h
  Parser/RxParserVisitor.cpp
  Parser/RxParserVisitor.h
  Parser/RxParserBaseVisitor.cpp
  Parser/RxParserBaseVisitor.h
  AST/AST.hpp
  AST/AST.cpp
  Frontend/ASTBuilder.hpp
  Frontend/ASTBuilder.cpp
  Frontend/ASTVisitor.hpp
  Frontend/ASTBaseVisitor.hpp
  Frontend/ASTPrinter.hpp
  Frontend/ASTPrinter.cpp
)
target_include_directories(rx_parser PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/Parser"
  "${CMAKE_CURRENT_SOURCE_DIR}/AST"
  "${CMAKE_CURRENT_SOURCE_DIR}/Frontend"
)
target_link_libraries(rx_parser PUBLIC rx_antlr_runtime)

add_executable(rx_compiler main.cpp
  Frontend/SymbolCollector.hpp
  Frontend/SymbolCollector.cpp
  Frontend/Scope.hpp
  Frontend/SemanticAnalyzer.hpp
  Frontend/SemanticAnalyzer.cpp
  Frontend/SemanticResult.hpp
  IR/IRPrinter.hpp
  IR/IRGenerator.cpp
  IR/IRVisitor.hpp
  IR/IRBaseVisitor.hpp
  backend/FrameManager.hpp
  backend/FrameManager.cpp
  backend/AsmProgram.hpp
  backend/AsmProgram.cpp
  backend/AsmVisitor.hpp
  backend/AsmBaseVisitor.hpp
  backend/CodeGenerator.hpp
  backend/CodeGenerator.cpp
  backend/AsmPrinter.hpp
  Optimization/IRUtils/CFGBuilder.hpp
  Optimization/IRUtils/DominatorTreeBuilder.hpp
  Optimization/IRUtils/DominatorTreeBuilder.cpp
  Optimization/IRUtils/SSAReplacer.hpp
  Optimization/IRUtils/SSAReplacer.cpp
  Optimization/IRPasses/ReplaceOptimizer.hpp
  Optimization/IRPasses/ReplaceOptimizer.cpp
  Optimization/IRPasses/Mem2RegPromoter.hpp
  Optimization/IRPasses/Mem2RegPromoter.cpp
  Optimization/IRPasses/CSEOptimizer.hpp
  Optimization/IRPasses/CSEOptimizer.cpp
  Optimization/IRPasses/DCEOptimizer.hpp
  Optimization/IRPasses/DCEOptimizer.cpp
  Optimization/IRPasses/TailRecursionEliminator.hpp
  Optimization/RegAlloc/LiveAnalyzer.hpp
  Optimization/RegAlloc/LiveAnalyzer.cpp
  Optimization/RegAlloc/RegisterAllocator.hpp
  Optimization/RegAlloc/RegisterManager.hpp
  Optimization/Asm/InstructionEliminator.hpp
  Optimization/Asm/InstructionEliminator.cpp
  Optimization/IRUtils/CallGraphBuilder.hpp
  Optimization/IRUtils/CallGraphBuilder.cpp
  Optimization/IRPasses/FunctionInliner.hpp
  Optimization/IRPasses/FunctionInliner.cpp
  Optimization/IRPasses/SROAOptimizer.hpp
  Optimization/IRPasses/SROAOptimizer.cpp
  Optimization/IRUtils/LoopAnalysis.hpp
  Optimization/IRUtils/LoopAnalysis.cpp
  Optimization/IRPasses/LICMOptimizer.hpp
  Optimization/IRPasses/LICMOptimizer.cpp
  Optimization/IRUtils/DefCollector.hpp
  Optimization/IRUtils/DefCollector.cpp
  Optimization/IRUtils/AliasAnalysis.hpp
)
target_include_directories(rx_compiler PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/IR"
  "${CMAKE_CURRENT_SOURCE_DIR}/backend"
  "${CMAKE_CURRENT_SOURCE_DIR}/Optimization/IRUtils"
  "${CMAKE_CURRENT_SOURCE_DIR}/Optimization/IRPasses"
  "${CMAKE_CURRENT_SOURCE_DIR}/Optimization/RegAlloc"
  "${CMAKE_CURRENT_SOURCE_DIR}/Optimization/Asm"
)
target_link_libraries(rx_compiler PRIVATE rx_parser)

include("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/Coverage.cmake")
