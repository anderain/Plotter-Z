#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "iz-parser.h"

typedef struct {
    FzLineAnalyzer analyzer;
    FzToken        cur;
    BOOL           bHasCur;
    int            iLine;
    IzStmt*        pStmt;
    char*          szError;
    int            iErrorSize;
} IzParserCtx;

static void parserSetError(IzParserCtx* pCtx, const char* szMsg) {
    if (pCtx->szError != NULL && pCtx->iErrorSize > 0) {
        sprintf(pCtx->szError, "line %d: %s", pCtx->iLine, szMsg);
    }
}

static FzToken* parserPeek(IzParserCtx* pCtx) {
    if (!pCtx->bHasCur) {
        FzAnalyzer_NextToken(&pCtx->analyzer);
        pCtx->cur = pCtx->analyzer.token;
        pCtx->bHasCur = TRUE;
    }
    return &pCtx->cur;
}

static FzToken parserTake(IzParserCtx* pCtx) {
    FzToken t = *parserPeek(pCtx);
    pCtx->bHasCur = FALSE;
    return t;
}

static void parserUnpeek(IzParserCtx* pCtx) {
    if (pCtx->bHasCur) {
        FzAnalyzer_RewindToken(&pCtx->analyzer);
        pCtx->bHasCur = FALSE;
    }
}

static BOOL tokenIsIdent(const FzToken* pToken, const char* szName) {
    return pToken->iType == TOKEN_IDENTIFIER &&
           Utils_StringViewEqual(&pToken->svContent, szName);
}

static BOOL matchTokenType(IzParserCtx* pCtx, FzTokenType iType) {
    FzToken* pToken = parserPeek(pCtx);
    if (pToken->iType == iType) {
        parserTake(pCtx);
        return TRUE;
    }
    return FALSE;
}

static BOOL matchIdentifierWord(IzParserCtx* pCtx, const char* szName) {
    FzToken* pToken = parserPeek(pCtx);
    if (tokenIsIdent(pToken, szName)) {
        parserTake(pCtx);
        return TRUE;
    }
    return FALSE;
}

static BOOL matchOperator(IzParserCtx* pCtx, const char* szOp) {
    FzToken* pToken = parserPeek(pCtx);
    if (pToken->iType == TOKEN_OPERATOR &&
        Utils_StringViewEqual(&pToken->svContent, szOp)) {
        parserTake(pCtx);
        return TRUE;
    }
    return FALSE;
}

static BOOL expectIdentifier(IzParserCtx* pCtx, char** ppszName) {
    FzToken* pToken = parserPeek(pCtx);
    if (pToken->iType != TOKEN_IDENTIFIER) {
        parserSetError(pCtx, "expected identifier");
        return FALSE;
    }
    parserTake(pCtx);
    *ppszName = Utils_StringViewDump(&pToken->svContent);
    if (*ppszName == NULL) {
        parserSetError(pCtx, "out of memory");
        return FALSE;
    }
    return TRUE;
}

static BOOL expectParenLeft(IzParserCtx* pCtx) {
    if (!matchTokenType(pCtx, TOKEN_PAREN_L)) {
        parserSetError(pCtx, "expected '('");
        return FALSE;
    }
    return TRUE;
}

static BOOL expectParenRight(IzParserCtx* pCtx) {
    if (!matchTokenType(pCtx, TOKEN_PAREN_R)) {
        parserSetError(pCtx, "expected ')'");
        return FALSE;
    }
    return TRUE;
}

static BOOL expectOperator(IzParserCtx* pCtx, const char* szOp) {
    if (!matchOperator(pCtx, szOp)) {
        parserSetError(pCtx, "expected '='");
        return FALSE;
    }
    return TRUE;
}

static BOOL expectLineEnd(IzParserCtx* pCtx) {
    FzToken* pToken = parserPeek(pCtx);
    if (pToken->iType != TOKEN_LINE_END) {
        parserSetError(pCtx, "unexpected token at end of line");
        return FALSE;
    }
    parserTake(pCtx);
    return TRUE;
}

static BOOL stmtAddExpr(IzParserCtx* pCtx, FzAstNode* pAst, char* szSrc) {
    IzStmt* pStmt = pCtx->pStmt;
    if (pStmt->iExprCount >= pStmt->iExprCap) {
        int iNewCap = pStmt->iExprCap > 0 ? pStmt->iExprCap * 2 : 4;
        FzAstNode** ppNewExprs = (FzAstNode**)realloc(
            pStmt->ppExprs, sizeof(FzAstNode*) * iNewCap);
        char** ppNewSrc;
        if (ppNewExprs == NULL) {
            parserSetError(pCtx, "out of memory");
            return FALSE;
        }
        pStmt->ppExprs = ppNewExprs;
        ppNewSrc = (char**)realloc(pStmt->ppExprSrc, sizeof(char*) * iNewCap);
        if (ppNewSrc == NULL) {
            parserSetError(pCtx, "out of memory");
            return FALSE;
        }
        pStmt->ppExprSrc = ppNewSrc;
        pStmt->iExprCap = iNewCap;
    }
    pStmt->ppExprs[pStmt->iExprCount] = pAst;
    pStmt->ppExprSrc[pStmt->iExprCount] = szSrc;
    pStmt->iExprCount++;
    return TRUE;
}

static BOOL stmtAddName(IzParserCtx* pCtx, char* szName) {
    IzStmt* pStmt = pCtx->pStmt;
    if (pStmt->iNameCount >= pStmt->iNameCap) {
        int iNewCap = pStmt->iNameCap > 0 ? pStmt->iNameCap * 2 : 4;
        char** ppNew = (char**)realloc(pStmt->ppNames, sizeof(char*) * iNewCap);
        if (ppNew == NULL) {
            parserSetError(pCtx, "out of memory");
            return FALSE;
        }
        pStmt->ppNames = ppNew;
        pStmt->iNameCap = iNewCap;
    }
    pStmt->ppNames[pStmt->iNameCount++] = szName;
    return TRUE;
}

static BOOL stmtAddDim(IzParserCtx* pCtx, char* szName, FzAstNode* pInit, char* szSrc) {
    IzStmt* pStmt = pCtx->pStmt;
    if (pStmt->iDimCount >= pStmt->iDimCap) {
        int iNewCap = pStmt->iDimCap > 0 ? pStmt->iDimCap * 2 : 4;
        IzDimItem* pNew = (IzDimItem*)realloc(pStmt->pDims, sizeof(IzDimItem) * iNewCap);
        if (pNew == NULL) {
            parserSetError(pCtx, "out of memory");
            return FALSE;
        }
        pStmt->pDims = pNew;
        pStmt->iDimCap = iNewCap;
    }
    pStmt->pDims[pStmt->iDimCount].szName = szName;
    pStmt->pDims[pStmt->iDimCount].pInit = pInit;
    pStmt->pDims[pStmt->iDimCount].szInitSrc = szSrc;
    pStmt->iDimCount++;
    return TRUE;
}

/*
 * Parse one expression from the current analyzer position.  The expression
 * ends at line end, at a top-level comma when bStopComma is set, at a
 * top-level ')' when bStopParen is set, or before a top-level contextual
 * keyword szKw1/szKw2.
 */
static BOOL parseExpression(IzParserCtx* pCtx, BOOL bStopComma, BOOL bStopParen,
                            const char* szKw1, const char* szKw2,
                            FzAstNode** ppAst, char** ppszSrc) {
    FzLineAnalyzer ta;
    const char* pStart;
    const char* pEnd = NULL;
    int iDepth = 0;
    BOOL bSawToken = FALSE;
    int iLen;
    char* szBuf;
    FzAstNode* pAst;

    if (pCtx->bHasCur) {
        parserSetError(pCtx, "internal parser state error");
        return FALSE;
    }

    pStart = pCtx->analyzer.pCurrent;
    FzAnalyzer_Initialize(&ta, pStart);

    for (;;) {
        FzAnalyzer_NextToken(&ta);
        {
            FzToken* pToken = &ta.token;
            if (pToken->iType == TOKEN_LINE_END) {
                pEnd = pToken->svContent.pBegin;
                break;
            }
            if (pToken->iType == TOKEN_UNDEFINED || pToken->iType == TOKEN_ERR) {
                parserSetError(pCtx, "invalid character in expression");
                return FALSE;
            }
            if (pToken->iType == TOKEN_PAREN_L) {
                iDepth++;
                bSawToken = TRUE;
                continue;
            }
            if (pToken->iType == TOKEN_PAREN_R) {
                if (iDepth == 0) {
                    pEnd = pToken->svContent.pBegin;
                    break;
                }
                iDepth--;
                bSawToken = TRUE;
                continue;
            }
            if (pToken->iType == TOKEN_COMMA) {
                if (iDepth == 0 && bStopComma) {
                    pEnd = pToken->svContent.pBegin;
                    break;
                }
                bSawToken = TRUE;
                continue;
            }
            if (pToken->iType == TOKEN_IDENTIFIER && iDepth == 0) {
                if (szKw1 != NULL && Utils_StringViewEqual(&pToken->svContent, szKw1)) {
                    pEnd = pToken->svContent.pBegin;
                    break;
                }
                if (szKw2 != NULL && Utils_StringViewEqual(&pToken->svContent, szKw2)) {
                    pEnd = pToken->svContent.pBegin;
                    break;
                }
            }
            bSawToken = TRUE;
        }
    }

    (void)bStopParen;

    if (!bSawToken) {
        parserSetError(pCtx, "empty expression");
        return FALSE;
    }

    iLen = (int)(pEnd - pStart);
    szBuf = (char*)malloc(iLen + 1);
    if (szBuf == NULL) {
        parserSetError(pCtx, "out of memory");
        return FALSE;
    }
    memcpy(szBuf, pStart, iLen);
    szBuf[iLen] = '\0';

    pAst = FzParser_ParseExpression(szBuf);
    if (pAst == NULL) {
        free(szBuf);
        parserSetError(pCtx, "syntax error in expression");
        return FALSE;
    }

    pCtx->analyzer.pCurrent = pEnd;
    pCtx->bHasCur = FALSE;

    *ppAst = pAst;
    *ppszSrc = szBuf;
    return TRUE;
}

static BOOL parseAndAddExpr(IzParserCtx* pCtx, BOOL bStopComma, BOOL bStopParen,
                            const char* szKw1, const char* szKw2) {
    FzAstNode* pAst = NULL;
    char* szSrc = NULL;
    if (!parseExpression(pCtx, bStopComma, bStopParen, szKw1, szKw2, &pAst, &szSrc)) {
        return FALSE;
    }
    if (!stmtAddExpr(pCtx, pAst, szSrc)) {
        FzAstNode_Destroy(pAst);
        free(szSrc);
        return FALSE;
    }
    return TRUE;
}

static BOOL parseAssignment(IzParserCtx* pCtx, FzToken firstToken) {
    pCtx->pStmt->szName = Utils_StringViewDump(&firstToken.svContent);
    if (pCtx->pStmt->szName == NULL) {
        parserSetError(pCtx, "out of memory");
        return FALSE;
    }
    if (!expectOperator(pCtx, "=")) return FALSE;
    if (!parseAndAddExpr(pCtx, FALSE, FALSE, NULL, NULL)) return FALSE;
    return expectLineEnd(pCtx);
}

static BOOL parseDim(IzParserCtx* pCtx) {
    for (;;) {
        char* szName = NULL;
        FzAstNode* pInit = NULL;
        char* szInitSrc = NULL;
        if (!expectIdentifier(pCtx, &szName)) return FALSE;
        if (matchOperator(pCtx, "=")) {
            if (!parseExpression(pCtx, TRUE, FALSE, NULL, NULL, &pInit, &szInitSrc)) {
                free(szName);
                return FALSE;
            }
        }
        if (!stmtAddDim(pCtx, szName, pInit, szInitSrc)) {
            free(szName);
            if (pInit) FzAstNode_Destroy(pInit);
            free(szInitSrc);
            return FALSE;
        }
        if (matchTokenType(pCtx, TOKEN_COMMA)) {
            continue;
        }
        return expectLineEnd(pCtx);
    }
}

static BOOL parseArrayStmt(IzParserCtx* pCtx) {
    if (!expectIdentifier(pCtx, &pCtx->pStmt->szName)) return FALSE;
    if (!expectParenLeft(pCtx)) return FALSE;
    if (!parseAndAddExpr(pCtx, FALSE, TRUE, NULL, NULL)) return FALSE;
    if (!expectParenRight(pCtx)) return FALSE;
    return expectLineEnd(pCtx);
}

static BOOL parseSetStmt(IzParserCtx* pCtx) {
    if (!expectIdentifier(pCtx, &pCtx->pStmt->szName)) return FALSE;
    if (!expectParenLeft(pCtx)) return FALSE;
    if (!parseAndAddExpr(pCtx, FALSE, TRUE, NULL, NULL)) return FALSE;
    if (!expectParenRight(pCtx)) return FALSE;
    if (!expectOperator(pCtx, "=")) return FALSE;
    if (!parseAndAddExpr(pCtx, FALSE, FALSE, NULL, NULL)) return FALSE;
    return expectLineEnd(pCtx);
}

static BOOL parseGetStmt(IzParserCtx* pCtx) {
    if (!expectIdentifier(pCtx, &pCtx->pStmt->szName)) return FALSE;
    if (!expectOperator(pCtx, "=")) return FALSE;
    if (!expectIdentifier(pCtx, &pCtx->pStmt->szName2)) return FALSE;
    if (!expectParenLeft(pCtx)) return FALSE;
    if (!parseAndAddExpr(pCtx, FALSE, TRUE, NULL, NULL)) return FALSE;
    if (!expectParenRight(pCtx)) return FALSE;
    return expectLineEnd(pCtx);
}

static BOOL parseConditionStmt(IzParserCtx* pCtx) {
    if (!parseAndAddExpr(pCtx, FALSE, FALSE, NULL, NULL)) return FALSE;
    return expectLineEnd(pCtx);
}

static BOOL parseForStmt(IzParserCtx* pCtx) {
    if (!expectIdentifier(pCtx, &pCtx->pStmt->szName)) return FALSE;
    if (!expectOperator(pCtx, "=")) return FALSE;
    if (!parseAndAddExpr(pCtx, FALSE, FALSE, "to", NULL)) return FALSE;
    if (!matchIdentifierWord(pCtx, "to")) {
        parserSetError(pCtx, "expected 'to'");
        return FALSE;
    }
    if (!parseAndAddExpr(pCtx, FALSE, FALSE, "step", NULL)) return FALSE;
    if (matchIdentifierWord(pCtx, "step")) {
        pCtx->pStmt->bHasStep = 1;
        if (!parseAndAddExpr(pCtx, FALSE, FALSE, NULL, NULL)) return FALSE;
    }
    return expectLineEnd(pCtx);
}

static BOOL parseNextStmt(IzParserCtx* pCtx) {
    if (!expectIdentifier(pCtx, &pCtx->pStmt->szName)) return FALSE;
    return expectLineEnd(pCtx);
}

static BOOL parseSubStmt(IzParserCtx* pCtx) {
    FzToken* pToken;
    if (!expectIdentifier(pCtx, &pCtx->pStmt->szName)) return FALSE;
    pToken = parserPeek(pCtx);
    if (pToken->iType == TOKEN_PAREN_L) {
        parserTake(pCtx);
        pToken = parserPeek(pCtx);
        if (pToken->iType == TOKEN_PAREN_R) {
            parserTake(pCtx);
        } else {
            for (;;) {
                char* szParam = NULL;
                if (!expectIdentifier(pCtx, &szParam)) return FALSE;
                if (!stmtAddName(pCtx, szParam)) {
                    free(szParam);
                    return FALSE;
                }
                if (matchTokenType(pCtx, TOKEN_COMMA)) {
                    continue;
                }
                if (!expectParenRight(pCtx)) return FALSE;
                break;
            }
        }
    }
    return expectLineEnd(pCtx);
}

static BOOL parseGosubStmt(IzParserCtx* pCtx) {
    FzToken* pToken;
    if (!expectIdentifier(pCtx, &pCtx->pStmt->szName)) return FALSE;
    pToken = parserPeek(pCtx);
    if (pToken->iType == TOKEN_PAREN_L) {
        parserTake(pCtx);
        pToken = parserPeek(pCtx);
        if (pToken->iType == TOKEN_PAREN_R) {
            parserTake(pCtx);
        } else {
            parserUnpeek(pCtx);
            for (;;) {
                if (!parseAndAddExpr(pCtx, TRUE, TRUE, NULL, NULL)) return FALSE;
                if (matchTokenType(pCtx, TOKEN_COMMA)) {
                    continue;
                }
                if (!expectParenRight(pCtx)) return FALSE;
                break;
            }
        }
    }
    return expectLineEnd(pCtx);
}

static BOOL parsePlotArgs(IzParserCtx* pCtx, int iExpectedCount) {
    for (;;) {
        if (!parseAndAddExpr(pCtx, TRUE, FALSE, NULL, NULL)) return FALSE;
        if (matchTokenType(pCtx, TOKEN_COMMA)) {
            continue;
        }
        break;
    }
    if (pCtx->pStmt->iExprCount != iExpectedCount) {
        parserSetError(pCtx, "wrong number of arguments");
        return FALSE;
    }
    return expectLineEnd(pCtx);
}

typedef struct {
    const char* szKeyword;
    IzStmtType  iType;
} IzKeywordEntry;

static const IzKeywordEntry g_Keywords[] = {
    { "if",       IZST_IF       },
    { "elseif",   IZST_ELSEIF   },
    { "else",     IZST_ELSE     },
    { "endif",    IZST_ENDIF    },
    { "while",    IZST_WHILE    },
    { "endwhile", IZST_ENDWHILE },
    { "for",      IZST_FOR      },
    { "next",     IZST_NEXT     },
    { "sub",      IZST_SUB      },
    { "endsub",   IZST_ENDSUB   },
    { "gosub",    IZST_GOSUB    },
    { "dim",      IZST_DIM      },
    { "array",    IZST_ARRAY    },
    { "set",      IZST_SET      },
    { "get",      IZST_GET      },
    { "point",    IZST_POINT    },
    { "line",     IZST_LINE     },
    { "clr",      IZST_CLR      },
    { "break",    IZST_BREAK    },
    { "return",   IZST_RETURN   },
    { "stop",     IZST_STOP     }
};

static int lookupKeyword(const StringView* psvName) {
    int i;
    int iCount = (int)(sizeof(g_Keywords) / sizeof(g_Keywords[0]));
    for (i = 0; i < iCount; ++i) {
        if (Utils_StringViewEqual(psvName, g_Keywords[i].szKeyword)) {
            return (int)g_Keywords[i].iType;
        }
    }
    return 0;
}

BOOL IzParser_ParseLine(const char* szLine, int iLine, IzStmt* pStmt,
                        char* szError, int iErrorSize) {
    IzParserCtx ctx;
    FzToken* pToken;
    FzToken firstToken;
    int iKeywordType;

    memset(pStmt, 0, sizeof(IzStmt));
    pStmt->iLine = iLine;

    memset(&ctx, 0, sizeof(ctx));
    ctx.iLine = iLine;
    ctx.pStmt = pStmt;
    ctx.szError = szError;
    ctx.iErrorSize = iErrorSize;
    if (szError != NULL && iErrorSize > 0) szError[0] = '\0';

    FzAnalyzer_Initialize(&ctx.analyzer, szLine);
    pToken = parserPeek(&ctx);
    if (pToken->iType == TOKEN_LINE_END) {
        parserTake(&ctx);
        pStmt->iType = IZST_NONE;
        return TRUE;
    }
    if (pToken->iType != TOKEN_IDENTIFIER) {
        parserSetError(&ctx, "expected statement");
        return FALSE;
    }

    iKeywordType = lookupKeyword(&pToken->svContent);
    if (iKeywordType != 0) {
        parserTake(&ctx);
        pStmt->iType = (IzStmtType)iKeywordType;
    } else {
        firstToken = parserTake(&ctx);
        pStmt->iType = IZST_ASSIGN;
        return parseAssignment(&ctx, firstToken);
    }

    switch (pStmt->iType) {
        case IZST_DIM:
            return parseDim(&ctx);
        case IZST_ARRAY:
            return parseArrayStmt(&ctx);
        case IZST_SET:
            return parseSetStmt(&ctx);
        case IZST_GET:
            return parseGetStmt(&ctx);
        case IZST_IF:
        case IZST_ELSEIF:
        case IZST_WHILE:
            return parseConditionStmt(&ctx);
        case IZST_FOR:
            return parseForStmt(&ctx);
        case IZST_NEXT:
            return parseNextStmt(&ctx);
        case IZST_SUB:
            return parseSubStmt(&ctx);
        case IZST_GOSUB:
            return parseGosubStmt(&ctx);
        case IZST_POINT:
            return parsePlotArgs(&ctx, 3);
        case IZST_LINE:
            return parsePlotArgs(&ctx, 5);
        case IZST_ELSE:
        case IZST_ENDIF:
        case IZST_ENDWHILE:
        case IZST_ENDSUB:
        case IZST_BREAK:
        case IZST_RETURN:
        case IZST_STOP:
        case IZST_CLR:
            return expectLineEnd(&ctx);
        default:
            break;
    }

    parserSetError(&ctx, "unsupported statement");
    return FALSE;
}

void IzStmt_Free(IzStmt* pStmt) {
    int i;
    if (pStmt == NULL) return;
    if (pStmt->szName) free(pStmt->szName);
    if (pStmt->szName2) free(pStmt->szName2);
    for (i = 0; i < pStmt->iExprCount; ++i) {
        if (pStmt->ppExprs) FzAstNode_Destroy(pStmt->ppExprs[i]);
        if (pStmt->ppExprSrc) free(pStmt->ppExprSrc[i]);
    }
    if (pStmt->ppExprs) free(pStmt->ppExprs);
    if (pStmt->ppExprSrc) free(pStmt->ppExprSrc);
    for (i = 0; i < pStmt->iDimCount; ++i) {
        if (pStmt->pDims[i].szName) free(pStmt->pDims[i].szName);
        if (pStmt->pDims[i].pInit) FzAstNode_Destroy(pStmt->pDims[i].pInit);
        if (pStmt->pDims[i].szInitSrc) free(pStmt->pDims[i].szInitSrc);
    }
    if (pStmt->pDims) free(pStmt->pDims);
    for (i = 0; i < pStmt->iNameCount; ++i) {
        if (pStmt->ppNames) free(pStmt->ppNames[i]);
    }
    if (pStmt->ppNames) free(pStmt->ppNames);
    memset(pStmt, 0, sizeof(IzStmt));
}
