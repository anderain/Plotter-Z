#ifndef _INTERPRETER_Z_PARSER_
#define _INTERPRETER_Z_PARSER_

#include "iz.h"

typedef enum {
    IZST_NONE = 0,
    IZST_ASSIGN,
    IZST_DIM,
    IZST_ARRAY,
    IZST_SET,
    IZST_GET,
    IZST_IF,
    IZST_ELSEIF,
    IZST_ELSE,
    IZST_ENDIF,
    IZST_WHILE,
    IZST_ENDWHILE,
    IZST_FOR,
    IZST_NEXT,
    IZST_SUB,
    IZST_ENDSUB,
    IZST_GOSUB,
    IZST_BREAK,
    IZST_RETURN,
    IZST_STOP,
    IZST_POINT,
    IZST_LINE,
    IZST_CLR
} IzStmtType;

typedef struct {
    char*       szName;
    FzAstNode*  pInit;
    char*       szInitSrc;
} IzDimItem;

typedef struct {
    IzStmtType  iType;
    int         iLine;

    char*       szName;
    char*       szName2;

    FzAstNode** ppExprs;
    char**      ppExprSrc;
    int         iExprCount;
    int         iExprCap;

    IzDimItem*  pDims;
    int         iDimCount;
    int         iDimCap;

    char**      ppNames;
    int         iNameCount;
    int         iNameCap;

    int         bHasStep;
} IzStmt;

BOOL IzParser_ParseLine(const char* szLine, int iLine, IzStmt* pStmt,
                        char* szError, int iErrorSize);
void IzStmt_Free(IzStmt* pStmt);

#endif
