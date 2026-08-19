grammar Lang;

program: EXPORT? importDecl* (functionDecl | classDecl)* EOF;
importDecl: IMPORT IDENT SEMI;
classDecl: visibility? CLASS IDENT LBRACE (variableDecl SEMI | functionDecl)* RBRACE;
functionDecl: (FUNC | FUNCTION) IDENT COLON visibility? type LPAREN parameters? RPAREN block;
visibility: PUBLIC | PRIVATE | STATIC;
parameters: parameter (COMMA parameter)*;
parameter: IDENT COLON type;
type: (INT_T | FLOAT_T | STR_T | BOOL_T | BYTE_T | IDENT) (LBRACK INTEGER? RBRACK)?;
block: LBRACE statement* RBRACE;
statement: variableDecl SEMI | assignment SEMI | returnStmt SEMI | expr SEMI
         | ifStmt | loopStmt | whileStmt | switchStmt | BREAK SEMI | CONTINUE SEMI;
ifStmt: IF expr SEMI? block (ELIF expr SEMI? block)* (ELSE block)?;
loopStmt: LOOP block;
whileStmt: WHILE expr SEMI? block;
switchStmt: SWITCH LPAREN expr RPAREN LBRACE (CASE literal block)* (CASE DEFAULT block)? RBRACE;
variableDecl: VALUE IDENT COLON visibility? CONST? type (ASSIGN expr)?;
assignment: expr ASSIGN expr;
returnStmt: RETURN expr?;
expr: expr (STAR | SLASH | MOD) expr
    | expr (PLUS | MINUS) expr
    | expr (EQ | NE | LT | GT | LE | GE) expr
    | expr (AND | AMP | OR | PIPE) expr
    | MINUS expr
    | (NOT | BANG) expr
    | IDENT LPAREN arguments? RPAREN
    | expr LBRACK expr RBRACK
    | expr DOT IDENT LPAREN arguments? RPAREN
    | expr DOT IDENT
    | LBRACE arguments? RBRACE
    | IDENT
    | literal
    | LPAREN expr RPAREN;
arguments: expr (COMMA expr)*;
literal: INTEGER | FLOAT | STRING | TRUE | FALSE | BYTE;

FUNC:'func'; FUNCTION:'function'; CLASS:'class'; VALUE:'value'; RETURN:'return'; TRUE:'true'; FALSE:'false';
IMPORT:'import'; EXPORT:'export'; PUBLIC:'public'; PRIVATE:'private'; STATIC:'static'; CONST:'const';
IF:'if'; ELIF:'elif'; ELSE:'else'; LOOP:'loop'; WHILE:'while'; BREAK:'break'; CONTINUE:'continue';
SWITCH:'switch'; CASE:'case'; DEFAULT:'default';
INT_T:'int'; FLOAT_T:'float'; STR_T:'str'; BOOL_T:'bool'; BYTE_T:'byte';
PLUS:'+'; MINUS:'-'; STAR:'*'; MOD:'%'; SLASH:'/'; EQ:'=='; NE:'!=';
LE:'=<' | '<='; GE:'=>' | '>='; LT:'<'; GT:'>'; AND:'and'; OR:'or'; NOT:'not'; AMP:'&'; PIPE:'|'; BANG:'!'; ASSIGN:'=';
COLON:':'; COMMA:','; SEMI:';'; DOT:'.'; LPAREN:'('; RPAREN:')'; LBRACE:'{'; RBRACE:'}'; LBRACK:'['; RBRACK:']';
FLOAT: [0-9]+ '.' [0-9]+;
INTEGER: [0-9]+;
BYTE: '0b' [01]+;
STRING: '"' ('\\' . | ~["\\])* '"' | '\'' ('\\' . | ~['\\])* '\'';
IDENT: [a-zA-Z_] [a-zA-Z_0-9]*;
WS: [ \t\r\n]+ -> skip;
COMMENT: ('#' | '//') ~[\r\n]* -> skip;
