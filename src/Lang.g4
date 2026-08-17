grammar Lang;

program: functionDecl* EOF;
functionDecl: FUNC IDENT COLON type LPAREN parameters? RPAREN block;
parameters: parameter (COMMA parameter)*;
parameter: IDENT COLON type;
type: INT_T | FLOAT_T | STR_T | BOOL_T | BYTE_T;
block: LBRACE statement* RBRACE;
statement: variableDecl SEMI | assignment SEMI | returnStmt SEMI | expr SEMI;
variableDecl: VALUE IDENT COLON type (ASSIGN expr)?;
assignment: IDENT ASSIGN expr;
returnStmt: RETURN expr?;
expr: expr (STAR | SLASH | MOD) expr
    | expr (PLUS | MINUS) expr
    | MINUS expr
    | IDENT LPAREN arguments? RPAREN
    | IDENT
    | literal
    | LPAREN expr RPAREN;
arguments: expr (COMMA expr)*;
literal: INTEGER | FLOAT | STRING | TRUE | FALSE | BYTE;

FUNC:'func'; VALUE:'value'; RETURN:'return'; TRUE:'true'; FALSE:'false';
INT_T:'int'; FLOAT_T:'float'; STR_T:'str'; BOOL_T:'bool'; BYTE_T:'byte';
PLUS:'+'; MINUS:'-'; STAR:'*'; MOD:'//'; SLASH:'/'; ASSIGN:'=';
COLON:':'; COMMA:','; SEMI:';'; LPAREN:'('; RPAREN:')'; LBRACE:'{'; RBRACE:'}';
FLOAT: [0-9]+ '.' [0-9]+;
INTEGER: [0-9]+;
BYTE: '0b' [01]+;
STRING: '"' ('\\' . | ~["\\])* '"';
IDENT: [a-zA-Z_] [a-zA-Z_0-9]*;
WS: [ \t\r\n]+ -> skip;
COMMENT: '#' ~[\r\n]* -> skip;
