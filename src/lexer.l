%{
#include "driver.hpp"
#include <iostream>
#include <string>

namespace {
    int comment_depth = 0;
    std::string string_buf;
    bool string_error = false;
    constexpr size_t kMaxStrLen = 1024;
}
%}

%option noyywrap yylineno nounput noinput

%x COMMENT
%x STRING

%%

 /* --- Single-line comments --- */
"--".*                  { /* skip */ }

 /* --- Nested multi-line comments --- */
"(*"                    { comment_depth = 1; BEGIN(COMMENT); }
"*)"                    {
                            std::cerr << drv.filename << ":" << yylineno
                                      << ": lexical error: unmatched *)\n";
                            drv.has_error = true;
                        }

<COMMENT>"(*"           { ++comment_depth; }
<COMMENT>"*)"           {
                            if (--comment_depth == 0) BEGIN(INITIAL);
                        }
<COMMENT>\n             { /* yylineno increments automatically */ }
<COMMENT><<EOF>>        {
                            std::cerr << drv.filename << ":" << yylineno
                                      << ": lexical error: EOF in comment\n";
                            drv.has_error = true;
                            BEGIN(INITIAL);
                            return yy::parser::make_YYEOF();
                        }
<COMMENT>.              { /* consume comment char */ }

 /* --- String literals (COOL Manual Section 10.2) --- */
\"                      { string_buf.clear(); string_error = false; BEGIN(STRING); }

<STRING>\"              {
                            BEGIN(INITIAL);
                            if (!string_error) {
                                if (string_buf.size() > kMaxStrLen) {
                                    std::cerr << drv.filename << ":" << yylineno
                                              << ": lexical error: string constant too long\n";
                                    drv.has_error = true;
                                } else {
                                    return yy::parser::make_STR_CONST(string_buf);
                                }
                            }
                        }
<STRING>\n              {
                            std::cerr << drv.filename << ":" << yylineno
                                      << ": lexical error: unterminated string constant\n";
                            drv.has_error = true;
                            BEGIN(INITIAL);
                        }
<STRING><<EOF>>         {
                            std::cerr << drv.filename << ":" << yylineno
                                      << ": lexical error: EOF in string constant\n";
                            drv.has_error = true;
                            BEGIN(INITIAL);
                            return yy::parser::make_YYEOF();
                        }
<STRING>\0              {
                            std::cerr << drv.filename << ":" << yylineno
                                      << ": lexical error: string contains null character\n";
                            drv.has_error = true;
                            string_error = true;
                        }
<STRING>\\\0            {
                            std::cerr << drv.filename << ":" << yylineno
                                      << ": lexical error: string contains escaped null character\n";
                            drv.has_error = true;
                            string_error = true;
                        }
<STRING>\\\n            { string_buf.push_back('\n'); /* escaped newline */ }
<STRING>\\.             {
                            const char esc = yytext[1];
                            switch (esc) {
                                case '\0':
                                    std::cerr << drv.filename << ":" << yylineno
                                              << ": lexical error: string contains escaped null character\n";
                                    drv.has_error = true;
                                    string_error = true;
                                    break;
                                case 'b': string_buf.push_back('\b'); break;
                                case 't': string_buf.push_back('\t'); break;
                                case 'n': string_buf.push_back('\n'); break;
                                case 'f': string_buf.push_back('\f'); break;
                                default:  string_buf.push_back(esc);  break;
                            }
                        }
<STRING>\\              { /* lone backslash right before EOF; <<EOF>> rule handles it next */ }
<STRING>[^\\\"\n\0]+    { string_buf.append(yytext, yyleng); }

 /* --- Keywords (case-insensitive per COOL spec) --- */
(?i:class)              { return yy::parser::make_CLASS(); }
(?i:else)               { return yy::parser::make_ELSE(); }
(?i:fi)                 { return yy::parser::make_FI(); }
(?i:if)                 { return yy::parser::make_IF(); }
(?i:in)                 { return yy::parser::make_IN(); }
(?i:inherits)           { return yy::parser::make_INHERITS(); }
(?i:isvoid)             { return yy::parser::make_ISVOID(); }
(?i:let)                { return yy::parser::make_LET(); }
(?i:loop)               { return yy::parser::make_LOOP(); }
(?i:pool)               { return yy::parser::make_POOL(); }
(?i:then)               { return yy::parser::make_THEN(); }
(?i:while)              { return yy::parser::make_WHILE(); }
(?i:case)               { return yy::parser::make_CASE(); }
(?i:esac)               { return yy::parser::make_ESAC(); }
(?i:new)                { return yy::parser::make_NEW(); }
(?i:of)                 { return yy::parser::make_OF(); }
(?i:not)                { return yy::parser::make_NOT(); }

 /* --- Boolean constants (first letter MUST be lowercase) --- */
t(?i:rue)               { return yy::parser::make_BOOL_CONST(true); }
f(?i:alse)              { return yy::parser::make_BOOL_CONST(false); }

 /* --- Operators & Punctuation --- */
"<-"                    { return yy::parser::make_ASSIGN(); }
"=>"                    { return yy::parser::make_DARROW(); }
"<="                    { return yy::parser::make_LE(); }
"+"                     { return yy::parser::make_PLUS(); }
"-"                     { return yy::parser::make_MINUS(); }
"*"                     { return yy::parser::make_MULT(); }
"/"                     { return yy::parser::make_DIV(); }
"~"                     { return yy::parser::make_NEG(); }
"<"                     { return yy::parser::make_LT(); }
"="                     { return yy::parser::make_EQ(); }
"."                     { return yy::parser::make_DOT(); }
"@"                     { return yy::parser::make_AT(); }
","                     { return yy::parser::make_COMMA(); }
":"                     { return yy::parser::make_COLON(); }
";"                     { return yy::parser::make_SEMI(); }
"("                     { return yy::parser::make_LPAREN(); }
")"                     { return yy::parser::make_RPAREN(); }
"{"                     { return yy::parser::make_LBRACE(); }
"}"                     { return yy::parser::make_RBRACE(); }
"["                     { return yy::parser::make_LBRACKET(); }
"]"                     { return yy::parser::make_RBRACKET(); }

 /* --- Literals & Identifiers --- */
[0-9]+                  { return yy::parser::make_INT_CONST(std::stoi(yytext)); }
[A-Z][a-zA-Z0-9_]*      { return yy::parser::make_TYPEID(yytext); }
[a-z][a-zA-Z0-9_]*      { return yy::parser::make_OBJECTID(yytext); }

 /* --- Whitespace & Catch-all --- */
[ \t\f\r\v\n]+          { /* skip whitespace */ }
<<EOF>>                 { return yy::parser::make_YYEOF(); }
.                       {
                            std::cerr << drv.filename << ":" << yylineno
                                      << ": lexical error: invalid character '" << yytext << "'\n";
                            drv.has_error = true;
                        }

%%