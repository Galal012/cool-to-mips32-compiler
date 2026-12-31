#pragma once
#include "ast.hpp"
#include "semantic.hpp"
#include <ostream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

class CodeGenerator {
public:
    CodeGenerator(const Program& prog, const SymbolTable& symtab);

    // Emits complete, global-free LLVM IR (opaque pointers, no `switch`) to `os`.
    void generate(std::ostream& os);

private:
    const Program& prog_;
    const SymbolTable& symtab_;

    // Class metadata computed once from SymbolTable
    std::vector<std::string> all_classes_;  // Built-ins + user classes
    std::vector<std::string> user_classes_; // User classes in declaration order
    std::unordered_map<std::string, int> class_tags_;
    std::unordered_map<std::string, std::vector<AttrInfo>> class_attrs_;
    // class_name -> (attr_name -> 1-based word offset; word 0 is class_tag)
    std::unordered_map<std::string, std::unordered_map<std::string, int>> attr_offsets_;

    // Per-function generation state
    std::ostringstream entry_allocas_;
    std::ostringstream body_ir_;
    std::string current_class_;
    std::string self_reg_;
    int reg_counter_ = 0;
    int label_counter_ = 0;

    // Lexical stack mapping local/formal variable names -> entry-block alloca ptrs
    std::vector<std::unordered_map<std::string, std::string>> locals_;

    // Setup & class hierarchy helpers
    void build_class_metadata();
    std::string find_defining_class(const std::string& start_class,
                                    const std::string& method_name) const;
    int lookup_attr_offset(const std::string& class_name,
                           const std::string& attr_name) const;

    // Top-level IR emitters
    void emit_runtime_declarations(std::ostream& os);
    void emit_builtin_constructors(std::ostream& os);
    void emit_class_constructor(std::ostream& os, const std::string& class_name);
    void emit_new_by_tag(std::ostream& os);
    void emit_class_methods(std::ostream& os, const std::string& class_name);
    void emit_entry_main(std::ostream& os);

    // Per-function helpers
    void reset_function_buffers(const std::string& class_name, const std::string& self_reg);
    std::string next_reg(const std::string& prefix = "t");
    std::string next_label(const std::string& prefix);
    std::string emit_entry_alloca(const std::string& hint = "slot");

    void push_scope();
    void pop_scope();
    void bind_local(const std::string& name, const std::string& slot_ptr);
    std::string lookup_local(const std::string& name) const;
    std::string emit_self_attr_ptr(int word_offset);

    // Expression emitters (every COOL value is uniformly represented as `i32`)
    std::string emit_expr(const Expr& expr);
    std::string emit_binary(const BinaryExpr& expr);
    std::string emit_unary(const UnaryExpr& expr);
    std::string emit_if(const IfExpr& expr);
    std::string emit_while(const WhileExpr& expr);
    std::string emit_let(const LetExpr& expr);
    std::string emit_new(const NewExpr& expr);
    std::string emit_new_array(const NewArrayExpr& expr);
    std::string emit_array_get(const ArrayGetExpr& expr);
    std::string emit_array_set(const ArraySetExpr& expr);
    std::string emit_dispatch(const DispatchExpr& expr);
    std::string emit_static_dispatch(const StaticDispatchExpr& expr);

    // Shared direct call emitter for user methods and built-ins
    std::string emit_direct_call(const std::string& def_class,
                                 const std::string& method_name,
                                 const std::string& recv,
                                 const std::vector<std::string>& arg_vals,
                                 const Expr* arg0_ast,
                                 int line);
};