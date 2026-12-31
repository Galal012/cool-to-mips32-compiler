%require "3.8"
%language "c++"

%define api.token.raw
%define api.token.constructor
%define api.value.type variant
%define parse.assert
%define parse.error detailed

%code requires {
    #include "ast.hpp"
    #include <memory>
    #include <string>
    #include <vector>
    struct Driver;
}

%param { Driver& drv }

%code {
    #include "driver.hpp"
    #include <iostream>

    extern int yylineno;

    template <typename T, typename... Args>
    std::unique_ptr<T> make_node(int line, Args&&... args) {
        auto node = std::make_unique<T>(std::forward<Args>(args)...);
        node->line_number = line;
        return node;
    }
}

/* --- Typed Tokens --- */
%token <std::string> TYPEID OBJECTID STR_CONST
%token <int> INT_CONST
%token <bool> BOOL_CONST

/* --- Keywords --- */
%token CLASS INHERITS
%token IF THEN ELSE FI
%token WHILE LOOP POOL
%token LET IN
%token CASE OF ESAC
%token NEW ISVOID NOT

/* --- Operators & Punctuation --- */
%token ASSIGN DARROW LE LT EQ
%token PLUS MINUS MULT DIV NEG
%token DOT AT COMMA COLON SEMI
%token LPAREN RPAREN LBRACE RBRACE LBRACKET RBRACKET

/* --- Precedence & Associativity (Lowest to Highest) --- */
%precedence LET_PREC
%precedence NEW_PREC
%right ASSIGN
%precedence NOT
%nonassoc LE LT EQ
%left PLUS MINUS
%left MULT DIV
%precedence ISVOID
%precedence NEG
%precedence AT
%precedence DOT LBRACKET

/* --- Non-Terminal Type Bindings --- */
%nterm <std::vector<ClassDeclPtr>> class_list
%nterm <ClassDeclPtr> class_decl
%nterm <std::vector<FeaturePtr>> feature_list
%nterm <FeaturePtr> feature
%nterm <Formal> formal
%nterm <std::vector<Formal>> formal_list formal_list_opt
%nterm <std::string> type_name
%nterm <ExprPtr> expr let_expr
%nterm <ArrayAccess> array_access
%nterm <std::vector<ExprPtr>> expr_list expr_list_opt expr_block
%nterm <CaseBranch> case_branch
%nterm <std::vector<CaseBranch>> case_list

%%

/* 1. Program */
program:
    class_list YYEOF {
        drv.root = make_node<Program>(yylineno, std::move($1));
    }
    ;

/* 2. Class List */
class_list:
    class_decl {
        $$ = std::vector<ClassDeclPtr>();
        $$.push_back(std::move($1));
    }
    | class_list class_decl {
        $$ = std::move($1);
        $$.push_back(std::move($2));
    }
    ;

/* 3. Class Declaration */
class_decl:
    CLASS TYPEID LBRACE feature_list RBRACE SEMI {
        $$ = make_node<ClassDecl>(yylineno, $2, "Object", std::move($4));
    }
    | CLASS TYPEID INHERITS TYPEID LBRACE feature_list RBRACE SEMI {
        $$ = make_node<ClassDecl>(yylineno, $2, $4, std::move($6));
    }
    ;

/* 4. Type Name (Scalar or 1D Array) */
type_name:
    TYPEID {
        $$ = std::move($1);
    }
    | TYPEID LBRACKET RBRACKET {
        $$ = $1 + "[]";
    }
    ;

/* 5. Feature List & Features */
feature_list:
    /* empty */ {
        $$ = std::vector<FeaturePtr>();
    }
    | feature_list feature {
        $$ = std::move($1);
        $$.push_back(std::move($2));
    }
    ;

feature:
    OBJECTID COLON type_name SEMI {
        $$ = make_node<Attribute>(yylineno, $1, $3, nullptr);
    }
    | OBJECTID COLON type_name ASSIGN expr SEMI {
        $$ = make_node<Attribute>(yylineno, $1, $3, std::move($5));
    }
    | OBJECTID LPAREN formal_list_opt RPAREN COLON type_name LBRACE expr RBRACE SEMI {
        $$ = make_node<Method>(yylineno, $1, std::move($3), $6, std::move($8));
    }
    ;

/* 6. Formals */
formal:
    OBJECTID COLON type_name {
        $$ = Formal($1, $3, yylineno);
    }
    ;

formal_list:
    formal {
        $$ = std::vector<Formal>();
        $$.push_back(std::move($1));
    }
    | formal_list COMMA formal {
        $$ = std::move($1);
        $$.push_back(std::move($3));
    }
    ;

formal_list_opt:
    /* empty */ {
        $$ = std::vector<Formal>();
    }
    | formal_list {
        $$ = std::move($1);
    }
    ;

/* 7. Expression Helpers */
expr_list:
    expr {
        $$ = std::vector<ExprPtr>();
        $$.push_back(std::move($1));
    }
    | expr_list COMMA expr {
        $$ = std::move($1);
        $$.push_back(std::move($3));
    }
    ;

expr_list_opt:
    /* empty */ {
        $$ = std::vector<ExprPtr>();
    }
    | expr_list {
        $$ = std::move($1);
    }
    ;

expr_block:
    expr SEMI {
        $$ = std::vector<ExprPtr>();
        $$.push_back(std::move($1));
    }
    | expr_block expr SEMI {
        $$ = std::move($1);
        $$.push_back(std::move($2));
    }
    ;

case_branch:
    OBJECTID COLON type_name DARROW expr SEMI {
        $$ = CaseBranch($1, $3, std::move($5), yylineno);
    }
    ;

case_list:
    case_branch {
        $$ = std::vector<CaseBranch>();
        $$.push_back(std::move($1));
    }
    | case_list case_branch {
        $$ = std::move($1);
        $$.push_back(std::move($2));
    }
    ;

/* Right-recursive let desugaring; %prec LET_PREC extends body as far right as possible */
let_expr:
    OBJECTID COLON type_name IN expr %prec LET_PREC {
        $$ = make_node<LetExpr>(yylineno, $1, $3, nullptr, std::move($5));
    }
    | OBJECTID COLON type_name ASSIGN expr IN expr %prec LET_PREC {
        $$ = make_node<LetExpr>(yylineno, $1, $3, std::move($5), std::move($7));
    }
    | OBJECTID COLON type_name COMMA let_expr {
        $$ = make_node<LetExpr>(yylineno, $1, $3, nullptr, std::move($5));
    }
    | OBJECTID COLON type_name ASSIGN expr COMMA let_expr {
        $$ = make_node<LetExpr>(yylineno, $1, $3, std::move($5), std::move($7));
    }
    ;

/* Factored array indexing to prevent shift/reduce conflict with `<-` */
array_access:
    expr LBRACKET expr RBRACKET {
        $$ = ArrayAccess(std::move($1), std::move($3), yylineno);
    }
    ;

/* 8. Core Expressions */
expr:
    OBJECTID ASSIGN expr {
        $$ = make_node<AssignExpr>(yylineno, $1, std::move($3));
    }
    | array_access {
        $$ = make_node<ArrayGetExpr>($1.line_number, std::move($1.array), std::move($1.index));
    }
    | array_access ASSIGN expr {
        $$ = make_node<ArraySetExpr>($1.line_number, std::move($1.array), std::move($1.index), std::move($3));
    }
    | expr DOT OBJECTID LPAREN expr_list_opt RPAREN {
        $$ = make_node<DispatchExpr>(yylineno, std::move($1), $3, std::move($5));
    }
    | expr AT TYPEID DOT OBJECTID LPAREN expr_list_opt RPAREN {
        $$ = make_node<StaticDispatchExpr>(yylineno, std::move($1), $3, $5, std::move($7));
    }
    | OBJECTID LPAREN expr_list_opt RPAREN {
        $$ = make_node<DispatchExpr>(
            yylineno,
            make_node<ObjectExpr>(yylineno, "self"),
            $1,
            std::move($3)
        );
    }
    | IF expr THEN expr ELSE expr FI {
        $$ = make_node<IfExpr>(yylineno, std::move($2), std::move($4), std::move($6));
    }
    | WHILE expr LOOP expr POOL {
        $$ = make_node<WhileExpr>(yylineno, std::move($2), std::move($4));
    }
    | LBRACE expr_block RBRACE {
        $$ = make_node<BlockExpr>(yylineno, std::move($2));
    }
    | LET let_expr {
        $$ = std::move($2);
    }
    | CASE expr OF case_list ESAC {
        $$ = make_node<CaseExpr>(yylineno, std::move($2), std::move($4));
    }
    | NEW TYPEID %prec NEW_PREC {
        $$ = make_node<NewExpr>(yylineno, $2);
    }
    | NEW TYPEID LBRACKET expr RBRACKET {
        $$ = make_node<NewArrayExpr>(yylineno, $2, std::move($4));
    }
    | ISVOID expr {
        $$ = make_node<IsVoidExpr>(yylineno, std::move($2));
    }
    | expr PLUS expr {
        $$ = make_node<BinaryExpr>(yylineno, BinOp::Add, std::move($1), std::move($3));
    }
    | expr MINUS expr {
        $$ = make_node<BinaryExpr>(yylineno, BinOp::Sub, std::move($1), std::move($3));
    }
    | expr MULT expr {
        $$ = make_node<BinaryExpr>(yylineno, BinOp::Mul, std::move($1), std::move($3));
    }
    | expr DIV expr {
        $$ = make_node<BinaryExpr>(yylineno, BinOp::Div, std::move($1), std::move($3));
    }
    | NEG expr {
        $$ = make_node<UnaryExpr>(yylineno, UnaryOp::Neg, std::move($2));
    }
    | expr LT expr {
        $$ = make_node<BinaryExpr>(yylineno, BinOp::Lt, std::move($1), std::move($3));
    }
    | expr LE expr {
        $$ = make_node<BinaryExpr>(yylineno, BinOp::Le, std::move($1), std::move($3));
    }
    | expr EQ expr {
        $$ = make_node<BinaryExpr>(yylineno, BinOp::Eq, std::move($1), std::move($3));
    }
    | NOT expr {
        $$ = make_node<UnaryExpr>(yylineno, UnaryOp::Not, std::move($2));
    }
    | LPAREN expr RPAREN {
        $$ = std::move($2);
    }
    | OBJECTID {
        $$ = make_node<ObjectExpr>(yylineno, $1);
    }
    | INT_CONST {
        $$ = make_node<IntExpr>(yylineno, $1);
    }
    | STR_CONST {
        $$ = make_node<StringExpr>(yylineno, $1);
    }
    | BOOL_CONST {
        $$ = make_node<BoolExpr>(yylineno, $1);
    }
    ;

%%

void yy::parser::error(const std::string& msg) {
    std::cerr << drv.filename << ":" << yylineno << ": syntax error: " << msg << '\n';
    drv.has_error = true;
}