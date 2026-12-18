#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "iz.h"
#include "iz-parser.h"

#define IZ_SYM_VAR_GLOBAL   1
#define IZ_SYM_VAR_LOCAL    2
#define IZ_SYM_ARRAY        3
#define IZ_SYM_SUB          4

#define IZ_CTRL_IF          1
#define IZ_CTRL_WHILE       2
#define IZ_CTRL_FOR         3
#define IZ_CTRL_SUB         4

#define IZ_CB_IF            1
#define IZ_CB_WHILE         2
#define IZ_CB_FOR           3

typedef struct {
    char* szName;
    int   iKind;
    int   iSlot;
    int   iSubIndex;
    int   iDeclLine;
    int   iParamCount;
} IzSymbol;

typedef struct {
    int iSymIndex;
    int iParamCount;
    int iLocalCount;
    int iDeclLine;
    int iEntryPc;
    int iSkipJumpPc;
} IzSub;

typedef struct {
    int   iType;
    int   iLine;
    int   bSeenElse;
    char* szForVar;
} IzCtrlEntry;

typedef struct {
    int* pItems;
    int  iCount;
    int  iCap;
} IzIntList;

typedef struct {
    int iIndex;
    int iSubIndex;
} IzPendingCall;

typedef struct {
    int iType;
    int iLine;
    int bSeenElse;
    IzIntList falseJumps;
    IzIntList endJumps;
    int iLoopPc;
    int iExitJump;
    IzIntList breakJumps;
    int iTestPc;
    int iForVarSlot;
} IzCodeBlock;

typedef struct {
    IzSymbol*       pSymbols;
    int             iSymbolCount;
    int             iSymbolCap;

    IzSub*          pSubs;
    int             iSubCount;
    int             iSubCap;

    IzCtrlEntry*    pCtrl;
    int             iCtrlCount;
    int             iCtrlCap;

    int             iNumGlobal;
    int             iNumMaxLocal;
    int             iArrayCount;
    int             iCurrentSub;

    /* Pass 2 state */
    IzInstruction*  pIz;
    int             iIzCount;
    int             iIzCap;

    EzInstruction*  pEz;
    int             iEzCount;
    int             iEzCap;
    int             iEzStackSize;

    EzMachine*      pEzComp;
    char**          ppGenNames;
    int             iTotalSlots;

    IzCodeBlock*    pBlocks;
    int             iBlockCount;
    int             iBlockCap;

    IzPendingCall*  pPendingCalls;
    int             iPendingCount;
    int             iPendingCap;

    char**          ppGlobalNames;
    int             iGlobalNameCount;
    char**          ppArrayNames;
    int             iArrayNameCount;

    char*           szError;
    int             iErrorSize;
} IzCompiler;

static void compSetError(IzCompiler* pComp, const char* szKind, int iLine, const char* szDetail) {
    if (pComp->szError != NULL && pComp->iErrorSize > 0) {
        if (iLine > 0) {
            sprintf(pComp->szError, "%s line %d: %s", szKind, iLine, szDetail);
        } else {
            sprintf(pComp->szError, "%s: %s", szKind, szDetail);
        }
    }
}

static void compSetErrorName(IzCompiler* pComp, const char* szKind, int iLine,
                             const char* szDetail, const char* szName) {
    char szBuf[200];
    if (szName != NULL) {
        sprintf(szBuf, "%s '%s'", szDetail, szName);
    } else {
        sprintf(szBuf, "%s", szDetail);
    }
    compSetError(pComp, szKind, iLine, szBuf);
}

static void intListFree(IzIntList* pList) {
    if (pList->pItems) free(pList->pItems);
    pList->pItems = NULL;
    pList->iCount = 0;
    pList->iCap = 0;
}

static BOOL intListAdd(IzIntList* pList, int iValue) {
    if (pList->iCount >= pList->iCap) {
        int iNewCap = pList->iCap > 0 ? pList->iCap * 2 : 4;
        int* pNew = (int*)realloc(pList->pItems, sizeof(int) * iNewCap);
        if (pNew == NULL) return FALSE;
        pList->pItems = pNew;
        pList->iCap = iNewCap;
    }
    pList->pItems[pList->iCount++] = iValue;
    return TRUE;
}

/*================================================
 * Symbols
 *------------------------------------------------
 *================================================*/

static int findSymbolIndex(IzCompiler* pComp, const char* szName) {
    int i;
    for (i = 0; i < pComp->iSymbolCount; ++i) {
        if (Utils_IsStringEqual(pComp->pSymbols[i].szName, szName)) {
            return i;
        }
    }
    return -1;
}

static int findSymbolByView(IzCompiler* pComp, const StringView* psvName) {
    int i;
    for (i = 0; i < pComp->iSymbolCount; ++i) {
        if (Utils_StringViewEqual(psvName, pComp->pSymbols[i].szName)) {
            return i;
        }
    }
    return -1;
}

static int addSymbol(IzCompiler* pComp, char* szName, int iKind, int iSlot,
                     int iSubIndex, int iDeclLine, int* pIndex) {
    if (findSymbolIndex(pComp, szName) >= 0) {
        compSetErrorName(pComp, "SEMANTIC", iDeclLine, "duplicate name", szName);
        return FALSE;
    }
    if (pComp->iSymbolCount >= pComp->iSymbolCap) {
        int iNewCap = pComp->iSymbolCap > 0 ? pComp->iSymbolCap * 2 : 16;
        IzSymbol* pNew = (IzSymbol*)realloc(pComp->pSymbols, sizeof(IzSymbol) * iNewCap);
        if (pNew == NULL) {
            compSetError(pComp, "SEMANTIC", iDeclLine, "out of memory");
            return FALSE;
        }
        pComp->pSymbols = pNew;
        pComp->iSymbolCap = iNewCap;
    }
    pComp->pSymbols[pComp->iSymbolCount].szName = szName;
    pComp->pSymbols[pComp->iSymbolCount].iKind = iKind;
    pComp->pSymbols[pComp->iSymbolCount].iSlot = iSlot;
    pComp->pSymbols[pComp->iSymbolCount].iSubIndex = iSubIndex;
    pComp->pSymbols[pComp->iSymbolCount].iDeclLine = iDeclLine;
    pComp->pSymbols[pComp->iSymbolCount].iParamCount = 0;
    if (pIndex) *pIndex = pComp->iSymbolCount;
    pComp->iSymbolCount++;
    return TRUE;
}

static int addSub(IzCompiler* pComp, int iSymIndex, int iParamCount, int iDeclLine) {
    if (pComp->iSubCount >= pComp->iSubCap) {
        int iNewCap = pComp->iSubCap > 0 ? pComp->iSubCap * 2 : 8;
        IzSub* pNew = (IzSub*)realloc(pComp->pSubs, sizeof(IzSub) * iNewCap);
        if (pNew == NULL) {
            compSetError(pComp, "SEMANTIC", iDeclLine, "out of memory");
            return -1;
        }
        pComp->pSubs = pNew;
        pComp->iSubCap = iNewCap;
    }
    pComp->pSubs[pComp->iSubCount].iSymIndex = iSymIndex;
    pComp->pSubs[pComp->iSubCount].iParamCount = iParamCount;
    pComp->pSubs[pComp->iSubCount].iLocalCount = 0;
    pComp->pSubs[pComp->iSubCount].iDeclLine = iDeclLine;
    pComp->pSubs[pComp->iSubCount].iEntryPc = -1;
    pComp->pSubs[pComp->iSubCount].iSkipJumpPc = -1;
    return pComp->iSubCount++;
}

static void ctrlPush(IzCompiler* pComp, int iType, int iLine, const char* szForVar) {
    if (pComp->iCtrlCount >= pComp->iCtrlCap) {
        int iNewCap = pComp->iCtrlCap > 0 ? pComp->iCtrlCap * 2 : 16;
        IzCtrlEntry* pNew = (IzCtrlEntry*)realloc(pComp->pCtrl, sizeof(IzCtrlEntry) * iNewCap);
        if (pNew == NULL) return;
        pComp->pCtrl = pNew;
        pComp->iCtrlCap = iNewCap;
    }
    pComp->pCtrl[pComp->iCtrlCount].iType = iType;
    pComp->pCtrl[pComp->iCtrlCount].iLine = iLine;
    pComp->pCtrl[pComp->iCtrlCount].bSeenElse = 0;
    pComp->pCtrl[pComp->iCtrlCount].szForVar = szForVar ? Utils_StringDump(szForVar) : NULL;
    pComp->iCtrlCount++;
}

static void ctrlPop(IzCompiler* pComp) {
    if (pComp->iCtrlCount <= 0) return;
    pComp->iCtrlCount--;
    if (pComp->pCtrl[pComp->iCtrlCount].szForVar) {
        free(pComp->pCtrl[pComp->iCtrlCount].szForVar);
        pComp->pCtrl[pComp->iCtrlCount].szForVar = NULL;
    }
}

static BOOL insideLoop(IzCompiler* pComp) {
    int i;
    for (i = pComp->iCtrlCount - 1; i >= 0; --i) {
        int iType = pComp->pCtrl[i].iType;
        if (iType == IZ_CTRL_IF) continue;
        if (iType == IZ_CTRL_WHILE || iType == IZ_CTRL_FOR) return TRUE;
        if (iType == IZ_CTRL_SUB) return FALSE;
    }
    return FALSE;
}

/*================================================
 * Pass 1
 *------------------------------------------------
 *================================================*/

static BOOL pass1Statement(IzCompiler* pComp, IzStmt* pStmt) {
    int i;
    switch (pStmt->iType) {
        case IZST_NONE:
            return TRUE;

        case IZST_DIM:
            for (i = 0; i < pStmt->iDimCount; ++i) {
                char* szName = Utils_StringDump(pStmt->pDims[i].szName);
                int iSlot;
                int iSubIndex;
                int iKind;
                if (szName == NULL) {
                    compSetError(pComp, "SEMANTIC", pStmt->iLine, "out of memory");
                    return FALSE;
                }
                if (pComp->iCurrentSub >= 0) {
                    iKind = IZ_SYM_VAR_LOCAL;
                    iSubIndex = pComp->iCurrentSub;
                    iSlot = pComp->pSubs[iSubIndex].iLocalCount++;
                    if (pComp->pSubs[iSubIndex].iLocalCount > pComp->iNumMaxLocal) {
                        pComp->iNumMaxLocal = pComp->pSubs[iSubIndex].iLocalCount;
                    }
                } else {
                    iKind = IZ_SYM_VAR_GLOBAL;
                    iSubIndex = -1;
                    iSlot = pComp->iNumGlobal++;
                }
                if (!addSymbol(pComp, szName, iKind, iSlot, iSubIndex, pStmt->iLine, NULL)) {
                    free(szName);
                    return FALSE;
                }
            }
            return TRUE;

        case IZST_ARRAY: {
            char* szName = Utils_StringDump(pStmt->szName);
            int iSlot = pComp->iArrayCount++;
            if (szName == NULL) {
                compSetError(pComp, "SEMANTIC", pStmt->iLine, "out of memory");
                return FALSE;
            }
            if (!addSymbol(pComp, szName, IZ_SYM_ARRAY, iSlot, -1, pStmt->iLine, NULL)) {
                free(szName);
                return FALSE;
            }
            return TRUE;
        }

        case IZST_SUB: {
            char* szSubName;
            int iSymIndex;
            int iSubIndex;
            int iParamCount = pStmt->iNameCount;
            if (pComp->iCurrentSub >= 0) {
                compSetError(pComp, "SEMANTIC", pStmt->iLine, "nested sub is not allowed");
                return FALSE;
            }
            if (pComp->iCtrlCount != 0) {
                compSetError(pComp, "SEMANTIC", pStmt->iLine, "sub must be at top level");
                return FALSE;
            }
            szSubName = Utils_StringDump(pStmt->szName);
            if (szSubName == NULL) {
                compSetError(pComp, "SEMANTIC", pStmt->iLine, "out of memory");
                return FALSE;
            }
            if (!addSymbol(pComp, szSubName, IZ_SYM_SUB, -1, -1, pStmt->iLine, &iSymIndex)) {
                free(szSubName);
                return FALSE;
            }
            iSubIndex = addSub(pComp, iSymIndex, iParamCount, pStmt->iLine);
            if (iSubIndex < 0) return FALSE;
            pComp->pSymbols[iSymIndex].iSubIndex = iSubIndex;
            pComp->pSymbols[iSymIndex].iParamCount = iParamCount;
            for (i = 0; i < iParamCount; ++i) {
                char* szParam = Utils_StringDump(pStmt->ppNames[i]);
                int iOffset;
                if (szParam == NULL) {
                    compSetError(pComp, "SEMANTIC", pStmt->iLine, "out of memory");
                    return FALSE;
                }
                iOffset = pComp->pSubs[iSubIndex].iLocalCount++;
                if (!addSymbol(pComp, szParam, IZ_SYM_VAR_LOCAL, iOffset,
                               iSubIndex, pStmt->iLine, NULL)) {
                    free(szParam);
                    return FALSE;
                }
            }
            if (pComp->pSubs[iSubIndex].iLocalCount > pComp->iNumMaxLocal) {
                pComp->iNumMaxLocal = pComp->pSubs[iSubIndex].iLocalCount;
            }
            pComp->iCurrentSub = iSubIndex;
            ctrlPush(pComp, IZ_CTRL_SUB, pStmt->iLine, NULL);
            return TRUE;
        }

        case IZST_ENDSUB:
            if (pComp->iCtrlCount <= 0 || pComp->pCtrl[pComp->iCtrlCount - 1].iType != IZ_CTRL_SUB) {
                compSetError(pComp, "SEMANTIC", pStmt->iLine, "endsub without matching sub");
                return FALSE;
            }
            ctrlPop(pComp);
            pComp->iCurrentSub = -1;
            return TRUE;

        case IZST_IF:
            ctrlPush(pComp, IZ_CTRL_IF, pStmt->iLine, NULL);
            return TRUE;

        case IZST_ELSEIF:
        case IZST_ELSE:
            if (pComp->iCtrlCount <= 0 || pComp->pCtrl[pComp->iCtrlCount - 1].iType != IZ_CTRL_IF) {
                compSetError(pComp, "SEMANTIC", pStmt->iLine, "unexpected else/elseif");
                return FALSE;
            }
            if (pComp->pCtrl[pComp->iCtrlCount - 1].bSeenElse) {
                compSetError(pComp, "SEMANTIC", pStmt->iLine, "unexpected elseif/else after else");
                return FALSE;
            }
            if (pStmt->iType == IZST_ELSE) {
                pComp->pCtrl[pComp->iCtrlCount - 1].bSeenElse = 1;
            }
            return TRUE;

        case IZST_ENDIF:
            if (pComp->iCtrlCount <= 0 || pComp->pCtrl[pComp->iCtrlCount - 1].iType != IZ_CTRL_IF) {
                compSetError(pComp, "SEMANTIC", pStmt->iLine, "endif without matching if");
                return FALSE;
            }
            ctrlPop(pComp);
            return TRUE;

        case IZST_WHILE:
            ctrlPush(pComp, IZ_CTRL_WHILE, pStmt->iLine, NULL);
            return TRUE;

        case IZST_ENDWHILE:
            if (pComp->iCtrlCount <= 0 || pComp->pCtrl[pComp->iCtrlCount - 1].iType != IZ_CTRL_WHILE) {
                compSetError(pComp, "SEMANTIC", pStmt->iLine, "endwhile without matching while");
                return FALSE;
            }
            ctrlPop(pComp);
            return TRUE;

        case IZST_FOR:
            ctrlPush(pComp, IZ_CTRL_FOR, pStmt->iLine, pStmt->szName);
            return TRUE;

        case IZST_NEXT:
            if (pComp->iCtrlCount <= 0 || pComp->pCtrl[pComp->iCtrlCount - 1].iType != IZ_CTRL_FOR) {
                compSetError(pComp, "SEMANTIC", pStmt->iLine, "next without matching for");
                return FALSE;
            }
            if (pComp->pCtrl[pComp->iCtrlCount - 1].szForVar == NULL ||
                !Utils_IsStringEqual(pComp->pCtrl[pComp->iCtrlCount - 1].szForVar, pStmt->szName)) {
                compSetError(pComp, "SEMANTIC", pStmt->iLine, "next variable does not match for");
                return FALSE;
            }
            ctrlPop(pComp);
            return TRUE;

        case IZST_BREAK:
            if (!insideLoop(pComp)) {
                compSetError(pComp, "SEMANTIC", pStmt->iLine, "break outside loop");
                return FALSE;
            }
            return TRUE;

        case IZST_RETURN:
            if (pComp->iCurrentSub < 0) {
                compSetError(pComp, "SEMANTIC", pStmt->iLine, "return outside sub");
                return FALSE;
            }
            return TRUE;

        case IZST_STOP:
            return TRUE;

        default:
            return TRUE;
    }
}

static BOOL pass1(IzCompiler* pComp, const char* szSource, IzStmt* pStmt) {
    const char* p = szSource;
    int iLine = 0;

    while (*p != '\0') {
        const char* pLineStart = p;
        const char* pHash;
        int iLen;
        char* szLine;

        while (*p != '\0' && *p != '\n' && *p != '\r') p++;
        iLen = (int)(p - pLineStart);
        szLine = (char*)malloc(iLen + 1);
        if (szLine == NULL) {
            compSetError(pComp, "SYNTAX", iLine + 1, "out of memory");
            return FALSE;
        }
        memcpy(szLine, pLineStart, iLen);
        szLine[iLen] = '\0';

        pHash = strchr(szLine, '#');
        if (pHash != NULL) *((char*)pHash) = '\0';

        iLine++;
        if (!IzParser_ParseLine(szLine, iLine, pStmt, pComp->szError, pComp->iErrorSize)) {
            char szTmp[240];
            Utils_StringCopy(szTmp, sizeof(szTmp), pComp->szError);
            compSetError(pComp, "SYNTAX", 0, szTmp);
            IzStmt_Free(pStmt);
            free(szLine);
            return FALSE;
        }
        if (!pass1Statement(pComp, pStmt)) {
            IzStmt_Free(pStmt);
            free(szLine);
            return FALSE;
        }
        IzStmt_Free(pStmt);
        free(szLine);

        if (*p == '\r') p++;
        if (*p == '\n') p++;
    }

    if (pComp->iCtrlCount > 0) {
        int iTop = pComp->iCtrlCount - 1;
        if (pComp->pCtrl[iTop].iType == IZ_CTRL_SUB) {
            compSetError(pComp, "SYNTAX", pComp->pCtrl[iTop].iLine, "missing endsub");
        } else {
            compSetError(pComp, "SYNTAX", pComp->pCtrl[iTop].iLine, "unclosed block");
        }
        return FALSE;
    }
    return TRUE;
}

/*================================================
 * Pass 2 helpers
 *------------------------------------------------
 *================================================*/

static BOOL appendIz(IzCompiler* pComp, int iOp, int iFlags, int iParam,
                     int iA, int iB, int iC, int* pIndex) {
    if (pComp->iIzCount >= pComp->iIzCap) {
        int iNewCap = pComp->iIzCap > 0 ? pComp->iIzCap * 2 : 64;
        IzInstruction* pNew = (IzInstruction*)realloc(
            pComp->pIz, sizeof(IzInstruction) * iNewCap);
        if (pNew == NULL) {
            compSetError(pComp, "SYNTAX", 0, "out of memory");
            return FALSE;
        }
        pComp->pIz = pNew;
        pComp->iIzCap = iNewCap;
    }
    pComp->pIz[pComp->iIzCount].iOpCode = iOp;
    pComp->pIz[pComp->iIzCount].iFlags = iFlags;
    pComp->pIz[pComp->iIzCount].iParam = iParam;
    pComp->pIz[pComp->iIzCount].iA = iA;
    pComp->pIz[pComp->iIzCount].iB = iB;
    pComp->pIz[pComp->iIzCount].iC = iC;
    if (pIndex) *pIndex = pComp->iIzCount;
    pComp->iIzCount++;
    return TRUE;
}

static BOOL appendEz(IzCompiler* pComp, EzInstruction* pInst) {
    if (pComp->iEzCount >= pComp->iEzCap) {
        int iNewCap = pComp->iEzCap > 0 ? pComp->iEzCap * 2 : 64;
        EzInstruction* pNew = (EzInstruction*)realloc(
            pComp->pEz, sizeof(EzInstruction) * iNewCap);
        if (pNew == NULL) {
            compSetError(pComp, "SYNTAX", 0, "out of memory");
            return FALSE;
        }
        pComp->pEz = pNew;
        pComp->iEzCap = iNewCap;
    }
    pComp->pEz[pComp->iEzCount++] = *pInst;
    return TRUE;
}

static BOOL rewriteAst(IzCompiler* pComp, FzAstNode* pNode, int iLine);

static BOOL rewriteAstList(IzCompiler* pComp, Vlist* pList, int iLine) {
    VlistNode* pNode;
    for (pNode = pList->pHead; pNode != NULL; pNode = pNode->pNext) {
        if (!rewriteAst(pComp, (FzAstNode*)pNode->pData, iLine)) return FALSE;
    }
    return TRUE;
}

static BOOL rewriteAst(IzCompiler* pComp, FzAstNode* pNode, int iLine) {
    int iSym;
    if (pNode == NULL) return TRUE;
    switch (pNode->iType) {
        default:
        case AST_EMPTY:
        case AST_LITERAL_NUMERIC:
            return TRUE;
        case AST_UNARY_OPERATOR:
            return rewriteAst(pComp, pNode->uData.sUnaryOperator.pAstOperand, iLine);
        case AST_BINARY_OPERATOR:
            if (!rewriteAst(pComp, pNode->uData.sBinaryOperator.pAstLeftOperand, iLine)) return FALSE;
            return rewriteAst(pComp, pNode->uData.sBinaryOperator.pAstRightOperand, iLine);
        case AST_PAREN:
            return rewriteAst(pComp, pNode->uData.sParen.pAstExpr, iLine);
        case AST_VARIABLE: {
            IzSymbol* pSym;
            int iSlot;
            iSym = findSymbolByView(pComp, &pNode->uData.sVariable.svName);
            if (iSym < 0) {
                char szName[128];
                Utils_StringViewCopyToBuffer(szName, sizeof(szName),
                                             &pNode->uData.sVariable.svName);
                compSetErrorName(pComp, "SEMANTIC", iLine, "undefined variable", szName);
                return FALSE;
            }
            pSym = &pComp->pSymbols[iSym];
            if (pSym->iKind == IZ_SYM_ARRAY) {
                compSetError(pComp, "SEMANTIC", iLine, "array access must use get/set");
                return FALSE;
            }
            if (pSym->iKind == IZ_SYM_SUB) {
                compSetError(pComp, "SEMANTIC", iLine, "sub name used as variable");
                return FALSE;
            }
            if (pSym->iKind == IZ_SYM_VAR_LOCAL) {
                if (pComp->iCurrentSub < 0 || pSym->iSubIndex != pComp->iCurrentSub) {
                    compSetErrorName(pComp, "SEMANTIC", iLine, "local variable not accessible", pSym->szName);
                    return FALSE;
                }
            }
            if (pSym->iDeclLine > iLine) {
                compSetErrorName(pComp, "SEMANTIC", iLine, "variable used before declaration", pSym->szName);
                return FALSE;
            }
            if (pSym->iKind == IZ_SYM_VAR_GLOBAL) {
                iSlot = pSym->iSlot;
            } else {
                iSlot = pComp->iNumGlobal + pSym->iSlot;
            }
            pNode->uData.sVariable.svName.pBegin = pComp->ppGenNames[iSlot];
            pNode->uData.sVariable.svName.iLen = (int)strlen(pComp->ppGenNames[iSlot]);
            return TRUE;
        }
        case AST_FUNCTION_CALL: {
            iSym = findSymbolByView(pComp, &pNode->uData.sFunctionCall.svFunction);
            if (iSym >= 0) {
                IzSymbol* pSym = &pComp->pSymbols[iSym];
                if (pSym->iKind == IZ_SYM_ARRAY) {
                    compSetError(pComp, "SEMANTIC", iLine, "array access must use get/set");
                    return FALSE;
                }
                if (pSym->iKind == IZ_SYM_SUB) {
                    compSetError(pComp, "SEMANTIC", iLine, "sub call must use gosub");
                    return FALSE;
                }
            }
            return rewriteAstList(pComp, pNode->uData.sFunctionCall.pListArguments, iLine);
        }
    }
}

static BOOL emitEzExprList(IzCompiler* pComp, FzAstNode** ppExprs, int iCount,
                           int iLine, int* pStart, int* pEnd) {
    int i;
    int iResultsSoFar = 0;

    *pStart = pComp->iEzCount;
    for (i = 0; i < iCount; ++i) {
        char szEzError[EZ_ERROR_CONTENT_LENGTH];
        char szMsg[200];
        EzError iErr;
        int j;
        int iBase;

        if (!rewriteAst(pComp, ppExprs[i], iLine)) return FALSE;

        iErr = EzMachine_Compile(pComp->pEzComp, ppExprs[i], szEzError);
        if (iErr != EZERR_NONE) {
            const char* szCode = "EZ_COMPILE_ERROR";
            if (iErr == EZERR_VARIABLE_UNDEFINED) szCode = "VARIABLE_UNDEFINED";
            else if (iErr == EZERR_FUNCTION_UNDEFINED) szCode = "FUNCTION_UNDEFINED";
            else if (iErr == EZERR_FUNCTION_PARAM_MISMATCH) szCode = "FUNCTION_PARAM_MISMATCH";
            sprintf(szMsg, "%s '%s'", szCode, szEzError);
            compSetError(pComp, "SEMANTIC", iLine, szMsg);
            return FALSE;
        }

        iBase = pComp->iEzCount;
        for (j = 0; j < pComp->pEzComp->iInstructionLength; ++j) {
            EzInstruction inst = pComp->pEzComp->pInstructions[j];
            if (inst.iOpCode == EZOP_INT || inst.iOpCode == EZOP_DIF ||
                inst.iOpCode == EZOP_SUM || inst.iOpCode == EZOP_PRD) {
                inst.uData.sSubProgram.iStart += iBase;
                inst.uData.sSubProgram.iEnd += iBase;
            }
            if (!appendEz(pComp, &inst)) return FALSE;
        }

        if (iResultsSoFar + pComp->pEzComp->iStackLength > pComp->iEzStackSize) {
            pComp->iEzStackSize = iResultsSoFar + pComp->pEzComp->iStackLength;
        }
        iResultsSoFar++;
    }
    *pEnd = pComp->iEzCount;
    return TRUE;
}

static BOOL appendEzImmediate(IzCompiler* pComp, PZ_FLOAT fValue) {
    EzInstruction inst;
    memset(&inst, 0, sizeof(inst));
    inst.iOpCode = EZOP_PUSH_IMD;
    inst.uData.fImmediate = fValue;
    return appendEz(pComp, &inst);
}

static int symbolSlot(IzCompiler* pComp, int iSymIndex) {
    IzSymbol* pSym = &pComp->pSymbols[iSymIndex];
    if (pSym->iKind == IZ_SYM_VAR_GLOBAL) return pSym->iSlot;
    return pComp->iNumGlobal + pSym->iSlot;
}

static BOOL resolveScalarVariable(IzCompiler* pComp, const char* szName, int iLine, int* pSlot) {
    int iSym = findSymbolIndex(pComp, szName);
    IzSymbol* pSym;
    if (iSym < 0) {
        compSetErrorName(pComp, "SEMANTIC", iLine, "undefined variable", szName);
        return FALSE;
    }
    pSym = &pComp->pSymbols[iSym];
    if (pSym->iKind == IZ_SYM_ARRAY) {
        compSetErrorName(pComp, "SEMANTIC", iLine, "expected variable, found array", szName);
        return FALSE;
    }
    if (pSym->iKind == IZ_SYM_SUB) {
        compSetErrorName(pComp, "SEMANTIC", iLine, "sub name used as variable", szName);
        return FALSE;
    }
    if (pSym->iKind == IZ_SYM_VAR_LOCAL) {
        if (pComp->iCurrentSub < 0 || pSym->iSubIndex != pComp->iCurrentSub) {
            compSetErrorName(pComp, "SEMANTIC", iLine, "local variable not accessible", szName);
            return FALSE;
        }
    }
    if (pSym->iDeclLine > iLine) {
        compSetErrorName(pComp, "SEMANTIC", iLine, "variable used before declaration", szName);
        return FALSE;
    }
    *pSlot = symbolSlot(pComp, iSym);
    return TRUE;
}

static int resolveArray(IzCompiler* pComp, const char* szName, int iLine, int* pArrayIndex) {
    int iSym = findSymbolIndex(pComp, szName);
    if (iSym < 0) {
        compSetErrorName(pComp, "SEMANTIC", iLine, "undefined array", szName);
        return FALSE;
    }
    if (pComp->pSymbols[iSym].iKind != IZ_SYM_ARRAY) {
        compSetErrorName(pComp, "SEMANTIC", iLine, "expected array", szName);
        return FALSE;
    }
    if (pComp->pSymbols[iSym].iDeclLine > iLine) {
        compSetErrorName(pComp, "SEMANTIC", iLine, "array used before declaration", szName);
        return FALSE;
    }
    *pArrayIndex = pComp->pSymbols[iSym].iSlot;
    return TRUE;
}

static int resolveSub(IzCompiler* pComp, const char* szName, int iLine) {
    int iSym = findSymbolIndex(pComp, szName);
    if (iSym < 0) {
        compSetErrorName(pComp, "SEMANTIC", iLine, "undefined sub", szName);
        return -1;
    }
    if (pComp->pSymbols[iSym].iKind != IZ_SYM_SUB) {
        compSetErrorName(pComp, "SEMANTIC", iLine, "expected sub", szName);
        return -1;
    }
    return pComp->pSymbols[iSym].iSubIndex;
}

static void patchList(IzCompiler* pComp, IzIntList* pList, int iTarget) {
    int i;
    for (i = 0; i < pList->iCount; ++i) {
        pComp->pIz[pList->pItems[i]].iA = iTarget;
    }
    pList->iCount = 0;
}

static IzCodeBlock* blockPush(IzCompiler* pComp, int iType, int iLine) {
    IzCodeBlock* pBlock;
    if (pComp->iBlockCount >= pComp->iBlockCap) {
        int iNewCap = pComp->iBlockCap > 0 ? pComp->iBlockCap * 2 : 8;
        IzCodeBlock* pNew = (IzCodeBlock*)realloc(
            pComp->pBlocks, sizeof(IzCodeBlock) * iNewCap);
        if (pNew == NULL) return NULL;
        pComp->pBlocks = pNew;
        pComp->iBlockCap = iNewCap;
    }
    pBlock = &pComp->pBlocks[pComp->iBlockCount++];
    memset(pBlock, 0, sizeof(IzCodeBlock));
    pBlock->iType = iType;
    pBlock->iLine = iLine;
    pBlock->iExitJump = -1;
    pBlock->iTestPc = -1;
    pBlock->iLoopPc = -1;
    pBlock->iForVarSlot = -1;
    return pBlock;
}

static void blockPop(IzCompiler* pComp) {
    IzCodeBlock* pBlock;
    if (pComp->iBlockCount <= 0) return;
    pBlock = &pComp->pBlocks[pComp->iBlockCount - 1];
    intListFree(&pBlock->falseJumps);
    intListFree(&pBlock->endJumps);
    intListFree(&pBlock->breakJumps);
    pComp->iBlockCount--;
}

static int findLoopBlock(IzCompiler* pComp) {
    int i;
    for (i = pComp->iBlockCount - 1; i >= 0; --i) {
        if (pComp->pBlocks[i].iType == IZ_CB_WHILE ||
            pComp->pBlocks[i].iType == IZ_CB_FOR) {
            return i;
        }
    }
    return -1;
}

static BOOL addPendingCall(IzCompiler* pComp, int iInstIndex, int iSubIndex) {
    if (pComp->iPendingCount >= pComp->iPendingCap) {
        int iNewCap = pComp->iPendingCap > 0 ? pComp->iPendingCap * 2 : 8;
        IzPendingCall* pNew = (IzPendingCall*)realloc(
            pComp->pPendingCalls, sizeof(IzPendingCall) * iNewCap);
        if (pNew == NULL) {
            compSetError(pComp, "SYNTAX", 0, "out of memory");
            return FALSE;
        }
        pComp->pPendingCalls = pNew;
        pComp->iPendingCap = iNewCap;
    }
    pComp->pPendingCalls[pComp->iPendingCount].iIndex = iInstIndex;
    pComp->pPendingCalls[pComp->iPendingCount].iSubIndex = iSubIndex;
    pComp->iPendingCount++;
    return TRUE;
}

/*================================================
 * Pass 2 statement code generation
 *------------------------------------------------
 *================================================*/

static BOOL emitAssign(IzCompiler* pComp, int iSlot, int iLine, FzAstNode* pExpr) {
    int iStart, iEnd;
    if (pExpr != NULL) {
        if (!emitEzExprList(pComp, &pExpr, 1, iLine, &iStart, &iEnd)) return FALSE;
        return appendIz(pComp, IZOP_ASSIGN, 0, 0, iSlot, iStart, iEnd, NULL);
    }
    return appendIz(pComp, IZOP_ASSIGN, IZFLAG_ASSIGN_ZERO, 0, iSlot, 0, 0, NULL);
}

static BOOL pass2Statement(IzCompiler* pComp, IzStmt* pStmt) {
    int i;
    int iLine = pStmt->iLine;

    switch (pStmt->iType) {
        case IZST_NONE:
            return TRUE;

        case IZST_ASSIGN: {
            int iSlot;
            if (!resolveScalarVariable(pComp, pStmt->szName, iLine, &iSlot)) return FALSE;
            return emitAssign(pComp, iSlot, iLine, pStmt->ppExprs[0]);
        }

        case IZST_DIM: {
            for (i = 0; i < pStmt->iDimCount; ++i) {
                int iSlot;
                if (!resolveScalarVariable(pComp, pStmt->pDims[i].szName, iLine, &iSlot)) {
                    return FALSE;
                }
                if (!emitAssign(pComp, iSlot, iLine, pStmt->pDims[i].pInit)) return FALSE;
            }
            return TRUE;
        }

        case IZST_ARRAY: {
            int iArray;
            int iStart, iEnd;
            if (!resolveArray(pComp, pStmt->szName, iLine, &iArray)) return FALSE;
            if (!emitEzExprList(pComp, pStmt->ppExprs, 1, iLine, &iStart, &iEnd)) return FALSE;
            return appendIz(pComp, IZOP_ARRAY, 0, 0, iArray, iStart, iEnd, NULL);
        }

        case IZST_SET: {
            int iArray;
            int iStart, iEnd;
            if (!resolveArray(pComp, pStmt->szName, iLine, &iArray)) return FALSE;
            if (!emitEzExprList(pComp, pStmt->ppExprs, 2, iLine, &iStart, &iEnd)) return FALSE;
            return appendIz(pComp, IZOP_SET, 0, 0, iArray, iStart, iEnd, NULL);
        }

        case IZST_GET: {
            int iSlot;
            int iArray;
            int iStart, iEnd;
            if (!resolveScalarVariable(pComp, pStmt->szName, iLine, &iSlot)) return FALSE;
            if (!resolveArray(pComp, pStmt->szName2, iLine, &iArray)) return FALSE;
            if (!emitEzExprList(pComp, pStmt->ppExprs, 1, iLine, &iStart, &iEnd)) return FALSE;
            return appendIz(pComp, IZOP_GET, 0, iArray, iSlot, iStart, iEnd, NULL);
        }

        case IZST_IF: {
            int iStart, iEnd;
            int iJump;
            IzCodeBlock* pBlock;
            if (!emitEzExprList(pComp, pStmt->ppExprs, 1, iLine, &iStart, &iEnd)) return FALSE;
            if (!appendIz(pComp, IZOP_JZ, 0, 0, -1, iStart, iEnd, &iJump)) return FALSE;
            pBlock = blockPush(pComp, IZ_CB_IF, iLine);
            if (pBlock == NULL) {
                compSetError(pComp, "SEMANTIC", iLine, "out of memory");
                return FALSE;
            }
            if (!intListAdd(&pBlock->falseJumps, iJump)) {
                compSetError(pComp, "SEMANTIC", iLine, "out of memory");
                return FALSE;
            }
            return TRUE;
        }

        case IZST_ELSEIF: {
            int iStart, iEnd;
            int iJump;
            IzCodeBlock* pBlock;
            if (pComp->iBlockCount <= 0 ||
                pComp->pBlocks[pComp->iBlockCount - 1].iType != IZ_CB_IF) {
                compSetError(pComp, "SEMANTIC", iLine, "elseif without matching if");
                return FALSE;
            }
            pBlock = &pComp->pBlocks[pComp->iBlockCount - 1];
            if (!appendIz(pComp, IZOP_JMP, 0, 0, -1, 0, 0, &iJump)) return FALSE;
            if (!intListAdd(&pBlock->endJumps, iJump)) {
                compSetError(pComp, "SEMANTIC", iLine, "out of memory");
                return FALSE;
            }
            patchList(pComp, &pBlock->falseJumps, pComp->iIzCount);
            if (!emitEzExprList(pComp, pStmt->ppExprs, 1, iLine, &iStart, &iEnd)) return FALSE;
            if (!appendIz(pComp, IZOP_JZ, 0, 0, -1, iStart, iEnd, &iJump)) return FALSE;
            if (!intListAdd(&pBlock->falseJumps, iJump)) {
                compSetError(pComp, "SEMANTIC", iLine, "out of memory");
                return FALSE;
            }
            return TRUE;
        }

        case IZST_ELSE: {
            int iJump;
            IzCodeBlock* pBlock;
            if (pComp->iBlockCount <= 0 ||
                pComp->pBlocks[pComp->iBlockCount - 1].iType != IZ_CB_IF) {
                compSetError(pComp, "SEMANTIC", iLine, "else without matching if");
                return FALSE;
            }
            pBlock = &pComp->pBlocks[pComp->iBlockCount - 1];
            if (!appendIz(pComp, IZOP_JMP, 0, 0, -1, 0, 0, &iJump)) return FALSE;
            if (!intListAdd(&pBlock->endJumps, iJump)) {
                compSetError(pComp, "SEMANTIC", iLine, "out of memory");
                return FALSE;
            }
            patchList(pComp, &pBlock->falseJumps, pComp->iIzCount);
            pBlock->bSeenElse = 1;
            return TRUE;
        }

        case IZST_ENDIF: {
            IzCodeBlock* pBlock;
            if (pComp->iBlockCount <= 0 ||
                pComp->pBlocks[pComp->iBlockCount - 1].iType != IZ_CB_IF) {
                compSetError(pComp, "SEMANTIC", iLine, "endif without matching if");
                return FALSE;
            }
            pBlock = &pComp->pBlocks[pComp->iBlockCount - 1];
            patchList(pComp, &pBlock->falseJumps, pComp->iIzCount);
            patchList(pComp, &pBlock->endJumps, pComp->iIzCount);
            blockPop(pComp);
            return TRUE;
        }

        case IZST_WHILE: {
            int iStart, iEnd;
            int iJump;
            IzCodeBlock* pBlock;
            int iLoopPc = pComp->iIzCount;
            if (!emitEzExprList(pComp, pStmt->ppExprs, 1, iLine, &iStart, &iEnd)) return FALSE;
            if (!appendIz(pComp, IZOP_JZ, 0, 0, -1, iStart, iEnd, &iJump)) return FALSE;
            pBlock = blockPush(pComp, IZ_CB_WHILE, iLine);
            if (pBlock == NULL) {
                compSetError(pComp, "SEMANTIC", iLine, "out of memory");
                return FALSE;
            }
            pBlock->iLoopPc = iLoopPc;
            pBlock->iExitJump = iJump;
            return TRUE;
        }

        case IZST_ENDWHILE: {
            IzCodeBlock* pBlock;
            int iExitPc;
            if (pComp->iBlockCount <= 0 ||
                pComp->pBlocks[pComp->iBlockCount - 1].iType != IZ_CB_WHILE) {
                compSetError(pComp, "SEMANTIC", iLine, "endwhile without matching while");
                return FALSE;
            }
            pBlock = &pComp->pBlocks[pComp->iBlockCount - 1];
            if (!appendIz(pComp, IZOP_JMP, 0, 0, pBlock->iLoopPc, 0, 0, NULL)) return FALSE;
            iExitPc = pComp->iIzCount;
            if (pBlock->iExitJump >= 0) pComp->pIz[pBlock->iExitJump].iA = iExitPc;
            patchList(pComp, &pBlock->breakJumps, iExitPc);
            blockPop(pComp);
            return TRUE;
        }

        case IZST_FOR: {
            int iSlot;
            int iStart, iEnd;
            int iInitIdx, iTestIdx;
            IzCodeBlock* pBlock;
            if (!resolveScalarVariable(pComp, pStmt->szName, iLine, &iSlot)) return FALSE;
            if (pStmt->bHasStep) {
                if (!emitEzExprList(pComp, pStmt->ppExprs, 3, iLine, &iStart, &iEnd)) return FALSE;
            } else {
                if (!emitEzExprList(pComp, pStmt->ppExprs, 2, iLine, &iStart, &iEnd)) return FALSE;
                if (!appendEzImmediate(pComp, (PZ_FLOAT)1.0f)) return FALSE;
                iEnd = pComp->iEzCount;
                if (pComp->iEzStackSize < 3) pComp->iEzStackSize = 3;
            }
            if (!appendIz(pComp, IZOP_FOR_INIT, 0, 0, iSlot, iStart, iEnd, &iInitIdx)) return FALSE;
            if (!appendIz(pComp, IZOP_FOR_TEST, 0, 0, -1, 0, 0, &iTestIdx)) return FALSE;
            (void)iInitIdx;
            pBlock = blockPush(pComp, IZ_CB_FOR, iLine);
            if (pBlock == NULL) {
                compSetError(pComp, "SEMANTIC", iLine, "out of memory");
                return FALSE;
            }
            pBlock->iTestPc = iTestIdx;
            pBlock->iExitJump = iTestIdx;
            pBlock->iForVarSlot = iSlot;
            return TRUE;
        }

        case IZST_NEXT: {
            IzCodeBlock* pBlock;
            int iExitPc;
            if (pComp->iBlockCount <= 0 ||
                pComp->pBlocks[pComp->iBlockCount - 1].iType != IZ_CB_FOR) {
                compSetError(pComp, "SEMANTIC", iLine, "next without matching for");
                return FALSE;
            }
            pBlock = &pComp->pBlocks[pComp->iBlockCount - 1];
            if (!appendIz(pComp, IZOP_FOR_NEXT, 0, pBlock->iForVarSlot,
                          pBlock->iTestPc, 0, 0, NULL)) return FALSE;
            iExitPc = pComp->iIzCount;
            if (pBlock->iExitJump >= 0) pComp->pIz[pBlock->iExitJump].iA = iExitPc;
            patchList(pComp, &pBlock->breakJumps, iExitPc);
            blockPop(pComp);
            return TRUE;
        }

        case IZST_BREAK: {
            int iBlock = findLoopBlock(pComp);
            int iPopCount;
            int iJump;
            IzCodeBlock* pBlock;
            if (iBlock < 0) {
                compSetError(pComp, "SEMANTIC", iLine, "break outside loop");
                return FALSE;
            }
            pBlock = &pComp->pBlocks[iBlock];
            iPopCount = (pBlock->iType == IZ_CB_FOR) ? 1 : 0;
            if (!appendIz(pComp, IZOP_BREAK, 0, iPopCount, -1, 0, 0, &iJump)) return FALSE;
            if (!intListAdd(&pBlock->breakJumps, iJump)) {
                compSetError(pComp, "SEMANTIC", iLine, "out of memory");
                return FALSE;
            }
            return TRUE;
        }

        case IZST_SUB: {
            int iSub;
            int iSubIndex;
            int iSkip;
            if (pComp->iCurrentSub >= 0) {
                compSetError(pComp, "SEMANTIC", iLine, "nested sub is not allowed");
                return FALSE;
            }
            iSubIndex = resolveSub(pComp, pStmt->szName, iLine);
            if (iSubIndex < 0) return FALSE;
            iSub = iSubIndex;
            if (!appendIz(pComp, IZOP_JMP, 0, 0, -1, 0, 0, &iSkip)) return FALSE;
            pComp->pSubs[iSub].iSkipJumpPc = iSkip;
            pComp->pSubs[iSub].iEntryPc = pComp->iIzCount;
            if (!appendIz(pComp, IZOP_SUB_ENTER, 0, pComp->pSubs[iSub].iParamCount,
                          pComp->pSubs[iSub].iLocalCount, 0, 0, NULL)) return FALSE;
            pComp->iCurrentSub = iSub;
            return TRUE;
        }

        case IZST_ENDSUB: {
            int iSub = pComp->iCurrentSub;
            int iAfter;
            if (iSub < 0) {
                compSetError(pComp, "SEMANTIC", iLine, "endsub without matching sub");
                return FALSE;
            }
            if (!appendIz(pComp, IZOP_RET, 0, 0, 0, 0, 0, NULL)) return FALSE;
            iAfter = pComp->iIzCount;
            if (pComp->pSubs[iSub].iSkipJumpPc >= 0) {
                pComp->pIz[pComp->pSubs[iSub].iSkipJumpPc].iA = iAfter;
            }
            pComp->iCurrentSub = -1;
            return TRUE;
        }

        case IZST_GOSUB: {
            int iSub;
            int iStart, iEnd;
            int iCallIdx;
            iSub = resolveSub(pComp, pStmt->szName, iLine);
            if (iSub < 0) return FALSE;
            if (pStmt->iExprCount != pComp->pSubs[iSub].iParamCount) {
                compSetErrorName(pComp, "SEMANTIC", iLine, "wrong number of arguments for sub",
                                 pStmt->szName);
                return FALSE;
            }
            if (pStmt->iExprCount > 0) {
                if (!emitEzExprList(pComp, pStmt->ppExprs, pStmt->iExprCount, iLine, &iStart, &iEnd)) {
                    return FALSE;
                }
            } else {
                iStart = pComp->iEzCount;
                iEnd = pComp->iEzCount;
            }
            if (!appendIz(pComp, IZOP_GOSUB, 0, pStmt->iExprCount, -1, iStart, iEnd, &iCallIdx)) {
                return FALSE;
            }
            return addPendingCall(pComp, iCallIdx, iSub);
        }

        case IZST_RETURN:
            return appendIz(pComp, IZOP_RET, 0, 0, 0, 0, 0, NULL);

        case IZST_STOP:
            return appendIz(pComp, IZOP_STOP, 0, 0, 0, 0, 0, NULL);

        case IZST_POINT: {
            int iStart, iEnd;
            if (!emitEzExprList(pComp, pStmt->ppExprs, 3, iLine, &iStart, &iEnd)) return FALSE;
            return appendIz(pComp, IZOP_POINT, 0, 0, 0, iStart, iEnd, NULL);
        }

        case IZST_LINE: {
            int iStart, iEnd;
            if (!emitEzExprList(pComp, pStmt->ppExprs, 5, iLine, &iStart, &iEnd)) return FALSE;
            return appendIz(pComp, IZOP_LINE, 0, 0, 0, iStart, iEnd, NULL);
        }

        case IZST_CLR:
            return appendIz(pComp, IZOP_CLR, 0, 0, 0, 0, 0, NULL);

        default:
            compSetError(pComp, "SEMANTIC", iLine, "unsupported statement");
            return FALSE;
    }
}

static BOOL pass2StatementSafe(IzCompiler* pComp, IzStmt* pStmt) {
    /* Fix up DIM declaration line reference below */
    return pass2Statement(pComp, pStmt);
}

static BOOL pass2(IzCompiler* pComp, const char* szSource, IzStmt* pStmt) {
    const char* p = szSource;
    int iLine = 0;

    while (*p != '\0') {
        const char* pLineStart = p;
        const char* pHash;
        int iLen;
        char* szLine;

        while (*p != '\0' && *p != '\n' && *p != '\r') p++;
        iLen = (int)(p - pLineStart);
        szLine = (char*)malloc(iLen + 1);
        if (szLine == NULL) {
            compSetError(pComp, "SEMANTIC", iLine + 1, "out of memory");
            return FALSE;
        }
        memcpy(szLine, pLineStart, iLen);
        szLine[iLen] = '\0';
        pHash = strchr(szLine, '#');
        if (pHash != NULL) *((char*)pHash) = '\0';

        iLine++;
        if (!IzParser_ParseLine(szLine, iLine, pStmt, pComp->szError, pComp->iErrorSize)) {
            char szTmp[240];
            Utils_StringCopy(szTmp, sizeof(szTmp), pComp->szError);
            compSetError(pComp, "SYNTAX", 0, szTmp);
            IzStmt_Free(pStmt);
            free(szLine);
            return FALSE;
        }
        if (!pass2StatementSafe(pComp, pStmt)) {
            IzStmt_Free(pStmt);
            free(szLine);
            return FALSE;
        }
        IzStmt_Free(pStmt);
        free(szLine);

        if (*p == '\r') p++;
        if (*p == '\n') p++;
    }

    if (pComp->iBlockCount != 0) {
        compSetError(pComp, "SEMANTIC", 0, "unclosed block in code generation");
        return FALSE;
    }
    if (pComp->iCurrentSub >= 0) {
        compSetError(pComp, "SEMANTIC", 0, "unclosed sub in code generation");
        return FALSE;
    }

    for (iLine = 0; iLine < pComp->iPendingCount; ++iLine) {
        IzPendingCall* pCall = &pComp->pPendingCalls[iLine];
        if (pCall->iSubIndex < 0 || pCall->iSubIndex >= pComp->iSubCount ||
            pComp->pSubs[pCall->iSubIndex].iEntryPc < 0) {
            compSetError(pComp, "SEMANTIC", 0, "unresolved sub call");
            return FALSE;
        }
        pComp->pIz[pCall->iIndex].iA = pComp->pSubs[pCall->iSubIndex].iEntryPc;
    }
    return TRUE;
}

/*================================================
 * Compiler lifecycle / public API
 *------------------------------------------------
 *================================================*/

static void compilerInit(IzCompiler* pComp, char* szError, int iErrorSize) {
    memset(pComp, 0, sizeof(IzCompiler));
    pComp->iCurrentSub = -1;
    pComp->szError = szError;
    pComp->iErrorSize = iErrorSize;
    if (szError != NULL && iErrorSize > 0) szError[0] = '\0';
}

static void compilerDestroy(IzCompiler* pComp) {
    int i;
    for (i = 0; i < pComp->iSymbolCount; ++i) {
        if (pComp->pSymbols[i].szName) free(pComp->pSymbols[i].szName);
    }
    if (pComp->pSymbols) free(pComp->pSymbols);
    if (pComp->pSubs) free(pComp->pSubs);
    for (i = 0; i < pComp->iCtrlCount; ++i) {
        if (pComp->pCtrl[i].szForVar) free(pComp->pCtrl[i].szForVar);
    }
    if (pComp->pCtrl) free(pComp->pCtrl);
    if (pComp->pIz) free(pComp->pIz);
    if (pComp->pEz) free(pComp->pEz);
    if (pComp->pBlocks) {
        for (i = 0; i < pComp->iBlockCount; ++i) {
            intListFree(&pComp->pBlocks[i].falseJumps);
            intListFree(&pComp->pBlocks[i].endJumps);
            intListFree(&pComp->pBlocks[i].breakJumps);
        }
        free(pComp->pBlocks);
    }
    if (pComp->pPendingCalls) free(pComp->pPendingCalls);
    if (pComp->ppGenNames) {
        for (i = 0; i < pComp->iTotalSlots; ++i) {
            if (pComp->ppGenNames[i]) free(pComp->ppGenNames[i]);
        }
        free(pComp->ppGenNames);
    }
    if (pComp->pEzComp) EzMachine_Destroy(pComp->pEzComp);
    if (pComp->ppGlobalNames) {
        for (i = 0; i < pComp->iGlobalNameCount; ++i) free(pComp->ppGlobalNames[i]);
        free(pComp->ppGlobalNames);
    }
    if (pComp->ppArrayNames) {
        for (i = 0; i < pComp->iArrayNameCount; ++i) free(pComp->ppArrayNames[i]);
        free(pComp->ppArrayNames);
    }
}

static BOOL buildDebugNames(IzCompiler* pComp) {
    int i;
    if (pComp->iNumGlobal > 0) {
        pComp->ppGlobalNames = (char**)calloc(pComp->iNumGlobal, sizeof(char*));
        if (pComp->ppGlobalNames == NULL) return FALSE;
        pComp->iGlobalNameCount = pComp->iNumGlobal;
    }
    if (pComp->iArrayCount > 0) {
        pComp->ppArrayNames = (char**)calloc(pComp->iArrayCount, sizeof(char*));
        if (pComp->ppArrayNames == NULL) return FALSE;
        pComp->iArrayNameCount = pComp->iArrayCount;
    }
    for (i = 0; i < pComp->iSymbolCount; ++i) {
        IzSymbol* pSym = &pComp->pSymbols[i];
        if (pSym->iKind == IZ_SYM_VAR_GLOBAL) {
            pComp->ppGlobalNames[pSym->iSlot] = Utils_StringDump(pSym->szName);
        } else if (pSym->iKind == IZ_SYM_ARRAY) {
            pComp->ppArrayNames[pSym->iSlot] = Utils_StringDump(pSym->szName);
        }
    }
    return TRUE;
}

static BOOL setupEzCompiler(IzCompiler* pComp) {
    int i;
    char szName[32];
    pComp->iTotalSlots = pComp->iNumGlobal + pComp->iNumMaxLocal;
    if (pComp->iTotalSlots > 0) {
        pComp->ppGenNames = (char**)malloc(sizeof(char*) * pComp->iTotalSlots);
        if (pComp->ppGenNames == NULL) return FALSE;
        memset(pComp->ppGenNames, 0, sizeof(char*) * pComp->iTotalSlots);
    }
    pComp->pEzComp = EzMachine_Create();
    if (pComp->pEzComp == NULL) return FALSE;
    for (i = 0; i < pComp->iTotalSlots; ++i) {
        sprintf(szName, "v%d", i);
        pComp->ppGenNames[i] = Utils_StringDump(szName);
        if (pComp->ppGenNames[i] == NULL) return FALSE;
        EzMachine_DeclareVariable(pComp->pEzComp, pComp->ppGenNames[i]);
    }
    EzMachine_AllocateVariables(pComp->pEzComp);
    return TRUE;
}

IzProgram* Iz_CompileSource(const char* szSource, char* szError, int iErrorSize) {
    IzCompiler comp;
    IzStmt stmt;
    IzProgram* pProgram = NULL;
    int i;

    compilerInit(&comp, szError, iErrorSize);
    if (!pass1(&comp, szSource, &stmt)) {
        compilerDestroy(&comp);
        return NULL;
    }
    if (!buildDebugNames(&comp)) {
        compSetError(&comp, "SYNTAX", 0, "out of memory");
        compilerDestroy(&comp);
        return NULL;
    }
    if (!setupEzCompiler(&comp)) {
        compSetError(&comp, "SYNTAX", 0, "out of memory");
        compilerDestroy(&comp);
        return NULL;
    }
    if (!pass2(&comp, szSource, &stmt)) {
        compilerDestroy(&comp);
        return NULL;
    }

    pProgram = (IzProgram*)calloc(1, sizeof(IzProgram));
    if (pProgram == NULL) {
        compSetError(&comp, "SYNTAX", 0, "out of memory");
        compilerDestroy(&comp);
        return NULL;
    }

    memcpy(pProgram->sHeader.szMagic, IZ_MAGIC, IZ_MAGIC_LENGTH);
    pProgram->sHeader.iHeaderSize = IZ_HEADER_SIZE;
    pProgram->sHeader.iFlags = 0;
    pProgram->sHeader.iIzOffset = IZ_HEADER_SIZE;
    pProgram->sHeader.iIzCount = comp.iIzCount;
    pProgram->sHeader.iEzOffset = IZ_HEADER_SIZE + comp.iIzCount * IZ_INSTRUCTION_SIZE;
    pProgram->sHeader.iEzCount = comp.iEzCount;
    pProgram->sHeader.iEntryPc = 0;
    pProgram->sHeader.iNumGlobal = comp.iNumGlobal;
    pProgram->sHeader.iNumMaxLocal = comp.iNumMaxLocal;
    pProgram->sHeader.iArrayCount = comp.iArrayCount;
    pProgram->sHeader.iEzStackSize = comp.iEzStackSize > 0 ? comp.iEzStackSize : 1;
    pProgram->sHeader.iSubCount = comp.iSubCount;
    pProgram->sHeader.iChecksum = 0;
    pProgram->sHeader.iReserved = 0;

    pProgram->iInstructionCount = comp.iIzCount;
    if (comp.iIzCount > 0) {
        pProgram->pInstructions = (IzInstruction*)malloc(
            sizeof(IzInstruction) * comp.iIzCount);
        if (pProgram->pInstructions == NULL) {
            free(pProgram);
            compSetError(&comp, "SYNTAX", 0, "out of memory");
            compilerDestroy(&comp);
            return NULL;
        }
        memcpy(pProgram->pInstructions, comp.pIz, sizeof(IzInstruction) * comp.iIzCount);
    }
    pProgram->iEzInstructionCount = comp.iEzCount;
    if (comp.iEzCount > 0) {
        pProgram->pEzInstructions = (EzInstruction*)malloc(
            sizeof(EzInstruction) * comp.iEzCount);
        if (pProgram->pEzInstructions == NULL) {
            IzProgram_Destroy(pProgram);
            compSetError(&comp, "SYNTAX", 0, "out of memory");
            compilerDestroy(&comp);
            return NULL;
        }
        memcpy(pProgram->pEzInstructions, comp.pEz, sizeof(EzInstruction) * comp.iEzCount);
    }

    pProgram->ppGlobalNames = comp.ppGlobalNames;
    pProgram->iGlobalNameCount = comp.iGlobalNameCount;
    comp.ppGlobalNames = NULL;
    comp.iGlobalNameCount = 0;
    pProgram->ppArrayNames = comp.ppArrayNames;
    pProgram->iArrayNameCount = comp.iArrayNameCount;
    comp.ppArrayNames = NULL;
    comp.iArrayNameCount = 0;

    (void)i;
    compilerDestroy(&comp);
    return pProgram;
}

/*================================================
 * Program / opcode names
 *------------------------------------------------
 *================================================*/

static const char* g_IzOpCodeNames[] = {
    "NOP",
    "ASSIGN",
    "ARRAY",
    "SET",
    "GET",
    "JMP",
    "JZ",
    "FOR_INIT",
    "FOR_TEST",
    "FOR_NEXT",
    "BREAK",
    "SUB_ENTER",
    "RET",
    "GOSUB",
    "STOP",
    "POINT",
    "LINE",
    "CLR"
};

const char* IzOpCode_GetName(int iOpCode) {
    int iCount = (int)(sizeof(g_IzOpCodeNames) / sizeof(g_IzOpCodeNames[0]));
    if (iOpCode < 0 || iOpCode >= iCount) return "UNKNOWN";
    return g_IzOpCodeNames[iOpCode];
}

void IzProgram_Destroy(IzProgram* pProgram) {
    int i;
    if (pProgram == NULL) return;
    if (pProgram->pInstructions) free(pProgram->pInstructions);
    if (pProgram->pEzInstructions) free(pProgram->pEzInstructions);
    if (pProgram->ppGlobalNames) {
        for (i = 0; i < pProgram->iGlobalNameCount; ++i) {
            if (pProgram->ppGlobalNames[i]) free(pProgram->ppGlobalNames[i]);
        }
        free(pProgram->ppGlobalNames);
    }
    if (pProgram->ppArrayNames) {
        for (i = 0; i < pProgram->iArrayNameCount; ++i) {
            if (pProgram->ppArrayNames[i]) free(pProgram->ppArrayNames[i]);
        }
        free(pProgram->ppArrayNames);
    }
    free(pProgram);
}
