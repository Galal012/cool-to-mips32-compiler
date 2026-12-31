#include "semantic.hpp"
#include <algorithm>
#include <iostream>
#include <unordered_set>

namespace {
bool is_primitive_eq_type(const std::string& t) {
    return t == "Int" || t == "String" || t == "Bool";
}

bool is_uninheritable_type(const std::string& t) {
    return t == "Int" || t == "String" || t == "Bool" || t == "SELF_TYPE";
}

void add_builtin_method(ClassInfo& cls,
                        std::string name,
                        std::vector<std::string> param_names,
                        std::vector<std::string> param_types,
                        std::string return_type) {
    cls.method_index[name] = cls.methods.size();
    cls.methods.push_back(MethodInfo{
        std::move(name),
        std::move(param_names),
        std::move(param_types),
        std::move(return_type),
        nullptr
    });
}
} // namespace

// =============================================================================
// SymbolTable
// =============================================================================

SymbolTable::SymbolTable(std::string filename) : filename_(std::move(filename)) {
    init_builtins();
}

void SymbolTable::report_error(int line, const std::string& msg) {
    std::cerr << filename_ << ":" << line << ": semantic error: " << msg << '\n';
    ++error_count_;
}

void SymbolTable::init_builtins() {
    auto add_cls = [&](std::string name, std::string parent) -> ClassInfo& {
        ClassInfo info;
        info.name = name;
        info.parent = std::move(parent);
        info.is_builtin = true;
        auto [it, _] = classes_.emplace(std::move(name), std::move(info));
        return it->second;
    };

    ClassInfo& obj = add_cls("Object", "");
    add_builtin_method(obj, "abort", {}, {}, "Object");
    add_builtin_method(obj, "type_name", {}, {}, "String");
    add_builtin_method(obj, "copy", {}, {}, "SELF_TYPE");

    ClassInfo& io = add_cls("IO", "Object");
    add_builtin_method(io, "out_string", {"x"}, {"String"}, "SELF_TYPE");
    add_builtin_method(io, "out_int", {"x"}, {"Int"}, "SELF_TYPE");
    add_builtin_method(io, "in_string", {}, {}, "String");
    add_builtin_method(io, "in_int", {}, {}, "Int");

    add_cls("Int", "Object");

    ClassInfo& str = add_cls("String", "Object");
    add_builtin_method(str, "length", {}, {}, "Int");
    add_builtin_method(str, "concat", {"s"}, {"String"}, "String");
    add_builtin_method(str, "substr", {"i", "l"}, {"Int", "Int"}, "String");

    add_cls("Bool", "Object");
}

bool SymbolTable::build(const Program& prog) {
    pass1_register_classes(prog);
    pass2_validate_parents();
    pass3_detect_cycles();
    pass4_register_features();
    pass5_validate_inheritance_and_main();
    return error_count_ == 0;
}

// Pass 1: Register class shells, reject duplicates / built-in redefinitions / SELF_TYPE
void SymbolTable::pass1_register_classes(const Program& prog) {
    for (const auto& cls : prog.classes) {
        if (cls->name == "SELF_TYPE") {
            report_error(cls->line_number, "cannot define class named 'SELF_TYPE'");
            continue;
        }
        auto it = classes_.find(cls->name);
        if (it != classes_.end()) {
            if (it->second.is_builtin) {
                report_error(cls->line_number,
                             "redefinition of built-in class '" + cls->name + "'");
            } else {
                report_error(cls->line_number,
                             "class '" + cls->name + "' is already defined");
            }
            continue;
        }

        ClassInfo info;
        info.name = cls->name;
        info.parent = cls->parent;
        info.is_builtin = false;
        info.decl = cls.get();
        classes_.emplace(cls->name, std::move(info));
        user_class_order_.push_back(cls->name);
    }
}

// Pass 2: Reject undefined parents or inheriting from Int / String / Bool / SELF_TYPE
void SymbolTable::pass2_validate_parents() {
    for (const auto& cname : user_class_order_) {
        ClassInfo& info = classes_.at(cname);
        const int line = info.decl ? info.decl->line_number : 0;

        if (is_uninheritable_type(info.parent)) {
            report_error(line, "class '" + info.name + "' cannot inherit from '" +
                                   info.parent + "'");
            info.parent = "Object"; // safe fallback so later passes don't crash
        } else if (!has_class(info.parent)) {
            report_error(line, "class '" + info.name +
                                   "' inherits from undefined class '" + info.parent + "'");
            info.parent = "Object";
        }
    }
}

// Pass 3: Detect inheritance cycles using 3-color traversal
void SymbolTable::pass3_detect_cycles() {
    // 0 = unvisited, 1 = visiting (on current chain), 2 = done
    std::unordered_map<std::string, int> state;
    for (const auto& cname : user_class_order_) {
        if (state[cname] != 0) continue;

        std::vector<std::string> path;
        std::string curr = cname;

        while (!curr.empty() && has_class(curr)) {
            if (state[curr] == 2) break;
            if (state[curr] == 1) {
                // Found a cycle starting at `curr`
                auto cycle_start = std::find(path.begin(), path.end(), curr);
                for (auto it = cycle_start; it != path.end(); ++it) {
                    ClassInfo& ci = classes_.at(*it);
                    if (!ci.has_cycle) {
                        ci.has_cycle = true;
                        int line = ci.decl ? ci.decl->line_number : 0;
                        report_error(line, "class '" + ci.name +
                                               "' is involved in an inheritance cycle");
                    }
                }
                break;
            }
            state[curr] = 1;
            path.push_back(curr);
            curr = classes_.at(curr).parent;
        }

        for (const auto& node : path) {
            state[node] = 2;
        }
    }
}

bool SymbolTable::is_array_syntax(const std::string& type) {
    return type.size() >= 2 && type.compare(type.size() - 2, 2, "[]") == 0;
}

bool SymbolTable::is_valid_type(const std::string& type, bool allow_self_type) const {
    if (type == "SELF_TYPE") return allow_self_type;
    if (type == "Int[]") return true;
    if (is_array_syntax(type)) return false;
    return has_class(type);
}

bool SymbolTable::validate_declared_type(const std::string& type,
                                         bool allow_self_type,
                                         int line,
                                         const std::string& context) {
    if (type == "SELF_TYPE" && !allow_self_type) {
        report_error(line, "SELF_TYPE cannot be used as " + context);
        return false;
    }
    if (is_array_syntax(type) && type != "Int[]") {
        report_error(line, "unsupported array type '" + type + "' in " + context +
                               " (only Int[] is supported)");
        return false;
    }
    if (!is_valid_type(type, allow_self_type)) {
        report_error(line, "undefined type '" + type + "' in " + context);
        return false;
    }
    return true;
}

// Pass 4: Register local attributes and methods per class (preserving order)
void SymbolTable::pass4_register_features() {
    for (const auto& cname : user_class_order_) {
        ClassInfo& cls = classes_.at(cname);
        if (!cls.decl) continue;

        for (const auto& feat : cls.decl->features) {
            if (auto* attr = dynamic_cast<const Attribute*>(feat.get())) {
                if (attr->name == "self") {
                    report_error(attr->line_number,
                                 "attribute cannot be named 'self' in class '" + cname + "'");
                    continue;
                }
                if (cls.attr_index.count(attr->name)) {
                    report_error(attr->line_number,
                                 "duplicate attribute '" + attr->name + "' in class '" + cname + "'");
                    continue;
                }
                std::string valid_type = attr->type;
                if (!validate_declared_type(attr->type, /*allow_self_type=*/true,
                                            attr->line_number,
                                            "attribute '" + attr->name + "'")) {
                    valid_type = "Object";
                }
                cls.attr_index[attr->name] = cls.attributes.size();
                cls.attributes.push_back(AttrInfo{attr->name, valid_type, attr});
            } else if (auto* meth = dynamic_cast<const Method*>(feat.get())) {
                if (cls.method_index.count(meth->name)) {
                    report_error(meth->line_number,
                                 "duplicate method '" + meth->name + "' in class '" + cname + "'");
                    continue;
                }

                MethodInfo minfo;
                minfo.name = meth->name;
                minfo.node = meth;

                std::unordered_set<std::string> seen_formals;
                for (const auto& f : meth->formals) {
                    if (f.name == "self") {
                        report_error(f.line_number,
                                     "formal parameter cannot be named 'self' in method '" +
                                         meth->name + "'");
                    } else if (!seen_formals.insert(f.name).second) {
                        report_error(f.line_number,
                                     "duplicate formal parameter '" + f.name + "' in method '" +
                                         meth->name + "'");
                    }
                    std::string ftype = f.type;
                    if (!validate_declared_type(f.type, /*allow_self_type=*/false,
                                                f.line_number,
                                                "formal parameter '" + f.name + "'")) {
                        ftype = "Object";
                    }
                    minfo.param_names.push_back(f.name);
                    minfo.param_types.push_back(std::move(ftype));
                }

                std::string rtype = meth->return_type;
                if (!validate_declared_type(meth->return_type, /*allow_self_type=*/true,
                                            meth->line_number,
                                            "return type of method '" + meth->name + "'")) {
                    rtype = "Object";
                }
                minfo.return_type = std::move(rtype);

                cls.method_index[meth->name] = cls.methods.size();
                cls.methods.push_back(std::move(minfo));
            }
        }
    }
}

// Pass 5: Reject inherited attribute redefinitions, enforce exact override signatures, verify Main.main()
void SymbolTable::pass5_validate_inheritance_and_main() {
    for (const auto& cname : user_class_order_) {
        const ClassInfo& cls = classes_.at(cname);

        // Check attributes against all ancestors
        for (const auto& attr : cls.attributes) {
            std::unordered_set<std::string> visited{cname};
            std::string anc = cls.parent;
            while (!anc.empty() && has_class(anc) && visited.insert(anc).second) {
                const ClassInfo& ainfo = classes_.at(anc);
                if (ainfo.attr_index.count(attr.name)) {
                    int line = attr.node ? attr.node->line_number : 0;
                    report_error(line, "attribute '" + attr.name + "' in class '" + cname +
                                           "' redefines inherited attribute from '" + anc + "'");
                    break;
                }
                anc = ainfo.parent;
            }
        }

        // Check overridden methods against nearest ancestor definition
        for (const auto& meth : cls.methods) {
            const MethodInfo* parent_meth = lookup_method(cls.parent, meth.name);
            if (!parent_meth) continue;

            int line = meth.node ? meth.node->line_number : 0;
            if (meth.param_types.size() != parent_meth->param_types.size()) {
                report_error(line, "overridden method '" + meth.name + "' in class '" + cname +
                                       "' has " + std::to_string(meth.param_types.size()) +
                                       " parameter(s), expected " +
                                       std::to_string(parent_meth->param_types.size()));
                continue;
            }
            for (size_t i = 0; i < meth.param_types.size(); ++i) {
                if (meth.param_types[i] != parent_meth->param_types[i]) {
                    report_error(line, "overridden method '" + meth.name + "' in class '" + cname +
                                           "' parameter " + std::to_string(i + 1) + " has type '" +
                                           meth.param_types[i] + "', expected '" +
                                           parent_meth->param_types[i] + "'");
                }
            }
            if (meth.return_type != parent_meth->return_type) {
                report_error(line, "overridden method '" + meth.name + "' in class '" + cname +
                                       "' has return type '" + meth.return_type +
                                       "', expected '" + parent_meth->return_type + "'");
            }
        }
    }

    // Verify class Main exists with 0-arg main() defined directly in Main (COOL Section 9)
    const ClassInfo* main_cls = get_class("Main");
    if (!main_cls || main_cls->is_builtin) {
        report_error(0, "class 'Main' is not defined");
        return;
    }
    auto it = main_cls->method_index.find("main");
    if (it == main_cls->method_index.end()) {
        int line = main_cls->decl ? main_cls->decl->line_number : 0;
        report_error(line, "class 'Main' must define a 'main' method directly");
    } else {
        const MethodInfo& main_meth = main_cls->methods[it->second];
        if (!main_meth.param_types.empty()) {
            int line = main_meth.node ? main_meth.node->line_number : 0;
            report_error(line, "'Main.main' must take 0 formal parameters");
        }
    }
}

bool SymbolTable::has_class(const std::string& name) const {
    return classes_.find(name) != classes_.end();
}

const ClassInfo* SymbolTable::get_class(const std::string& name) const {
    auto it = classes_.find(name);
    return it == classes_.end() ? nullptr : &it->second;
}

const MethodInfo* SymbolTable::lookup_method(const std::string& class_name,
                                             const std::string& method_name) const {
    std::unordered_set<std::string> visited;
    std::string curr = class_name;
    while (!curr.empty() && visited.insert(curr).second) {
        const ClassInfo* info = get_class(curr);
        if (!info) break;
        auto it = info->method_index.find(method_name);
        if (it != info->method_index.end()) {
            return &info->methods[it->second];
        }
        curr = info->parent;
    }
    return nullptr;
}

std::vector<AttrInfo> SymbolTable::get_all_attributes(const std::string& class_name) const {
    std::vector<const ClassInfo*> chain;
    std::unordered_set<std::string> visited;
    std::string curr = class_name;

    while (!curr.empty() && visited.insert(curr).second) {
        const ClassInfo* info = get_class(curr);
        if (!info) break;
        chain.push_back(info);
        curr = info->parent;
    }

    // Reverse to iterate from greatest ancestor (Object) down to `class_name`
    std::reverse(chain.begin(), chain.end());

    std::vector<AttrInfo> result;
    for (const ClassInfo* ci : chain) {
        for (const auto& attr : ci->attributes) {
            result.push_back(attr);
        }
    }
    return result;
}

bool SymbolTable::is_subtype(const std::string& sub,
                             const std::string& sup,
                             const std::string& current_class) const {
    if (sub == sup) return true;
    if (sup == "Object") return true;
    // No concrete class C conforms to SELF_TYPE_C (only SELF_TYPE_C <= SELF_TYPE_C)
    if (sup == "SELF_TYPE") return false;

    std::string actual_sub = (sub == "SELF_TYPE") ? current_class : sub;
    if (actual_sub == sup) return true;

    // Int[] only conforms to Int[] and Object (handled above)
    if (actual_sub == "Int[]" || sup == "Int[]") return false;

    std::unordered_set<std::string> visited;
    std::string curr = actual_sub;
    while (!curr.empty() && visited.insert(curr).second) {
        if (curr == sup) return true;
        const ClassInfo* info = get_class(curr);
        if (!info) break;
        curr = info->parent;
    }
    return false;
}

std::string SymbolTable::lub(const std::string& t1,
                             const std::string& t2,
                             const std::string& current_class) const {
    if (t1 == t2) return t1;
    if (t1 == "Int[]" || t2 == "Int[]") return "Object";

    std::string a = (t1 == "SELF_TYPE") ? current_class : t1;
    std::string b = (t2 == "SELF_TYPE") ? current_class : t2;
    if (a == b) return a;

    std::unordered_set<std::string> ancestors_a;
    std::string curr = a;
    while (!curr.empty() && ancestors_a.insert(curr).second) {
        const ClassInfo* info = get_class(curr);
        if (!info) break;
        curr = info->parent;
    }

    std::unordered_set<std::string> visited_b;
    curr = b;
    while (!curr.empty() && visited_b.insert(curr).second) {
        if (ancestors_a.count(curr)) return curr;
        const ClassInfo* info = get_class(curr);
        if (!info) break;
        curr = info->parent;
    }
    return "Object";
}

// =============================================================================
// Scope
// =============================================================================

void Scope::push() {
    frames_.emplace_back();
}

void Scope::pop() {
    if (!frames_.empty()) frames_.pop_back();
}

void Scope::add(const std::string& name, const std::string& type) {
    if (!frames_.empty()) {
        frames_.back()[name] = type;
    }
}

std::optional<std::string> Scope::lookup(const std::string& name) const {
    for (auto it = frames_.rbegin(); it != frames_.rend(); ++it) {
        auto found = it->find(name);
        if (found != it->end()) return found->second;
    }
    return std::nullopt;
}

// =============================================================================
// TypeChecker
// =============================================================================

TypeChecker::TypeChecker(SymbolTable& symtab) : symtab_(symtab) {}

void TypeChecker::check_program(Program& prog) {
    for (auto& cls : prog.classes) {
        const ClassInfo* info = symtab_.get_class(cls->name);
        // Skip duplicate / invalid class shells that weren't registered to this AST node
        if (!info || info->decl != cls.get()) continue;
        check_class(*cls);
    }
}

void TypeChecker::check_class(ClassDecl& cls) {
    current_class_ = cls.name;
    scope_.push();

    // Seed class scope with all inherited + local attributes and `self : SELF_TYPE`
    for (const auto& attr : symtab_.get_all_attributes(cls.name)) {
        scope_.add(attr.name, attr.type);
    }
    scope_.add("self", "SELF_TYPE");

    // Check attribute initializers first, then method bodies
    for (auto& feat : cls.features) {
        if (auto* attr = dynamic_cast<Attribute*>(feat.get())) {
            check_attribute(*attr);
        }
    }
    for (auto& feat : cls.features) {
        if (auto* meth = dynamic_cast<Method*>(feat.get())) {
            check_method(*meth);
        }
    }

    scope_.pop();
    current_class_.clear();
}

void TypeChecker::check_attribute(Attribute& attr) {
    if (!attr.init) return;

    std::string init_type = check_expr(*attr.init);
    std::string decl_type = symtab_.is_valid_type(attr.type, true) ? attr.type : "Object";

    if (!symtab_.is_subtype(init_type, decl_type, current_class_)) {
        symtab_.report_error(attr.line_number,
                             "initializer type '" + init_type + "' for attribute '" +
                                 attr.name + "' does not conform to declared type '" +
                                 decl_type + "'");
    }
}

void TypeChecker::check_method(Method& method) {
    scope_.push();
    for (const auto& f : method.formals) {
        if (f.name == "self") continue;
        std::string ftype = symtab_.is_valid_type(f.type, false) ? f.type : "Object";
        scope_.add(f.name, ftype);
    }

    std::string body_type = check_expr(*method.body);
    std::string ret_type = symtab_.is_valid_type(method.return_type, true)
                               ? method.return_type
                               : "Object";

    if (!symtab_.is_subtype(body_type, ret_type, current_class_)) {
        symtab_.report_error(method.line_number,
                             "inferred return type '" + body_type + "' of method '" +
                                 method.name + "' does not conform to declared return type '" +
                                 ret_type + "'");
    }

    scope_.pop();
}

std::string TypeChecker::check_expr(Expr& expr) {
    std::string type = "Object";

    if (dynamic_cast<IntExpr*>(&expr)) {
        type = "Int";
    } else if (dynamic_cast<StringExpr*>(&expr)) {
        type = "String";
    } else if (dynamic_cast<BoolExpr*>(&expr)) {
        type = "Bool";
    } else if (auto* obj = dynamic_cast<ObjectExpr*>(&expr)) {
        auto found = scope_.lookup(obj->name);
        if (!found) {
            symtab_.report_error(obj->line_number,
                                 "undeclared identifier '" + obj->name + "'");
            type = "Object";
        } else {
            type = *found;
        }
    } else if (auto* assign = dynamic_cast<AssignExpr*>(&expr)) {
        std::string rhs_type = check_expr(*assign->rhs);
        if (assign->name == "self") {
            symtab_.report_error(assign->line_number, "cannot assign to 'self'");
            type = rhs_type;
        } else {
            auto lhs_type = scope_.lookup(assign->name);
            if (!lhs_type) {
                symtab_.report_error(assign->line_number,
                                     "assignment to undeclared identifier '" + assign->name + "'");
                type = "Object";
            } else {
                if (!symtab_.is_subtype(rhs_type, *lhs_type, current_class_)) {
                    symtab_.report_error(assign->line_number,
                                         "type '" + rhs_type + "' does not conform to declared type '" +
                                             *lhs_type + "' of '" + assign->name + "'");
                }
                type = rhs_type;
            }
        }
    } else if (auto* unary = dynamic_cast<UnaryExpr*>(&expr)) {
        std::string sub_type = check_expr(*unary->expr);
        if (unary->op == UnaryOp::Neg) {
            if (sub_type != "Int") {
                symtab_.report_error(unary->line_number,
                                     "operator '~' requires Int operand, got '" + sub_type + "'");
            }
            type = "Int";
        } else {
            if (sub_type != "Bool") {
                symtab_.report_error(unary->line_number,
                                     "operator 'not' requires Bool operand, got '" + sub_type + "'");
            }
            type = "Bool";
        }
    } else if (auto* bin = dynamic_cast<BinaryExpr*>(&expr)) {
        std::string lt = check_expr(*bin->left);
        std::string rt = check_expr(*bin->right);
        switch (bin->op) {
            case BinOp::Add:
            case BinOp::Sub:
            case BinOp::Mul:
            case BinOp::Div:
                if (lt != "Int" || rt != "Int") {
                    symtab_.report_error(bin->line_number,
                                         std::string("arithmetic operator '") + binop_str(bin->op) +
                                             "' requires Int operands, got '" + lt + "' and '" + rt + "'");
                }
                type = "Int";
                break;
            case BinOp::Lt:
            case BinOp::Le:
                if (lt != "Int" || rt != "Int") {
                    symtab_.report_error(bin->line_number,
                                         std::string("comparison operator '") + binop_str(bin->op) +
                                             "' requires Int operands, got '" + lt + "' and '" + rt + "'");
                }
                type = "Bool";
                break;
            case BinOp::Eq:
                if ((is_primitive_eq_type(lt) || is_primitive_eq_type(rt)) && lt != rt) {
                    symtab_.report_error(bin->line_number,
                                         "illegal '=' comparison between '" + lt + "' and '" + rt + "'");
                }
                type = "Bool";
                break;
        }
    } else if (auto* if_e = dynamic_cast<IfExpr*>(&expr)) {
        std::string ct = check_expr(*if_e->cond);
        if (ct != "Bool") {
            symtab_.report_error(if_e->line_number,
                                 "if condition must have type Bool, got '" + ct + "'");
        }
        std::string tt = check_expr(*if_e->then_branch);
        std::string et = check_expr(*if_e->else_branch);
        type = symtab_.lub(tt, et, current_class_);
    } else if (auto* wh = dynamic_cast<WhileExpr*>(&expr)) {
        std::string ct = check_expr(*wh->cond);
        if (ct != "Bool") {
            symtab_.report_error(wh->line_number,
                                 "while condition must have type Bool, got '" + ct + "'");
        }
        check_expr(*wh->body);
        type = "Object";
    } else if (auto* blk = dynamic_cast<BlockExpr*>(&expr)) {
        type = "Object";
        for (auto& e : blk->exprs) {
            type = check_expr(*e);
        }
    } else if (auto* let_e = dynamic_cast<LetExpr*>(&expr)) {
        type = check_let(*let_e);
    } else if (auto* case_e = dynamic_cast<CaseExpr*>(&expr)) {
        type = check_case(*case_e);
    } else if (auto* new_e = dynamic_cast<NewExpr*>(&expr)) {
        if (new_e->type_name != "SELF_TYPE" && !symtab_.has_class(new_e->type_name)) {
            symtab_.report_error(new_e->line_number,
                                 "'new' used with undefined class '" + new_e->type_name + "'");
            type = "Object";
        } else {
            type = new_e->type_name;
        }
    } else if (auto* isv = dynamic_cast<IsVoidExpr*>(&expr)) {
        check_expr(*isv->expr);
        type = "Bool";
    } else if (auto* na = dynamic_cast<NewArrayExpr*>(&expr)) {
        std::string sz_type = check_expr(*na->size);
        if (na->elem_type != "Int") {
            symtab_.report_error(na->line_number,
                                 "unsupported array allocation 'new " + na->elem_type +
                                     "[...]' (only Int[] is supported)");
        }
        if (sz_type != "Int") {
            symtab_.report_error(na->line_number,
                                 "array size expression must have type Int, got '" + sz_type + "'");
        }
        type = "Int[]";
    } else if (auto* ag = dynamic_cast<ArrayGetExpr*>(&expr)) {
        std::string arr_t = check_expr(*ag->array);
        std::string idx_t = check_expr(*ag->index);
        if (arr_t != "Int[]") {
            symtab_.report_error(ag->line_number,
                                 "array indexing requires target of type Int[], got '" + arr_t + "'");
        }
        if (idx_t != "Int") {
            symtab_.report_error(ag->line_number,
                                 "array index must have type Int, got '" + idx_t + "'");
        }
        type = "Int";
    } else if (auto* as = dynamic_cast<ArraySetExpr*>(&expr)) {
        std::string arr_t = check_expr(*as->array);
        std::string idx_t = check_expr(*as->index);
        std::string val_t = check_expr(*as->value);
        if (arr_t != "Int[]") {
            symtab_.report_error(as->line_number,
                                 "array element assignment requires target of type Int[], got '" +
                                     arr_t + "'");
        }
        if (idx_t != "Int") {
            symtab_.report_error(as->line_number,
                                 "array index must have type Int, got '" + idx_t + "'");
        }
        if (val_t != "Int") {
            symtab_.report_error(as->line_number,
                                 "array element value must have type Int, got '" + val_t + "'");
        }
        type = "Int";
    } else if (auto* disp = dynamic_cast<DispatchExpr*>(&expr)) {
        type = check_dispatch(*disp);
    } else if (auto* sdisp = dynamic_cast<StaticDispatchExpr*>(&expr)) {
        type = check_static_dispatch(*sdisp);
    }

    expr.computed_type = type;
    return type;
}

std::string TypeChecker::check_dispatch(DispatchExpr& node) {
    std::string t0 = check_expr(*node.expr);
    std::vector<std::string> arg_types;
    arg_types.reserve(node.args.size());
    for (auto& arg : node.args) {
        arg_types.push_back(check_expr(*arg));
    }

    // 1D Int[] built-in dispatch rule: only .length() with 0 args
    if (t0 == "Int[]") {
        if (node.method_name == "length") {
            if (!arg_types.empty()) {
                symtab_.report_error(node.line_number,
                                     "method 'Int[].length' expects 0 arguments, got " +
                                         std::to_string(arg_types.size()));
            }
            return "Int";
        }
        symtab_.report_error(node.line_number,
                             "method '" + node.method_name +
                                 "' is not defined on Int[] (only length() is supported)");
        return "Object";
    }

    std::string receiver_class = (t0 == "SELF_TYPE") ? current_class_ : t0;
    const MethodInfo* meth = symtab_.lookup_method(receiver_class, node.method_name);
    if (!meth) {
        symtab_.report_error(node.line_number,
                             "dispatch to undefined method '" + node.method_name +
                                 "' on class '" + receiver_class + "'");
        return "Object";
    }

    if (arg_types.size() != meth->param_types.size()) {
        symtab_.report_error(node.line_number,
                             "method '" + receiver_class + "." + node.method_name +
                                 "' expects " + std::to_string(meth->param_types.size()) +
                                 " argument(s), got " + std::to_string(arg_types.size()));
    } else {
        for (size_t i = 0; i < arg_types.size(); ++i) {
            if (!symtab_.is_subtype(arg_types[i], meth->param_types[i], current_class_)) {
                symtab_.report_error(node.line_number,
                                     "argument " + std::to_string(i + 1) + " of '" +
                                         node.method_name + "' has type '" + arg_types[i] +
                                         "', expected '" + meth->param_types[i] + "'");
            }
        }
    }

    return (meth->return_type == "SELF_TYPE") ? t0 : meth->return_type;
}

std::string TypeChecker::check_static_dispatch(StaticDispatchExpr& node) {
    std::string t0 = check_expr(*node.expr);
    std::vector<std::string> arg_types;
    arg_types.reserve(node.args.size());
    for (auto& arg : node.args) {
        arg_types.push_back(check_expr(*arg));
    }

    if (t0 == "Int[]") {
        symtab_.report_error(node.line_number,
                             "static dispatch is not allowed on Int[]");
        return "Object";
    }
    if (node.type_name == "SELF_TYPE") {
        symtab_.report_error(node.line_number,
                             "static dispatch target cannot be 'SELF_TYPE'");
        return "Object";
    }
    if (!symtab_.has_class(node.type_name)) {
        symtab_.report_error(node.line_number,
                             "static dispatch to undefined class '" + node.type_name + "'");
        return "Object";
    }
    if (!symtab_.is_subtype(t0, node.type_name, current_class_)) {
        symtab_.report_error(node.line_number,
                             "expression type '" + t0 + "' does not conform to static dispatch type '" +
                                 node.type_name + "'");
    }

    const MethodInfo* meth = symtab_.lookup_method(node.type_name, node.method_name);
    if (!meth) {
        symtab_.report_error(node.line_number,
                             "static dispatch to undefined method '" + node.method_name +
                                 "' on class '" + node.type_name + "'");
        return "Object";
    }

    if (arg_types.size() != meth->param_types.size()) {
        symtab_.report_error(node.line_number,
                             "method '" + node.type_name + "." + node.method_name +
                                 "' expects " + std::to_string(meth->param_types.size()) +
                                 " argument(s), got " + std::to_string(arg_types.size()));
    } else {
        for (size_t i = 0; i < arg_types.size(); ++i) {
            if (!symtab_.is_subtype(arg_types[i], meth->param_types[i], current_class_)) {
                symtab_.report_error(node.line_number,
                                     "argument " + std::to_string(i + 1) + " of '" +
                                         node.method_name + "' has type '" + arg_types[i] +
                                         "', expected '" + meth->param_types[i] + "'");
            }
        }
    }

    return (meth->return_type == "SELF_TYPE") ? t0 : meth->return_type;
}

std::string TypeChecker::check_let(LetExpr& node) {
    if (node.name == "self") {
        symtab_.report_error(node.line_number, "cannot bind 'self' in a let expression");
    }

    std::string decl_type = node.type;
    if (SymbolTable::is_array_syntax(node.type) && node.type != "Int[]") {
        symtab_.report_error(node.line_number,
                             "unsupported array type '" + node.type +
                                 "' in let binding (only Int[] is supported)");
        decl_type = "Object";
    } else if (!symtab_.is_valid_type(node.type, /*allow_self_type=*/true)) {
        symtab_.report_error(node.line_number,
                             "undefined type '" + node.type + "' in let binding '" +
                                 node.name + "'");
        decl_type = "Object";
    }

    // Initializer is type-checked in the OUTER scope (before `node.name` is bound)
    if (node.init) {
        std::string init_type = check_expr(*node.init);
        if (!symtab_.is_subtype(init_type, decl_type, current_class_)) {
            symtab_.report_error(node.line_number,
                                 "initializer type '" + init_type + "' for let variable '" +
                                     node.name + "' does not conform to declared type '" +
                                     decl_type + "'");
        }
    }

    scope_.push();
    if (node.name != "self") {
        scope_.add(node.name, decl_type);
    }
    std::string body_type = check_expr(*node.body);
    scope_.pop();

    return body_type;
}

std::string TypeChecker::check_case(CaseExpr& node) {
    check_expr(*node.expr);

    std::unordered_set<std::string> seen_types;
    std::string result_type;

    for (auto& br : node.branches) {
        if (br.name == "self") {
            symtab_.report_error(br.line_number, "cannot bind 'self' in a case branch");
        }

        std::string branch_decl_type = br.type;
        if (br.type == "SELF_TYPE") {
            symtab_.report_error(br.line_number,
                                 "SELF_TYPE cannot be used as case branch type");
            branch_decl_type = "Object";
        } else if (SymbolTable::is_array_syntax(br.type) && br.type != "Int[]") {
            symtab_.report_error(br.line_number,
                                 "unsupported array type '" + br.type +
                                     "' in case branch (only Int[] is supported)");
            branch_decl_type = "Object";
        } else if (!symtab_.is_valid_type(br.type, /*allow_self_type=*/false)) {
            symtab_.report_error(br.line_number,
                                 "undefined type '" + br.type + "' in case branch");
            branch_decl_type = "Object";
        } else if (!seen_types.insert(br.type).second) {
            symtab_.report_error(br.line_number,
                                 "duplicate branch type '" + br.type + "' in case expression");
        }

        scope_.push();
        if (br.name != "self") {
            scope_.add(br.name, branch_decl_type);
        }
        std::string bt = check_expr(*br.body);
        scope_.pop();

        result_type = result_type.empty() ? bt : symtab_.lub(result_type, bt, current_class_);
    }

    return result_type.empty() ? "Object" : result_type;
}

// =============================================================================
// SemanticAnalyzer
// =============================================================================

SemanticAnalyzer::SemanticAnalyzer(std::string filename)
    : symtab_(std::move(filename)) {}

bool SemanticAnalyzer::analyze(Program& prog) {
    symtab_.build(prog);
    TypeChecker checker(symtab_);
    checker.check_program(prog);
    return symtab_.error_count() == 0;
}