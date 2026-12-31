#pragma once
#include "ast.hpp"
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

struct AttrInfo {
    std::string name;
    std::string type;
    const Attribute* node = nullptr; // nullptr for built-ins (none have visible attrs)
};

struct MethodInfo {
    std::string name;
    std::vector<std::string> param_names;
    std::vector<std::string> param_types;
    std::string return_type;
    const Method* node = nullptr; // nullptr for built-in methods
};

struct ClassInfo {
    std::string name;
    std::string parent; // "" for Object
    bool is_builtin = false;
    bool has_cycle = false;
    const ClassDecl* decl = nullptr;

    // Preserved in source declaration order for Phase 3 object/method layouts
    std::vector<AttrInfo> attributes;
    std::vector<MethodInfo> methods;

    // Fast O(1) lookup indices into the vectors above
    std::unordered_map<std::string, size_t> attr_index;
    std::unordered_map<std::string, size_t> method_index;
};

class SymbolTable {
public:
    explicit SymbolTable(std::string filename);

    // Runs Passes 1-5 on the parsed program. Returns true if zero errors.
    bool build(const Program& prog);

    bool has_class(const std::string& name) const;
    const ClassInfo* get_class(const std::string& name) const;

    // Looks up a method starting from `class_name` and walking up ancestors.
    const MethodInfo* lookup_method(const std::string& class_name,
                                    const std::string& method_name) const;

    // Phase 3 reuse helper: returns all attributes (inherited + local) in
    // greatest-ancestor-to-child source declaration order.
    std::vector<AttrInfo> get_all_attributes(const std::string& class_name) const;

    // Type helpers (Section 4.1, 7.5, 12.2 + Int[] rules)
    bool is_valid_type(const std::string& type, bool allow_self_type) const;
    static bool is_array_syntax(const std::string& type);
    bool is_subtype(const std::string& sub,
                    const std::string& sup,
                    const std::string& current_class) const;
    std::string lub(const std::string& t1,
                    const std::string& t2,
                    const std::string& current_class) const;

    int error_count() const { return error_count_; }
    void report_error(int line, const std::string& msg);

private:
    std::string filename_;
    int error_count_ = 0;
    std::unordered_map<std::string, ClassInfo> classes_;
    std::vector<std::string> user_class_order_;

    void init_builtins();
    void pass1_register_classes(const Program& prog);
    void pass2_validate_parents();
    void pass3_detect_cycles();
    void pass4_register_features();
    void pass5_validate_inheritance_and_main();

    bool validate_declared_type(const std::string& type,
                                bool allow_self_type,
                                int line,
                                const std::string& context);
};

class Scope {
public:
    void push();
    void pop();
    void add(const std::string& name, const std::string& type);
    std::optional<std::string> lookup(const std::string& name) const;

private:
    std::vector<std::unordered_map<std::string, std::string>> frames_;
};

class TypeChecker {
public:
    explicit TypeChecker(SymbolTable& symtab);

    // Type-checks all user classes and populates Expr::computed_type.
    void check_program(Program& prog);

private:
    SymbolTable& symtab_;
    Scope scope_;
    std::string current_class_;

    void check_class(ClassDecl& cls);
    void check_attribute(Attribute& attr);
    void check_method(Method& method);
    std::string check_expr(Expr& expr);

    std::string check_dispatch(DispatchExpr& node);
    std::string check_static_dispatch(StaticDispatchExpr& node);
    std::string check_let(LetExpr& node);
    std::string check_case(CaseExpr& node);
};

class SemanticAnalyzer {
public:
    explicit SemanticAnalyzer(std::string filename);

    // Runs SymbolTable construction + TypeChecker. Returns true iff 0 errors.
    bool analyze(Program& prog);

    const SymbolTable& symtab() const { return symtab_; }
    int error_count() const { return symtab_.error_count(); }

private:
    SymbolTable symtab_;
};