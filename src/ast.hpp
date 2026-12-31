#pragma once
#include <memory>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

struct Expr;
using ExprPtr = std::unique_ptr<Expr>;

struct Feature;
using FeaturePtr = std::unique_ptr<Feature>;

struct ClassDecl;
using ClassDeclPtr = std::unique_ptr<ClassDecl>;

namespace ast_detail {
inline void indent_line(std::ostream& os, int indent) {
    for (int i = 0; i < indent; ++i) os << "  ";
}

inline void print_type(std::ostream& os, const std::string& t) {
    if (!t.empty()) os << " : " << t;
}

inline std::string escape_str(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        switch (c) {
            case '\n': out += "\\n"; break;
            case '\t': out += "\\t"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\\': out += "\\\\"; break;
            case '"':  out += "\\\""; break;
            default:   out.push_back(c); break;
        }
    }
    return out;
}
} // namespace ast_detail

// Base node for all AST elements
struct ASTNode {
    int line_number = 0;
    virtual ~ASTNode() = default;
    virtual void dump(std::ostream& os, int indent = 0) const = 0;
};

// -----------------------------------------------------------------------------
// Program & Class Declarations
// -----------------------------------------------------------------------------
struct ClassDecl : ASTNode {
    std::string name;
    std::string parent;
    std::vector<FeaturePtr> features;

    ClassDecl(std::string n, std::string p, std::vector<FeaturePtr> f)
        : name(std::move(n)), parent(std::move(p)), features(std::move(f)) {}

    void dump(std::ostream& os, int indent = 0) const override;
};

struct Program : ASTNode {
    std::vector<ClassDeclPtr> classes;
    explicit Program(std::vector<ClassDeclPtr> c) : classes(std::move(c)) {}

    void dump(std::ostream& os, int indent = 0) const override {
        ast_detail::indent_line(os, indent);
        os << "Program [line " << line_number << "]\n";
        for (const auto& cls : classes) {
            cls->dump(os, indent + 1);
        }
    }
};

// -----------------------------------------------------------------------------
// Features (Attributes and Methods)
// -----------------------------------------------------------------------------
struct Feature : ASTNode {
    virtual ~Feature() = default;
};

inline void ClassDecl::dump(std::ostream& os, int indent) const {
    ast_detail::indent_line(os, indent);
    os << "Class " << name << " inherits " << parent
       << " [line " << line_number << "]\n";
    for (const auto& feat : features) {
        feat->dump(os, indent + 1);
    }
}

struct Formal {
    std::string name;
    std::string type;
    int line_number = 0;

    Formal() = default;
    Formal(std::string n, std::string t, int line = 0)
        : name(std::move(n)), type(std::move(t)), line_number(line) {}
};

// -----------------------------------------------------------------------------
// Expressions Base
// -----------------------------------------------------------------------------
struct Expr : ASTNode {
    std::string computed_type; // Populated in Phase 2
    virtual ~Expr() = default;
};

struct Method : Feature {
    std::string name;
    std::vector<Formal> formals;
    std::string return_type;
    ExprPtr body;

    Method(std::string n, std::vector<Formal> f, std::string rt, ExprPtr b)
        : name(std::move(n)), formals(std::move(f)),
          return_type(std::move(rt)), body(std::move(b)) {}

    void dump(std::ostream& os, int indent = 0) const override {
        ast_detail::indent_line(os, indent);
        os << "Method " << name << "(";
        for (size_t i = 0; i < formals.size(); ++i) {
            if (i > 0) os << ", ";
            os << formals[i].name << " : " << formals[i].type;
        }
        os << ") : " << return_type << " [line " << line_number << "]\n";
        if (body) body->dump(os, indent + 1);
    }
};

struct Attribute : Feature {
    std::string name;
    std::string type;
    ExprPtr init; // nullptr if uninitialized

    Attribute(std::string n, std::string t, ExprPtr i)
        : name(std::move(n)), type(std::move(t)), init(std::move(i)) {}

    void dump(std::ostream& os, int indent = 0) const override {
        ast_detail::indent_line(os, indent);
        os << "Attr " << name << " : " << type << " [line " << line_number << "]\n";
        if (init) init->dump(os, indent + 1);
    }
};

// -----------------------------------------------------------------------------
// Literals & Identifiers
// -----------------------------------------------------------------------------
struct IntExpr : Expr {
    int val;
    explicit IntExpr(int v) : val(v) {}

    void dump(std::ostream& os, int indent = 0) const override {
        ast_detail::indent_line(os, indent);
        os << "Int(" << val << ")";
        ast_detail::print_type(os, computed_type);
        os << " [line " << line_number << "]\n";
    }
};

struct StringExpr : Expr {
    std::string val;
    explicit StringExpr(std::string v) : val(std::move(v)) {}

    void dump(std::ostream& os, int indent = 0) const override {
        ast_detail::indent_line(os, indent);
        os << "String(\"" << ast_detail::escape_str(val) << "\")";
        ast_detail::print_type(os, computed_type);
        os << " [line " << line_number << "]\n";
    }
};

struct BoolExpr : Expr {
    bool val;
    explicit BoolExpr(bool v) : val(v) {}

    void dump(std::ostream& os, int indent = 0) const override {
        ast_detail::indent_line(os, indent);
        os << "Bool(" << (val ? "true" : "false") << ")";
        ast_detail::print_type(os, computed_type);
        os << " [line " << line_number << "]\n";
    }
};

struct ObjectExpr : Expr {
    std::string name;
    explicit ObjectExpr(std::string n) : name(std::move(n)) {}

    void dump(std::ostream& os, int indent = 0) const override {
        ast_detail::indent_line(os, indent);
        os << "Object(" << name << ")";
        ast_detail::print_type(os, computed_type);
        os << " [line " << line_number << "]\n";
    }
};

// -----------------------------------------------------------------------------
// Operators & Assignment
// -----------------------------------------------------------------------------
enum class BinOp { Add, Sub, Mul, Div, Lt, Le, Eq };
enum class UnaryOp { Neg /* ~ */, Not /* not */ };

inline const char* binop_str(BinOp op) {
    switch (op) {
        case BinOp::Add: return "+";
        case BinOp::Sub: return "-";
        case BinOp::Mul: return "*";
        case BinOp::Div: return "/";
        case BinOp::Lt:  return "<";
        case BinOp::Le:  return "<=";
        case BinOp::Eq:  return "=";
    }
    return "?";
}

inline const char* unaryop_str(UnaryOp op) {
    switch (op) {
        case UnaryOp::Neg: return "~";
        case UnaryOp::Not: return "not";
    }
    return "?";
}

struct BinaryExpr : Expr {
    BinOp op;
    ExprPtr left;
    ExprPtr right;

    BinaryExpr(BinOp o, ExprPtr l, ExprPtr r)
        : op(o), left(std::move(l)), right(std::move(r)) {}

    void dump(std::ostream& os, int indent = 0) const override {
        ast_detail::indent_line(os, indent);
        os << "Binary(" << binop_str(op) << ")";
        ast_detail::print_type(os, computed_type);
        os << " [line " << line_number << "]\n";
        left->dump(os, indent + 1);
        right->dump(os, indent + 1);
    }
};

struct UnaryExpr : Expr {
    UnaryOp op;
    ExprPtr expr;

    UnaryExpr(UnaryOp o, ExprPtr e) : op(o), expr(std::move(e)) {}

    void dump(std::ostream& os, int indent = 0) const override {
        ast_detail::indent_line(os, indent);
        os << "Unary(" << unaryop_str(op) << ")";
        ast_detail::print_type(os, computed_type);
        os << " [line " << line_number << "]\n";
        expr->dump(os, indent + 1);
    }
};

struct AssignExpr : Expr {
    std::string name;
    ExprPtr rhs;

    AssignExpr(std::string n, ExprPtr r) : name(std::move(n)), rhs(std::move(r)) {}

    void dump(std::ostream& os, int indent = 0) const override {
        ast_detail::indent_line(os, indent);
        os << "Assign(" << name << ")";
        ast_detail::print_type(os, computed_type);
        os << " [line " << line_number << "]\n";
        rhs->dump(os, indent + 1);
    }
};

// -----------------------------------------------------------------------------
// 1D Arrays (Language Extension)
// -----------------------------------------------------------------------------
// Helper carrier used only by Bison's `array_access` non-terminal
struct ArrayAccess {
    ExprPtr array;
    ExprPtr index;
    int line_number = 0;

    ArrayAccess() = default;
    ArrayAccess(ExprPtr a, ExprPtr i, int line = 0)
        : array(std::move(a)), index(std::move(i)), line_number(line) {}
};

struct NewArrayExpr : Expr {
    std::string elem_type; // e.g., "Int"
    ExprPtr size;

    NewArrayExpr(std::string t, ExprPtr s)
        : elem_type(std::move(t)), size(std::move(s)) {}

    void dump(std::ostream& os, int indent = 0) const override {
        ast_detail::indent_line(os, indent);
        os << "NewArray(" << elem_type << "[])";
        ast_detail::print_type(os, computed_type);
        os << " [line " << line_number << "]\n";
        size->dump(os, indent + 1);
    }
};

struct ArrayGetExpr : Expr {
    ExprPtr array;
    ExprPtr index;

    ArrayGetExpr(ExprPtr a, ExprPtr i)
        : array(std::move(a)), index(std::move(i)) {}

    void dump(std::ostream& os, int indent = 0) const override {
        ast_detail::indent_line(os, indent);
        os << "ArrayGet";
        ast_detail::print_type(os, computed_type);
        os << " [line " << line_number << "]\n";
        array->dump(os, indent + 1);
        index->dump(os, indent + 1);
    }
};

struct ArraySetExpr : Expr {
    ExprPtr array;
    ExprPtr index;
    ExprPtr value;

    ArraySetExpr(ExprPtr a, ExprPtr i, ExprPtr v)
        : array(std::move(a)), index(std::move(i)), value(std::move(v)) {}

    void dump(std::ostream& os, int indent = 0) const override {
        ast_detail::indent_line(os, indent);
        os << "ArraySet";
        ast_detail::print_type(os, computed_type);
        os << " [line " << line_number << "]\n";
        array->dump(os, indent + 1);
        index->dump(os, indent + 1);
        value->dump(os, indent + 1);
    }
};

// -----------------------------------------------------------------------------
// Dispatch (Method Calls)
// -----------------------------------------------------------------------------
struct DispatchExpr : Expr {
    ExprPtr expr;
    std::string method_name;
    std::vector<ExprPtr> args;

    DispatchExpr(ExprPtr e, std::string m, std::vector<ExprPtr> a)
        : expr(std::move(e)), method_name(std::move(m)), args(std::move(a)) {}

    void dump(std::ostream& os, int indent = 0) const override {
        ast_detail::indent_line(os, indent);
        os << "Dispatch(." << method_name << ")";
        ast_detail::print_type(os, computed_type);
        os << " [line " << line_number << "]\n";
        expr->dump(os, indent + 1);
        for (const auto& arg : args) {
            arg->dump(os, indent + 1);
        }
    }
};

struct StaticDispatchExpr : Expr {
    ExprPtr expr;
    std::string type_name;
    std::string method_name;
    std::vector<ExprPtr> args;

    StaticDispatchExpr(ExprPtr e, std::string t, std::string m, std::vector<ExprPtr> a)
        : expr(std::move(e)), type_name(std::move(t)),
          method_name(std::move(m)), args(std::move(a)) {}

    void dump(std::ostream& os, int indent = 0) const override {
        ast_detail::indent_line(os, indent);
        os << "StaticDispatch(@" << type_name << "." << method_name << ")";
        ast_detail::print_type(os, computed_type);
        os << " [line " << line_number << "]\n";
        expr->dump(os, indent + 1);
        for (const auto& arg : args) {
            arg->dump(os, indent + 1);
        }
    }
};

// -----------------------------------------------------------------------------
// Control Flow
// -----------------------------------------------------------------------------
struct IfExpr : Expr {
    ExprPtr cond;
    ExprPtr then_branch;
    ExprPtr else_branch;

    IfExpr(ExprPtr c, ExprPtr t, ExprPtr e)
        : cond(std::move(c)), then_branch(std::move(t)), else_branch(std::move(e)) {}

    void dump(std::ostream& os, int indent = 0) const override {
        ast_detail::indent_line(os, indent);
        os << "If";
        ast_detail::print_type(os, computed_type);
        os << " [line " << line_number << "]\n";
        cond->dump(os, indent + 1);
        then_branch->dump(os, indent + 1);
        else_branch->dump(os, indent + 1);
    }
};

struct WhileExpr : Expr {
    ExprPtr cond;
    ExprPtr body;

    WhileExpr(ExprPtr c, ExprPtr b) : cond(std::move(c)), body(std::move(b)) {}

    void dump(std::ostream& os, int indent = 0) const override {
        ast_detail::indent_line(os, indent);
        os << "While";
        ast_detail::print_type(os, computed_type);
        os << " [line " << line_number << "]\n";
        cond->dump(os, indent + 1);
        body->dump(os, indent + 1);
    }
};

struct BlockExpr : Expr {
    std::vector<ExprPtr> exprs;

    explicit BlockExpr(std::vector<ExprPtr> e) : exprs(std::move(e)) {}

    void dump(std::ostream& os, int indent = 0) const override {
        ast_detail::indent_line(os, indent);
        os << "Block";
        ast_detail::print_type(os, computed_type);
        os << " [line " << line_number << "]\n";
        for (const auto& e : exprs) {
            e->dump(os, indent + 1);
        }
    }
};

// -----------------------------------------------------------------------------
// Scope, Case & Object Creation
// -----------------------------------------------------------------------------
struct LetExpr : Expr {
    std::string name;
    std::string type;
    ExprPtr init; // nullptr if omitted
    ExprPtr body;

    LetExpr(std::string n, std::string t, ExprPtr i, ExprPtr b)
        : name(std::move(n)), type(std::move(t)),
          init(std::move(i)), body(std::move(b)) {}

    void dump(std::ostream& os, int indent = 0) const override {
        ast_detail::indent_line(os, indent);
        os << "Let(" << name << " : " << type << ")";
        ast_detail::print_type(os, computed_type);
        os << " [line " << line_number << "]\n";
        if (init) {
            ast_detail::indent_line(os, indent + 1);
            os << "Init:\n";
            init->dump(os, indent + 2);
        }
        ast_detail::indent_line(os, indent + 1);
        os << "In:\n";
        body->dump(os, indent + 2);
    }
};

struct CaseBranch {
    std::string name;
    std::string type;
    ExprPtr body;
    int line_number = 0;

    CaseBranch() = default;
    CaseBranch(std::string n, std::string t, ExprPtr b, int line = 0)
        : name(std::move(n)), type(std::move(t)), body(std::move(b)), line_number(line) {}
};

struct CaseExpr : Expr {
    ExprPtr expr;
    std::vector<CaseBranch> branches;

    CaseExpr(ExprPtr e, std::vector<CaseBranch> b)
        : expr(std::move(e)), branches(std::move(b)) {}

    void dump(std::ostream& os, int indent = 0) const override {
        ast_detail::indent_line(os, indent);
        os << "Case";
        ast_detail::print_type(os, computed_type);
        os << " [line " << line_number << "]\n";
        expr->dump(os, indent + 1);
        for (const auto& br : branches) {
            ast_detail::indent_line(os, indent + 1);
            os << "Branch " << br.name << " : " << br.type
               << " [line " << br.line_number << "]\n";
            br.body->dump(os, indent + 2);
        }
    }
};

struct NewExpr : Expr {
    std::string type_name;
    explicit NewExpr(std::string t) : type_name(std::move(t)) {}

    void dump(std::ostream& os, int indent = 0) const override {
        ast_detail::indent_line(os, indent);
        os << "New(" << type_name << ")";
        ast_detail::print_type(os, computed_type);
        os << " [line " << line_number << "]\n";
    }
};

struct IsVoidExpr : Expr {
    ExprPtr expr;
    explicit IsVoidExpr(ExprPtr e) : expr(std::move(e)) {}

    void dump(std::ostream& os, int indent = 0) const override {
        ast_detail::indent_line(os, indent);
        os << "IsVoid";
        ast_detail::print_type(os, computed_type);
        os << " [line " << line_number << "]\n";
        expr->dump(os, indent + 1);
    }
};