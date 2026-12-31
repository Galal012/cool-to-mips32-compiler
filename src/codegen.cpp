#include "codegen.hpp"
#include <stdexcept>
#include <unordered_set>

CodeGenerator::CodeGenerator(const Program& prog, const SymbolTable& symtab)
    : prog_(prog), symtab_(symtab) {}

// =============================================================================
// Class Metadata (Tags & Object Layouts)
// =============================================================================

void CodeGenerator::build_class_metadata() {
    all_classes_.clear();
    user_classes_.clear();
    class_tags_.clear();
    class_attrs_.clear();
    attr_offsets_.clear();

    const std::vector<std::string> builtins = {"Object", "IO", "Int", "String", "Bool"};
    int next_tag = 0;
    for (const auto& name : builtins) {
        all_classes_.push_back(name);
        class_tags_[name] = next_tag++;
    }

    for (const auto& cls : prog_.classes) {
        const ClassInfo* info = symtab_.get_class(cls->name);
        if (!info || info->decl != cls.get()) continue;
        all_classes_.push_back(cls->name);
        user_classes_.push_back(cls->name);
        class_tags_[cls->name] = next_tag++;
    }

    // Reuse SymbolTable::get_all_attributes(C) for ancestor-to-child layout:
    // word 0 = class_tag, words 1..k = attributes in exact inheritance + source order.
    for (const auto& cname : all_classes_) {
        auto attrs = symtab_.get_all_attributes(cname);
        auto& offsets = attr_offsets_[cname];
        for (size_t i = 0; i < attrs.size(); ++i) {
            offsets[attrs[i].name] = static_cast<int>(i) + 1;
        }
        class_attrs_[cname] = std::move(attrs);
    }
}

std::string CodeGenerator::find_defining_class(const std::string& start_class,
                                               const std::string& method_name) const {
    std::unordered_set<std::string> visited;
    std::string curr = start_class;
    while (!curr.empty() && visited.insert(curr).second) {
        const ClassInfo* info = symtab_.get_class(curr);
        if (!info) break;
        if (info->method_index.count(method_name)) {
            return info->name;
        }
        curr = info->parent;
    }
    throw std::runtime_error("codegen error: method '" + method_name +
                             "' not found in hierarchy of '" + start_class + "'");
}

int CodeGenerator::lookup_attr_offset(const std::string& class_name,
                                      const std::string& attr_name) const {
    auto cit = attr_offsets_.find(class_name);
    if (cit == attr_offsets_.end()) return -1;
    auto ait = cit->second.find(attr_name);
    return ait == cit->second.end() ? -1 : ait->second;
}

// =============================================================================
// Module & Function Emitters
// =============================================================================

void CodeGenerator::emit_runtime_declarations(std::ostream& os) {
    os << "; COOL -> LLVM IR (SPIM MIPS32 target, zero globals, no switch)\n"
       << "declare void @__cool_out_int(i32)\n"
       << "declare void @__cool_out_char(i32)\n"
       << "declare i32  @__cool_in_int()\n"
       << "declare i32  @__cool_alloc(i32)\n"
       << "declare void @__cool_abort()\n\n";
}

void CodeGenerator::reset_function_buffers(const std::string& class_name,
                                           const std::string& self_reg) {
    entry_allocas_.str("");
    entry_allocas_.clear();
    body_ir_.str("");
    body_ir_.clear();
    current_class_ = class_name;
    self_reg_ = self_reg;
    reg_counter_ = 0;
    label_counter_ = 0;
    locals_.clear();
}

std::string CodeGenerator::next_reg(const std::string& prefix) {
    return "%" + prefix + std::to_string(reg_counter_++);
}

std::string CodeGenerator::next_label(const std::string& prefix) {
    return prefix + "." + std::to_string(label_counter_++);
}

std::string CodeGenerator::emit_entry_alloca(const std::string& hint) {
    std::string slot = next_reg(hint + "_slot");
    entry_allocas_ << "  " << slot << " = alloca i32\n";
    return slot;
}

void CodeGenerator::push_scope() {
    locals_.emplace_back();
}

void CodeGenerator::pop_scope() {
    if (!locals_.empty()) locals_.pop_back();
}

void CodeGenerator::bind_local(const std::string& name, const std::string& slot_ptr) {
    if (!locals_.empty()) {
        locals_.back()[name] = slot_ptr;
    }
}

std::string CodeGenerator::lookup_local(const std::string& name) const {
    for (auto it = locals_.rbegin(); it != locals_.rend(); ++it) {
        auto found = it->find(name);
        if (found != it->end()) return found->second;
    }
    return "";
}

std::string CodeGenerator::emit_self_attr_ptr(int word_offset) {
    std::string base = next_reg("self_ptr");
    std::string gep  = next_reg("attr_ptr");
    body_ir_ << "  " << base << " = inttoptr i32 " << self_reg_ << " to ptr\n"
             << "  " << gep << " = getelementptr i32, ptr " << base
             << ", i32 " << word_offset << "\n";
    return gep;
}

void CodeGenerator::emit_builtin_constructors(std::ostream& os) {
    for (const char* bname : {"Object", "IO"}) {
        int tag = class_tags_.at(bname);
        os << "define i32 @" << bname << "_new() {\n"
           << "entry:\n"
           << "  %obj = call i32 @__cool_alloc(i32 4)\n"
           << "  %ptr = inttoptr i32 %obj to ptr\n"
           << "  store i32 " << tag << ", ptr %ptr\n"
           << "  ret i32 %obj\n"
           << "}\n\n";
    }
}

void CodeGenerator::emit_class_constructor(std::ostream& os, const std::string& class_name) {
    const auto& attrs = class_attrs_.at(class_name);
    const int tag = class_tags_.at(class_name);
    const int total_bytes = (1 + static_cast<int>(attrs.size())) * 4;

    reset_function_buffers(class_name, "%obj");
    push_scope();

    // 1. Allocate object and store class_tag at word 0
    body_ir_ << "  %obj = call i32 @__cool_alloc(i32 " << total_bytes << ")\n"
             << "  %obj_ptr = inttoptr i32 %obj to ptr\n"
             << "  store i32 " << tag << ", ptr %obj_ptr\n";

    // 2. Default-initialize all attribute slots 1..k to 0 BEFORE running initializers
    for (size_t i = 0; i < attrs.size(); ++i) {
        int offset = static_cast<int>(i) + 1;
        std::string slot_ptr = next_reg("init_z");
        body_ir_ << "  " << slot_ptr << " = getelementptr i32, ptr %obj_ptr, i32 "
                 << offset << "\n"
                 << "  store i32 0, ptr " << slot_ptr << "\n";
    }

    // 3. Run attribute initializers in ancestor-to-child source order
    for (size_t i = 0; i < attrs.size(); ++i) {
        const auto& attr = attrs[i];
        if (!attr.node || !attr.node->init) continue;

        int offset = static_cast<int>(i) + 1;
        std::string init_val = emit_expr(*attr.node->init);
        std::string attr_ptr = emit_self_attr_ptr(offset);
        body_ir_ << "  store i32 " << init_val << ", ptr " << attr_ptr << "\n";
    }

    pop_scope();

    os << "define i32 @" << class_name << "_new() {\n"
       << "entry:\n"
       << entry_allocas_.str()
       << body_ir_.str()
       << "  ret i32 %obj\n"
       << "}\n\n";
}

void CodeGenerator::emit_new_by_tag(std::ostream& os) {
    // Handles `new SELF_TYPE` using an icmp eq + br i1 chain (no LLVM `switch`)
    std::vector<std::string> instantiable = {"Object", "IO"};
    for (const auto& cname : user_classes_) {
        instantiable.push_back(cname);
    }

    os << "define i32 @__cool_new_by_tag(i32 %tag) {\n"
       << "entry:\n";

    for (size_t i = 0; i < instantiable.size(); ++i) {
        const std::string& cname = instantiable[i];
        const int tag = class_tags_.at(cname);
        const std::string match_lbl = "tag." + std::to_string(i);
        const std::string next_lbl  = "next." + std::to_string(i);

        os << "  %cmp." << i << " = icmp eq i32 %tag, " << tag << "\n"
           << "  br i1 %cmp." << i << ", label %" << match_lbl
           << ", label %" << next_lbl << "\n"
           << match_lbl << ":\n"
           << "  %res." << i << " = call i32 @" << cname << "_new()\n"
           << "  ret i32 %res." << i << "\n"
           << next_lbl << ":\n";
    }

    os << "  ret i32 0\n"
       << "}\n\n";
}

void CodeGenerator::emit_class_methods(std::ostream& os, const std::string& class_name) {
    const ClassInfo* info = symtab_.get_class(class_name);
    if (!info) return;

    for (const auto& meth : info->methods) {
        if (!meth.node || !meth.node->body) continue;

        reset_function_buffers(class_name, "%self");
        push_scope();

        // Copy each formal parameter into an entry-block alloca so assignment works
        for (size_t i = 0; i < meth.param_names.size(); ++i) {
            const std::string& pname = meth.param_names[i];
            std::string arg_reg = "%arg_" + std::to_string(i);
            std::string slot = emit_entry_alloca("param_" + pname);
            body_ir_ << "  store i32 " << arg_reg << ", ptr " << slot << "\n";
            bind_local(pname, slot);
        }

        std::string ret_val = emit_expr(*meth.node->body);
        pop_scope();

        os << "define i32 @" << class_name << "_" << meth.name << "(i32 %self";
        for (size_t i = 0; i < meth.param_names.size(); ++i) {
            os << ", i32 %arg_" << i;
        }
        os << ") {\n"
           << "entry:\n"
           << entry_allocas_.str()
           << body_ir_.str()
           << "  ret i32 " << ret_val << "\n"
           << "}\n\n";
    }
}

void CodeGenerator::emit_entry_main(std::ostream& os) {
    os << "define i32 @main() {\n"
       << "entry:\n"
       << "  %m = call i32 @Main_new()\n"
       << "  %ignored = call i32 @Main_main(i32 %m)\n"
       << "  ret i32 0\n"
       << "}\n";
}

void CodeGenerator::generate(std::ostream& os) {
    build_class_metadata();
    emit_runtime_declarations(os);
    emit_builtin_constructors(os);

    for (const auto& cname : user_classes_) {
        emit_class_constructor(os, cname);
    }

    emit_new_by_tag(os);

    for (const auto& cname : user_classes_) {
        emit_class_methods(os, cname);
    }

    emit_entry_main(os);
}

// =============================================================================
// Expression Emitters
// =============================================================================

std::string CodeGenerator::emit_expr(const Expr& expr) {
    if (auto* e = dynamic_cast<const IntExpr*>(&expr)) {
        return std::to_string(e->val);
    }
    if (auto* e = dynamic_cast<const BoolExpr*>(&expr)) {
        return e->val ? "1" : "0";
    }
    if (dynamic_cast<const StringExpr*>(&expr)) {
        // String literals are printed inline by IO.out_string; standalone strings yield 0
        return "0";
    }
    if (auto* e = dynamic_cast<const BinaryExpr*>(&expr)) {
        return emit_binary(*e);
    }
    if (auto* e = dynamic_cast<const UnaryExpr*>(&expr)) {
        return emit_unary(*e);
    }
    if (auto* e = dynamic_cast<const BlockExpr*>(&expr)) {
        std::string last = "0";
        for (const auto& sub : e->exprs) {
            last = emit_expr(*sub);
        }
        return last;
    }
    if (auto* e = dynamic_cast<const IfExpr*>(&expr)) {
        return emit_if(*e);
    }
    if (auto* e = dynamic_cast<const WhileExpr*>(&expr)) {
        return emit_while(*e);
    }
    if (auto* e = dynamic_cast<const LetExpr*>(&expr)) {
        return emit_let(*e);
    }
    if (auto* e = dynamic_cast<const AssignExpr*>(&expr)) {
        std::string rhs_val = emit_expr(*e->rhs);
        std::string slot = lookup_local(e->name);
        if (!slot.empty()) {
            body_ir_ << "  store i32 " << rhs_val << ", ptr " << slot << "\n";
            return rhs_val;
        }
        int offset = lookup_attr_offset(current_class_, e->name);
        if (offset > 0) {
            std::string attr_ptr = emit_self_attr_ptr(offset);
            body_ir_ << "  store i32 " << rhs_val << ", ptr " << attr_ptr << "\n";
            return rhs_val;
        }
        throw std::runtime_error("codegen error: unknown assignment target '" +
                                 e->name + "' in class '" + current_class_ + "'");
    }
    if (auto* e = dynamic_cast<const ObjectExpr*>(&expr)) {
        if (e->name == "self") {
            return self_reg_;
        }
        std::string slot = lookup_local(e->name);
        if (!slot.empty()) {
            std::string val = next_reg("ld");
            body_ir_ << "  " << val << " = load i32, ptr " << slot << "\n";
            return val;
        }
        int offset = lookup_attr_offset(current_class_, e->name);
        if (offset > 0) {
            std::string attr_ptr = emit_self_attr_ptr(offset);
            std::string val = next_reg("attr_ld");
            body_ir_ << "  " << val << " = load i32, ptr " << attr_ptr << "\n";
            return val;
        }
        throw std::runtime_error("codegen error: unknown identifier '" +
                                 e->name + "' in class '" + current_class_ + "'");
    }
    if (auto* e = dynamic_cast<const IsVoidExpr*>(&expr)) {
        std::string v = emit_expr(*e->expr);
        std::string cmp = next_reg("isv_cmp");
        std::string res = next_reg("isv");
        body_ir_ << "  " << cmp << " = icmp eq i32 " << v << ", 0\n"
                 << "  " << res << " = zext i1 " << cmp << " to i32\n";
        return res;
    }
    if (auto* e = dynamic_cast<const NewExpr*>(&expr)) {
        return emit_new(*e);
    }
    if (auto* e = dynamic_cast<const NewArrayExpr*>(&expr)) {
        return emit_new_array(*e);
    }
    if (auto* e = dynamic_cast<const ArrayGetExpr*>(&expr)) {
        return emit_array_get(*e);
    }
    if (auto* e = dynamic_cast<const ArraySetExpr*>(&expr)) {
        return emit_array_set(*e);
    }
    if (auto* e = dynamic_cast<const DispatchExpr*>(&expr)) {
        return emit_dispatch(*e);
    }
    if (auto* e = dynamic_cast<const StaticDispatchExpr*>(&expr)) {
        return emit_static_dispatch(*e);
    }

    throw std::runtime_error("codegen error: unsupported expression at line " +
                             std::to_string(expr.line_number));
}

std::string CodeGenerator::emit_binary(const BinaryExpr& expr) {
    std::string lhs = emit_expr(*expr.left);
    std::string rhs = emit_expr(*expr.right);

    switch (expr.op) {
        case BinOp::Add: {
            std::string r = next_reg("add");
            body_ir_ << "  " << r << " = add i32 " << lhs << ", " << rhs << "\n";
            return r;
        }
        case BinOp::Sub: {
            std::string r = next_reg("sub");
            body_ir_ << "  " << r << " = sub i32 " << lhs << ", " << rhs << "\n";
            return r;
        }
        case BinOp::Mul: {
            std::string r = next_reg("mul");
            body_ir_ << "  " << r << " = mul i32 " << lhs << ", " << rhs << "\n";
            return r;
        }
        case BinOp::Div: {
            std::string r = next_reg("div");
            body_ir_ << "  " << r << " = sdiv i32 " << lhs << ", " << rhs << "\n";
            return r;
        }
        case BinOp::Lt: {
            std::string c = next_reg("lt_c");
            std::string r = next_reg("lt");
            body_ir_ << "  " << c << " = icmp slt i32 " << lhs << ", " << rhs << "\n"
                     << "  " << r << " = zext i1 " << c << " to i32\n";
            return r;
        }
        case BinOp::Le: {
            std::string c = next_reg("le_c");
            std::string r = next_reg("le");
            body_ir_ << "  " << c << " = icmp sle i32 " << lhs << ", " << rhs << "\n"
                     << "  " << r << " = zext i1 " << c << " to i32\n";
            return r;
        }
        case BinOp::Eq: {
            std::string c = next_reg("eq_c");
            std::string r = next_reg("eq");
            body_ir_ << "  " << c << " = icmp eq i32 " << lhs << ", " << rhs << "\n"
                     << "  " << r << " = zext i1 " << c << " to i32\n";
            return r;
        }
    }
    return "0";
}

std::string CodeGenerator::emit_unary(const UnaryExpr& expr) {
    std::string val = emit_expr(*expr.expr);
    if (expr.op == UnaryOp::Neg) {
        std::string r = next_reg("neg");
        body_ir_ << "  " << r << " = sub i32 0, " << val << "\n";
        return r;
    }
    std::string r = next_reg("not");
    body_ir_ << "  " << r << " = xor i32 " << val << ", 1\n";
    return r;
}

std::string CodeGenerator::emit_if(const IfExpr& expr) {
    std::string res_slot = emit_entry_alloca("ifres");
    std::string cond_val = emit_expr(*expr.cond);
    std::string cond_i1  = next_reg("if_c");

    std::string lbl_then = next_label("if.then");
    std::string lbl_else = next_label("if.else");
    std::string lbl_end  = next_label("if.end");

    body_ir_ << "  " << cond_i1 << " = icmp ne i32 " << cond_val << ", 0\n"
             << "  br i1 " << cond_i1 << ", label %" << lbl_then << ", label %" << lbl_else << "\n";

    body_ir_ << lbl_then << ":\n";
    std::string then_val = emit_expr(*expr.then_branch);
    body_ir_ << "  store i32 " << then_val << ", ptr " << res_slot << "\n"
             << "  br label %" << lbl_end << "\n";

    body_ir_ << lbl_else << ":\n";
    std::string else_val = emit_expr(*expr.else_branch);
    body_ir_ << "  store i32 " << else_val << ", ptr " << res_slot << "\n"
             << "  br label %" << lbl_end << "\n";

    body_ir_ << lbl_end << ":\n";
    std::string final_val = next_reg("if_v");
    body_ir_ << "  " << final_val << " = load i32, ptr " << res_slot << "\n";
    return final_val;
}

std::string CodeGenerator::emit_while(const WhileExpr& expr) {
    std::string lbl_cond = next_label("while.cond");
    std::string lbl_body = next_label("while.body");
    std::string lbl_end  = next_label("while.end");

    body_ir_ << "  br label %" << lbl_cond << "\n"
             << lbl_cond << ":\n";
    std::string cond_val = emit_expr(*expr.cond);
    std::string cond_i1  = next_reg("wh_c");
    body_ir_ << "  " << cond_i1 << " = icmp ne i32 " << cond_val << ", 0\n"
             << "  br i1 " << cond_i1 << ", label %" << lbl_body << ", label %" << lbl_end << "\n";

    body_ir_ << lbl_body << ":\n";
    emit_expr(*expr.body);
    body_ir_ << "  br label %" << lbl_cond << "\n";

    body_ir_ << lbl_end << ":\n";
    return "0";
}

std::string CodeGenerator::emit_let(const LetExpr& expr) {
    std::string init_val = expr.init ? emit_expr(*expr.init) : "0";
    std::string slot = emit_entry_alloca("let_" + expr.name);
    body_ir_ << "  store i32 " << init_val << ", ptr " << slot << "\n";

    push_scope();
    bind_local(expr.name, slot);
    std::string body_val = emit_expr(*expr.body);
    pop_scope();

    return body_val;
}

std::string CodeGenerator::emit_new(const NewExpr& expr) {
    if (expr.type_name == "Int" || expr.type_name == "Bool" || expr.type_name == "String") {
        return "0";
    }
    if (expr.type_name == "SELF_TYPE") {
        std::string self_ptr = next_reg("st_ptr");
        std::string tag      = next_reg("st_tag");
        std::string obj      = next_reg("st_obj");
        body_ir_ << "  " << self_ptr << " = inttoptr i32 " << self_reg_ << " to ptr\n"
                 << "  " << tag << " = load i32, ptr " << self_ptr << "\n"
                 << "  " << obj << " = call i32 @__cool_new_by_tag(i32 " << tag << ")\n";
        return obj;
    }
    std::string obj = next_reg("new_" + expr.type_name);
    body_ir_ << "  " << obj << " = call i32 @" << expr.type_name << "_new()\n";
    return obj;
}

std::string CodeGenerator::emit_new_array(const NewArrayExpr& expr) {
    std::string n = emit_expr(*expr.size);

    std::string total_words = next_reg("arr_words");
    std::string bytes       = next_reg("arr_bytes");
    std::string addr        = next_reg("arr_addr");
    std::string base_ptr    = next_reg("arr_ptr");

    body_ir_ << "  " << total_words << " = add i32 " << n << ", 1\n"
             << "  " << bytes << " = mul i32 " << total_words << ", 4\n"
             << "  " << addr << " = call i32 @__cool_alloc(i32 " << bytes << ")\n"
             << "  " << base_ptr << " = inttoptr i32 " << addr << " to ptr\n"
             << "  store i32 " << n << ", ptr " << base_ptr << "\n";

    std::string idx_slot = emit_entry_alloca("arr_i");
    std::string lbl_cond = next_label("arr.init.cond");
    std::string lbl_body = next_label("arr.init.body");
    std::string lbl_end  = next_label("arr.init.end");

    body_ir_ << "  store i32 1, ptr " << idx_slot << "\n"
             << "  br label %" << lbl_cond << "\n"
             << lbl_cond << ":\n";

    std::string cur_i = next_reg("arr_idx");
    std::string cmp   = next_reg("arr_cmp");
    body_ir_ << "  " << cur_i << " = load i32, ptr " << idx_slot << "\n"
             << "  " << cmp << " = icmp sle i32 " << cur_i << ", " << n << "\n"
             << "  br i1 " << cmp << ", label %" << lbl_body << ", label %" << lbl_end << "\n";

    body_ir_ << lbl_body << ":\n";
    std::string elem_ptr = next_reg("arr_ep");
    std::string next_i   = next_reg("arr_inext");
    body_ir_ << "  " << elem_ptr << " = getelementptr i32, ptr " << base_ptr << ", i32 " << cur_i << "\n"
             << "  store i32 0, ptr " << elem_ptr << "\n"
             << "  " << next_i << " = add i32 " << cur_i << ", 1\n"
             << "  store i32 " << next_i << ", ptr " << idx_slot << "\n"
             << "  br label %" << lbl_cond << "\n";

    body_ir_ << lbl_end << ":\n";
    return addr;
}

std::string CodeGenerator::emit_array_get(const ArrayGetExpr& expr) {
    std::string arr_addr = emit_expr(*expr.array);
    std::string idx      = emit_expr(*expr.index);
    std::string slot_idx = next_reg("ag_idx");
    std::string base_ptr = next_reg("ag_ptr");
    std::string elem_ptr = next_reg("ag_ep");
    std::string val      = next_reg("ag_val");

    body_ir_ << "  " << slot_idx << " = add i32 " << idx << ", 1\n"
             << "  " << base_ptr << " = inttoptr i32 " << arr_addr << " to ptr\n"
             << "  " << elem_ptr << " = getelementptr i32, ptr " << base_ptr << ", i32 " << slot_idx << "\n"
             << "  " << val << " = load i32, ptr " << elem_ptr << "\n";
    return val;
}

std::string CodeGenerator::emit_array_set(const ArraySetExpr& expr) {
    std::string arr_addr = emit_expr(*expr.array);
    std::string idx      = emit_expr(*expr.index);
    std::string val      = emit_expr(*expr.value);
    std::string slot_idx = next_reg("as_idx");
    std::string base_ptr = next_reg("as_ptr");
    std::string elem_ptr = next_reg("as_ep");

    body_ir_ << "  " << slot_idx << " = add i32 " << idx << ", 1\n"
             << "  " << base_ptr << " = inttoptr i32 " << arr_addr << " to ptr\n"
             << "  " << elem_ptr << " = getelementptr i32, ptr " << base_ptr << ", i32 " << slot_idx << "\n"
             << "  store i32 " << val << ", ptr " << elem_ptr << "\n";
    return val;
}

// =============================================================================
// Dispatch (Built-in, Static, and Tag-Based Dynamic Dispatch)
// =============================================================================

std::string CodeGenerator::emit_direct_call(const std::string& def_class,
                                            const std::string& method_name,
                                            const std::string& recv,
                                            const std::vector<std::string>& arg_vals,
                                            const Expr* arg0_ast,
                                            int line) {
    // Built-in IO methods
    if (def_class == "IO") {
        if (method_name == "out_int" && arg_vals.size() == 1) {
            body_ir_ << "  call void @__cool_out_int(i32 " << arg_vals[0] << ")\n";
            return recv;
        }
        if (method_name == "in_int" && arg_vals.empty()) {
            std::string r = next_reg("in_int");
            body_ir_ << "  " << r << " = call i32 @__cool_in_int()\n";
            return r;
        }
        if (method_name == "out_string" && arg0_ast) {
            auto* str_lit = dynamic_cast<const StringExpr*>(arg0_ast);
            if (!str_lit) {
                throw std::runtime_error(
                    "codegen error: out_string requires a string literal at line " +
                    std::to_string(line));
            }
            for (char c : str_lit->val) {
                int code = static_cast<unsigned char>(c);
                body_ir_ << "  call void @__cool_out_char(i32 " << code << ")\n";
            }
            return recv;
        }
        throw std::runtime_error("codegen error: unsupported IO method '" + method_name +
                                 "' at line " + std::to_string(line));
    }

    // Built-in Object methods
    if (def_class == "Object") {
        if (method_name == "abort" && arg_vals.empty()) {
            body_ir_ << "  call void @__cool_abort()\n";
            return "0";
        }
        throw std::runtime_error("codegen error: unsupported Object method '" + method_name +
                                 "' at line " + std::to_string(line));
    }

    // User-defined method call: @DefClass_methodName(i32 %recv, i32 %a0, ...)
    std::string res = next_reg("call_" + method_name);
    body_ir_ << "  " << res << " = call i32 @" << def_class << "_" << method_name
             << "(i32 " << recv;
    for (const auto& av : arg_vals) {
        body_ir_ << ", i32 " << av;
    }
    body_ir_ << ")\n";
    return res;
}

std::string CodeGenerator::emit_dispatch(const DispatchExpr& expr) {
    // 1. Int[].length() -> load word 0
    if (expr.expr->computed_type == "Int[]" && expr.method_name == "length") {
        std::string arr_addr = emit_expr(*expr.expr);
        std::string base_ptr = next_reg("len_ptr");
        std::string len_val  = next_reg("len_val");
        body_ir_ << "  " << base_ptr << " = inttoptr i32 " << arr_addr << " to ptr\n"
                 << "  " << len_val << " = load i32, ptr " << base_ptr << "\n";
        return len_val;
    }

    // 2. COOL Section 13.4: evaluate arguments left-to-right, THEN receiver e0
    std::vector<std::string> arg_vals;
    arg_vals.reserve(expr.args.size());
    for (const auto& arg : expr.args) {
        arg_vals.push_back(emit_expr(*arg));
    }
    std::string recv = emit_expr(*expr.expr);

    const std::string static_cls =
        (expr.expr->computed_type == "SELF_TYPE") ? current_class_ : expr.expr->computed_type;
    const std::string base_impl = find_defining_class(static_cls, expr.method_name);
    const Expr* arg0_ast = expr.args.empty() ? nullptr : expr.args[0].get();

    // Find all concrete subclasses whose implementation differs from `base_impl`
    std::vector<std::pair<int, std::string>> overrides;
    for (const auto& cname : user_classes_) {
        if (!symtab_.is_subtype(cname, static_cls, current_class_)) continue;
        std::string impl = find_defining_class(cname, expr.method_name);
        if (impl != base_impl) {
            overrides.emplace_back(class_tags_.at(cname), std::move(impl));
        }
    }

    // Fast path: no subclass overrides this method -> direct call
    if (overrides.empty()) {
        return emit_direct_call(base_impl, expr.method_name, recv, arg_vals,
                                arg0_ast, expr.line_number);
    }

    // Polymorphic path: load class_tag from word 0 and dispatch via icmp eq + br i1 chain
    std::string res_slot = emit_entry_alloca("disp_" + expr.method_name);
    std::string obj_ptr  = next_reg("d_ptr");
    std::string tag_val  = next_reg("d_tag");
    std::string end_lbl  = next_label("disp.end");

    body_ir_ << "  " << obj_ptr << " = inttoptr i32 " << recv << " to ptr\n"
             << "  " << tag_val << " = load i32, ptr " << obj_ptr << "\n";

    for (const auto& [tag, impl_cls] : overrides) {
        std::string cmp      = next_reg("d_cmp");
        std::string hit_lbl  = next_label("disp.hit");
        std::string next_lbl = next_label("disp.next");

        body_ir_ << "  " << cmp << " = icmp eq i32 " << tag_val << ", " << tag << "\n"
                 << "  br i1 " << cmp << ", label %" << hit_lbl << ", label %" << next_lbl << "\n"
                 << hit_lbl << ":\n";

        std::string r = emit_direct_call(impl_cls, expr.method_name, recv, arg_vals,
                                         arg0_ast, expr.line_number);
        body_ir_ << "  store i32 " << r << ", ptr " << res_slot << "\n"
                 << "  br label %" << end_lbl << "\n"
                 << next_lbl << ":\n";
    }

    // Fallback: call base_impl (covers static_cls and any non-overriding subclasses)
    std::string base_r = emit_direct_call(base_impl, expr.method_name, recv, arg_vals,
                                          arg0_ast, expr.line_number);
    body_ir_ << "  store i32 " << base_r << ", ptr " << res_slot << "\n"
             << "  br label %" << end_lbl << "\n"
             << end_lbl << ":\n";

    std::string final_val = next_reg("disp_v");
    body_ir_ << "  " << final_val << " = load i32, ptr " << res_slot << "\n";
    return final_val;
}

std::string CodeGenerator::emit_static_dispatch(const StaticDispatchExpr& expr) {
    // Evaluate arguments left-to-right, THEN receiver e0
    std::vector<std::string> arg_vals;
    arg_vals.reserve(expr.args.size());
    for (const auto& arg : expr.args) {
        arg_vals.push_back(emit_expr(*arg));
    }
    std::string recv = emit_expr(*expr.expr);

    const std::string def_class = find_defining_class(expr.type_name, expr.method_name);
    const Expr* arg0_ast = expr.args.empty() ? nullptr : expr.args[0].get();

    return emit_direct_call(def_class, expr.method_name, recv, arg_vals,
                            arg0_ast, expr.line_number);
}