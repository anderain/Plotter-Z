#include <stdlib.h>
#include <string.h>
#include "rz.h"
#include "ascii_extended_mapping.h"

#define createRenderNode RenderNode_Create

static const struct {
    char* szToken;
    unsigned char ucSpecial;
} SpecialCharMapping[] = {
    { "pi",         PZ_AE_GREEK_pi      },
    { "const_i",    PZ_AE_IMAG_I        },
    { "inf",        PZ_AE_INFINITY      },
    { "dots",       PZ_AE_ELLIPSIS      },
    { "alpha",      PZ_AE_GREEK_alpha   }, 
    { "beta",       PZ_AE_GREEK_beta    }, 
    { "theta",      PZ_AE_GREEK_theta   }, 
    { "lambda",     PZ_AE_GREEK_lambda  }, 
    { "delta",      PZ_AE_GREEK_delta   },
    { "Delta",      PZ_AE_GREEK_DELTA   }, 
    { "omega",      PZ_AE_GREEK_omega   },
    { "Omega",      PZ_AE_GREEK_OMEGA   },
    { NULL,         0x0                 }
};

RenderNode* RenderNode_Create(RenderNodeType iType) {
    RenderNode* pNode = (RenderNode *)malloc(sizeof(RenderNode));

    pNode->iType = iType;
    pNode->sLayout.iWidth = 0;
    pNode->sLayout.iAscent = 0;
    pNode->sLayout.iDescent = 0;

    switch (iType) {
        case RN_TEXT:
            pNode->uData.sText.szText = NULL;
            break;
        case RN_SPECIAL_CHAR:
            break;
        case RN_HORIZONTAL:
            pNode->uData.sHorizontal.pList = vlNewList();  
            break;
        case RN_ENCLOSURE:
            pNode->uData.sEnclosure.bCurve = 1;
            pNode->uData.sEnclosure.pContent = NULL;
            break;
        case RN_STACK:
            pNode->uData.sStack.pTop = NULL;
            pNode->uData.sStack.pBottom = NULL;
            break;
        case RN_ROOT:
            pNode->uData.sRoot.pContent = NULL;
            break;
        case RN_SUPERSCRIPT:
            pNode->uData.sSuperscript.pBody = NULL;
            pNode->uData.sSuperscript.pScript = NULL;
            break;
        case RN_OVERUNDER:
            pNode->uData.sOverunder.pOver = NULL;
            pNode->uData.sOverunder.pBase = NULL;
            pNode->uData.sOverunder.pUnder = NULL;
            break;
        case RN_BIG_SYMBOL:
            pNode->uData.sBigSymbol.iType = ST_NONE;
            break;
        case RN_VERTICAL:
            pNode->uData.sVertical.pList = vlNewList();  
            break;
        case RN_SUBSCRIPT:
            pNode->uData.sSubscript.pBody = NULL;
            pNode->uData.sSubscript.pScript = NULL;
            break;
    }

    return pNode;
}

static void destroyRenderNodeVoidPtr(void* ptr) {
    RenderNode_Destroy((RenderNode *)ptr);
}

static void cleanUpRenderNode(RenderNode* pNode) {
    if (pNode == NULL) {
        return;
    }
    switch (pNode->iType) {
        case RN_TEXT:
            if (pNode->uData.sText.szText) {
                free(pNode->uData.sText.szText);
            }
            break;
        case RN_SPECIAL_CHAR:
            break;
        case RN_HORIZONTAL:
            if (pNode->uData.sHorizontal.pList) {
                vlDestroy(pNode->uData.sHorizontal.pList, destroyRenderNodeVoidPtr);
            }
            break;
        case RN_ENCLOSURE:
            RenderNode_Destroy(pNode->uData.sEnclosure.pContent);
            break;
        case RN_STACK:
            RenderNode_Destroy(pNode->uData.sStack.pTop);
            RenderNode_Destroy(pNode->uData.sStack.pBottom);
            break;
        case RN_ROOT:
            RenderNode_Destroy(pNode->uData.sRoot.pContent);
            break;
        case RN_SUPERSCRIPT:
            RenderNode_Destroy(pNode->uData.sSuperscript.pBody);
            RenderNode_Destroy(pNode->uData.sSuperscript.pScript);
            break;
        case RN_OVERUNDER:
            RenderNode_Destroy(pNode->uData.sOverunder.pOver);
            RenderNode_Destroy(pNode->uData.sOverunder.pBase);
            RenderNode_Destroy(pNode->uData.sOverunder.pUnder);
            break;
        case RN_BIG_SYMBOL:
            pNode->uData.sBigSymbol.iType = ST_NONE;
            break;
        case RN_VERTICAL:
            if (pNode->uData.sVertical.pList) {
                vlDestroy(pNode->uData.sVertical.pList, destroyRenderNodeVoidPtr);
            }
            break;
        case RN_SUBSCRIPT:
            RenderNode_Destroy(pNode->uData.sSubscript.pBody);
            RenderNode_Destroy(pNode->uData.sSubscript.pScript);
            break;
    }
}

void RenderNode_Destroy(RenderNode* pNode) {
    if (pNode == NULL) {
        return;
    }
    cleanUpRenderNode(pNode);
    free(pNode);
}

static void transform(RenderNode* pParentHorz, const FzAstNode* pAstNode);

static void transformUnaryOperator(RenderNode* pParentHorz, const FzAstNode* pAstNode) {
    RenderNode* pTextOperator = createRenderNode(RN_TEXT);
    pTextOperator->uData.sText.szText = Utils_StringDump(FzOperator_GetSymbolById(pAstNode->uData.sUnaryOperator.iOperatorId));
    vlPushBack(pParentHorz->uData.sHorizontal.pList, pTextOperator);
    transform(pParentHorz, pAstNode->uData.sUnaryOperator.pAstOperand);
}

static void transformBinaryOperator(RenderNode* pParentHorz, const FzAstNode* pAstNode) {
    FzOperatorId iOprId = pAstNode->uData.sBinaryOperator.iOperatorId;
    FzAstNode* pAstLeft;
    FzAstNode* pAstRight;
    RenderNode* pRenderNode;

    if (iOprId == OPR_DIV) {
        pRenderNode = createRenderNode(RN_STACK);

        pAstLeft = pAstNode->uData.sBinaryOperator.pAstLeftOperand;
        pAstRight = pAstNode->uData.sBinaryOperator.pAstRightOperand;

        pRenderNode->uData.sStack.pTop = createRenderNode(RN_HORIZONTAL);
        pRenderNode->uData.sStack.pBottom = createRenderNode(RN_HORIZONTAL);

        if (pAstLeft->iType == AST_PAREN) pAstLeft = pAstLeft->uData.sParen.pAstExpr;
        if (pAstRight->iType == AST_PAREN) pAstRight = pAstRight->uData.sParen.pAstExpr;

        transform(pRenderNode->uData.sStack.pTop, pAstLeft);
        transform(pRenderNode->uData.sStack.pBottom, pAstRight);

        vlPushBack(pParentHorz->uData.sHorizontal.pList, pRenderNode);
    }
    else if (iOprId == OPR_POW) {
        FzAstNode* pAstLeft = pAstNode->uData.sBinaryOperator.pAstLeftOperand;
        FzAstNode* pAstRight = pAstNode->uData.sBinaryOperator.pAstRightOperand;

        RenderNode* pRenderNode = createRenderNode(RN_SUPERSCRIPT);

        pRenderNode->uData.sSuperscript.pBody = createRenderNode(RN_HORIZONTAL);
        pRenderNode->uData.sSuperscript.pScript = createRenderNode(RN_HORIZONTAL);

        transform(pRenderNode->uData.sSuperscript.pBody, pAstLeft);
        transform(pRenderNode->uData.sSuperscript.pScript, pAstRight);

        vlPushBack(pParentHorz->uData.sHorizontal.pList, pRenderNode);
    }
    else if (iOprId == OPR_MUL) {
        pRenderNode = createRenderNode(RN_SPECIAL_CHAR);
        pRenderNode->uData.sSpecialChar.c = PZ_AE_MIDDLE_DOT;
        transform(pParentHorz, pAstNode->uData.sBinaryOperator.pAstLeftOperand);
        vlPushBack(pParentHorz->uData.sHorizontal.pList, pRenderNode);
        transform(pParentHorz, pAstNode->uData.sBinaryOperator.pAstRightOperand);
    }
    else {
        if (iOprId == OPR_GTEQ) {
            pRenderNode = createRenderNode(RN_SPECIAL_CHAR);
            pRenderNode->uData.sSpecialChar.c = PZ_AE_GEQ;
        }
        else if (iOprId == OPR_LTEQ) {
            pRenderNode = createRenderNode(RN_SPECIAL_CHAR);
            pRenderNode->uData.sSpecialChar.c = PZ_AE_LEQ;
        }
        else {
            pRenderNode = createRenderNode(RN_TEXT);
            pRenderNode->uData.sText.szText = Utils_StringDump(FzOperator_GetSymbolById(iOprId));
        }
        transform(pParentHorz, pAstNode->uData.sBinaryOperator.pAstLeftOperand);
        vlPushBack(pParentHorz->uData.sHorizontal.pList, pRenderNode);
        transform(pParentHorz, pAstNode->uData.sBinaryOperator.pAstRightOperand);
    }
}

static void transformVariable(RenderNode* pParentHorz, const FzAstNode* pAstNode) {
    unsigned char ucSpecialChar = 0;
    int i;
    RenderNode* pRenderNode;

    for (i = 0; SpecialCharMapping[i].szToken != NULL; ++i) {
        if (Utils_StringViewEqual(&pAstNode->uData.sVariable.svName, SpecialCharMapping[i].szToken)) {
            ucSpecialChar = SpecialCharMapping[i].ucSpecial;
        }
    }
    if (ucSpecialChar > 0) {
        pRenderNode = createRenderNode(RN_SPECIAL_CHAR);
        pRenderNode->uData.sSpecialChar.c = ucSpecialChar;
        vlPushBack(pParentHorz->uData.sHorizontal.pList, pRenderNode);
    }
    else {
        pRenderNode = createRenderNode(RN_TEXT);
        pRenderNode->uData.sText.szText = Utils_StringViewDump(&pAstNode->uData.sVariable.svName);
        vlPushBack(pParentHorz->uData.sHorizontal.pList, pRenderNode);
    }
}

static void transformBigSymbol(RenderNode* pParentHorz, const FzAstNode* pAstNode, const StringView* psvFuncName) {
    RenderNode* pOverunder = createRenderNode(RN_OVERUNDER);
    RenderNode* pOver = createRenderNode(RN_HORIZONTAL);
    RenderNode* pSymbol = createRenderNode(RN_BIG_SYMBOL);
    RenderNode* pEqual = createRenderNode(RN_SPECIAL_CHAR);
    RenderNode* pUnder = createRenderNode(RN_HORIZONTAL);
    RenderNode* pRemaining = createRenderNode(RN_ENCLOSURE);
    VlistNode* pArg1st = pAstNode->uData.sFunctionCall.pListArguments->pHead;
    VlistNode* pArg2nd = pArg1st->pNext;
    VlistNode* pArg3rd = pArg2nd->pNext;
    VlistNode* pArg4th = pArg3rd->pNext;

    switch (psvFuncName->pBegin[0]) {
        case 's': pSymbol->uData.sBigSymbol.iType = ST_SUM; break;
        case 'p': pSymbol->uData.sBigSymbol.iType = ST_PRD; break;
        default: pSymbol->uData.sBigSymbol.iType = ST_NONE;
    }

    /* Under part: [var] [=] [expr] */
    transform(pUnder, (const FzAstNode *)pArg1st->pData);
    pEqual->uData.sSpecialChar.c = '=';
    vlPushBack(pUnder->uData.sHorizontal.pList, pEqual);
    transform(pUnder, (const FzAstNode *)pArg2nd->pData);

    /* Over part: [expr] */
    transform(pOver, (const FzAstNode *)pArg3rd->pData);

    pOverunder->uData.sOverunder.pBase = pSymbol;
    pOverunder->uData.sOverunder.pOver = pOver;
    pOverunder->uData.sOverunder.pUnder = pUnder;

    vlPushBack(pParentHorz->uData.sHorizontal.pList, pOverunder);

    /* 4th argument as remaining */
    pRemaining->uData.sEnclosure.pContent = createRenderNode(RN_HORIZONTAL);
    transform(pRemaining->uData.sEnclosure.pContent, (const FzAstNode *)pArg4th->pData);
    vlPushBack(pParentHorz->uData.sHorizontal.pList, pRemaining);
}

static void transformDefiniteIntegral(RenderNode* pParentHorz, const FzAstNode* pAstNode) {
    RenderNode* pOverunder = createRenderNode(RN_OVERUNDER);
    RenderNode* pOver = createRenderNode(RN_HORIZONTAL);
    RenderNode* pSymbol = createRenderNode(RN_BIG_SYMBOL);
    RenderNode* pUnder = createRenderNode(RN_HORIZONTAL);
    RenderNode* pRemaining = createRenderNode(RN_HORIZONTAL);
    RenderNode* pAppended = createRenderNode(RN_HORIZONTAL);
    RenderNode* pCharD = createRenderNode(RN_SPECIAL_CHAR);

    VlistNode* pArg1st = pAstNode->uData.sFunctionCall.pListArguments->pHead;
    VlistNode* pArg2nd = pArg1st->pNext;
    VlistNode* pArg3rd = pArg2nd->pNext;
    VlistNode* pArg4th = pArg3rd->pNext;

    pSymbol->uData.sBigSymbol.iType = ST_INT;

    /* Under part */
    transform(pUnder, (const FzAstNode *)pArg2nd->pData);

    /* Over part: [expr] */
    transform(pOver, (const FzAstNode *)pArg3rd->pData);

    pOverunder->uData.sOverunder.pBase = pSymbol;
    pOverunder->uData.sOverunder.pOver = pOver;
    pOverunder->uData.sOverunder.pUnder = pUnder;

    vlPushBack(pParentHorz->uData.sHorizontal.pList, pOverunder);

    /* 4th argument as remaining */
    transform(pRemaining, (const FzAstNode *)pArg4th->pData);
    vlPushBack(pParentHorz->uData.sHorizontal.pList, pRemaining);

    /* [d][var] */
    pCharD->uData.sSpecialChar.c = 'd';
    vlPushBack(pAppended->uData.sHorizontal.pList, pCharD);
    transform(pAppended, (const FzAstNode *)pArg1st->pData);
    vlPushBack(pParentHorz->uData.sHorizontal.pList, pAppended);
}

static void transformIndefiniteIntegral(RenderNode* pParentHorz, const FzAstNode* pAstNode) {
    RenderNode* pOverunder = createRenderNode(RN_OVERUNDER);
    RenderNode* pSymbol = createRenderNode(RN_BIG_SYMBOL);
    RenderNode* pRemaining = createRenderNode(RN_HORIZONTAL);
    RenderNode* pAppended = createRenderNode(RN_HORIZONTAL);
    RenderNode* pCharD = createRenderNode(RN_SPECIAL_CHAR);

    VlistNode* pArg1st = pAstNode->uData.sFunctionCall.pListArguments->pHead;
    VlistNode* pArg2nd = pArg1st->pNext;

    pSymbol->uData.sBigSymbol.iType = ST_INT;

    pOverunder->uData.sOverunder.pBase = pSymbol;
    pOverunder->uData.sOverunder.pOver = NULL;
    pOverunder->uData.sOverunder.pUnder = NULL;

    vlPushBack(pParentHorz->uData.sHorizontal.pList, pOverunder);

    /* 4th argument as remaining */
    transform(pRemaining, (const FzAstNode *)pArg2nd->pData);
    vlPushBack(pParentHorz->uData.sHorizontal.pList, pRemaining);

    /* [d][var] */
    pCharD->uData.sSpecialChar.c = 'd';
    vlPushBack(pAppended->uData.sHorizontal.pList, pCharD);
    transform(pAppended, (const FzAstNode *)pArg1st->pData);
    vlPushBack(pParentHorz->uData.sHorizontal.pList, pAppended);
}

static void transformDerivative(RenderNode* pParentHorz, const FzAstNode* pAstNode, int bNumeric) {
    VlistNode* pArg1st = pAstNode->uData.sFunctionCall.pListArguments->pHead;
    VlistNode* pArg2nd = pArg1st->pNext;
    const FzAstNode* pAstExpr;
    RenderNode* pDerivative = createRenderNode(RN_HORIZONTAL);
    RenderNode* pStack = createRenderNode(RN_STACK);
    RenderNode* pTop = createRenderNode(RN_HORIZONTAL);
    RenderNode* pBottom = createRenderNode(RN_HORIZONTAL);
    RenderNode* pOperand = createRenderNode(RN_ENCLOSURE);
    RenderNode* pCharDTop = createRenderNode(RN_SPECIAL_CHAR);
    RenderNode* pCharDBottom = createRenderNode(RN_SPECIAL_CHAR);

    /* Numerator: [d] */
    pCharDTop->uData.sSpecialChar.c = 'd';
    vlPushBack(pTop->uData.sHorizontal.pList, pCharDTop);

    /* Denominator: [d][var] */
    pCharDBottom->uData.sSpecialChar.c = 'd';
    vlPushBack(pBottom->uData.sHorizontal.pList, pCharDBottom);
    transform(pBottom, (const FzAstNode *)pArg1st->pData);

    pStack->uData.sStack.pTop = pTop;
    pStack->uData.sStack.pBottom = pBottom;
    vlPushBack(pDerivative->uData.sHorizontal.pList, pStack);

    /* Operand: ([expr]) */
    pAstExpr = bNumeric ?
        (const FzAstNode *)pArg2nd->pNext->pData :
        (const FzAstNode *)pArg2nd->pData;
    if (pAstExpr->iType == AST_PAREN) {
        pAstExpr = pAstExpr->uData.sParen.pAstExpr;
    }
    pOperand->uData.sEnclosure.pContent = createRenderNode(RN_HORIZONTAL);
    transform(pOperand->uData.sEnclosure.pContent, pAstExpr);
    vlPushBack(pDerivative->uData.sHorizontal.pList, pOperand);

    if (!bNumeric) {
        vlPushBack(pParentHorz->uData.sHorizontal.pList, pDerivative);
    }
    else {
        /* Subscript: [|][var][=][val] */
        RenderNode* pSubscript = createRenderNode(RN_SUBSCRIPT);
        RenderNode* pScript = createRenderNode(RN_HORIZONTAL);
        RenderNode* pBar = createRenderNode(RN_SPECIAL_CHAR);
        RenderNode* pEqual = createRenderNode(RN_SPECIAL_CHAR);

        pBar->uData.sSpecialChar.c = '|';
        pEqual->uData.sSpecialChar.c = '=';
        vlPushBack(pScript->uData.sHorizontal.pList, pBar);
        transform(pScript, (const FzAstNode *)pArg1st->pData);
        vlPushBack(pScript->uData.sHorizontal.pList, pEqual);
        transform(pScript, (const FzAstNode *)pArg2nd->pData);

        pSubscript->uData.sSubscript.pBody = pDerivative;
        pSubscript->uData.sSubscript.pScript = pScript;
        vlPushBack(pParentHorz->uData.sHorizontal.pList, pSubscript);
    }
}

static void transformLimitLike(RenderNode* pParentHorz, const FzAstNode* pAstNode, const StringView* psvFuncName) {
    RenderNode* pOverunder = createRenderNode(RN_OVERUNDER);
    RenderNode* pLimitText = createRenderNode(RN_TEXT);
    RenderNode* pArrow = createRenderNode(RN_SPECIAL_CHAR);
    RenderNode* pUnder = createRenderNode(RN_HORIZONTAL);
    RenderNode* pRemaining = createRenderNode(RN_ENCLOSURE);

    VlistNode* pArg1st = pAstNode->uData.sFunctionCall.pListArguments->pHead;
    VlistNode* pArg2nd = pArg1st->pNext;
    VlistNode* pArg3rd = pArg2nd->pNext;
    
    pLimitText->uData.sText.szText = Utils_StringViewDump(psvFuncName);

    /* Under part: [var] [->] [expr] */
    transform(pUnder, (const FzAstNode *)pArg1st->pData);
    pArrow->uData.sSpecialChar.c = PZ_AE_ARROW_RIGHT;
    vlPushBack(pUnder->uData.sHorizontal.pList, pArrow);
    transform(pUnder, (const FzAstNode *)pArg2nd->pData);

    pOverunder->uData.sOverunder.pBase = pLimitText;
    pOverunder->uData.sOverunder.pOver = NULL;
    pOverunder->uData.sOverunder.pUnder = pUnder;

    vlPushBack(pParentHorz->uData.sHorizontal.pList, pOverunder);

    /* 4th argument as remaining */
    pRemaining->uData.sEnclosure.pContent = createRenderNode(RN_HORIZONTAL);
    transform(pRemaining->uData.sEnclosure.pContent, (const FzAstNode *)pArg3rd->pData);
    vlPushBack(pParentHorz->uData.sHorizontal.pList, pRemaining);
}

static void transformPlainFunction(RenderNode* pParentHorz, const FzAstNode* pAstNode) {
    VlistNode* pParam = NULL;
    RenderNode* pFuncName = createRenderNode(RN_TEXT);
    RenderNode* pEnclosureNode = createRenderNode(RN_ENCLOSURE);
    RenderNode* pChildHorz = createRenderNode(RN_HORIZONTAL);

    pFuncName->uData.sText.szText = Utils_StringViewDump(&pAstNode->uData.sFunctionCall.svFunction);
    vlPushBack(pParentHorz->uData.sHorizontal.pList, pFuncName);

    pEnclosureNode->uData.sEnclosure.pContent = pChildHorz;
    for (
        pParam = pAstNode->uData.sFunctionCall.pListArguments->pHead;
        pParam != NULL;
        pParam = pParam->pNext
    ) {
        transform(pChildHorz, (const FzAstNode *)pParam->pData);
        if (pParam->pNext != NULL) { /* Not last parameter */
            RenderNode* pSpecialCharNode = createRenderNode(RN_SPECIAL_CHAR);
            pSpecialCharNode->uData.sSpecialChar.c = ',';
            vlPushBack(pChildHorz->uData.sHorizontal.pList, pSpecialCharNode);
        }
    }
    vlPushBack(pParentHorz->uData.sHorizontal.pList, pEnclosureNode);
}

static void transformLogBase(RenderNode* pParentHorz, const FzAstNode* pAstNode) {
    VlistNode* pArg1st = pAstNode->uData.sFunctionCall.pListArguments->pHead;
    VlistNode* pArg2nd = pArg1st->pNext;
    RenderNode* pSubscript = createRenderNode(RN_SUBSCRIPT);
    RenderNode* pBody = createRenderNode(RN_TEXT);
    RenderNode* pScript = createRenderNode(RN_HORIZONTAL);
    RenderNode* pArgument = createRenderNode(RN_ENCLOSURE);

    pBody->uData.sText.szText = Utils_StringDump("log");
    transform(pScript, (const FzAstNode *)pArg1st->pData);

    pSubscript->uData.sSubscript.pBody = pBody;
    pSubscript->uData.sSubscript.pScript = pScript;
    vlPushBack(pParentHorz->uData.sHorizontal.pList, pSubscript);

    pArgument->uData.sEnclosure.pContent = createRenderNode(RN_HORIZONTAL);
    transform(pArgument->uData.sEnclosure.pContent, (const FzAstNode *)pArg2nd->pData);
    vlPushBack(pParentHorz->uData.sHorizontal.pList, pArgument);
}

static void transformFunctionCall(RenderNode* pParentHorz, const FzAstNode* pAstNode) {
    const StringView* psvFuncName = &pAstNode->uData.sFunctionCall.svFunction;
    int iNumArg = pAstNode->uData.sFunctionCall.pListArguments->iSize;
    RenderNode* pRenderNode;
    const FzAstNode* pAstFirstArg;

    if (iNumArg == 1) {
        pAstFirstArg = (const FzAstNode *)pAstNode->uData.sFunctionCall.pListArguments->pHead->pData;
    }

    if (Utils_StringViewEqual(psvFuncName, "sqr") && iNumArg == 1) {
        pRenderNode = createRenderNode(RN_ROOT);
        pRenderNode->uData.sRoot.pContent = createRenderNode(RN_HORIZONTAL);
        transform(pRenderNode->uData.sRoot.pContent, pAstFirstArg);

        vlPushBack(pParentHorz->uData.sHorizontal.pList, pRenderNode);
    }
    else if (Utils_StringViewEqual(psvFuncName, "exp") && iNumArg == 1) {
        pRenderNode = createRenderNode(RN_SUPERSCRIPT);

        pRenderNode->uData.sSuperscript.pBody = createRenderNode(RN_SPECIAL_CHAR);
        pRenderNode->uData.sSuperscript.pScript = createRenderNode(RN_HORIZONTAL);

        pRenderNode->uData.sSuperscript.pBody->uData.sSpecialChar.c = PZ_AE_EXP_E;
        transform(pRenderNode->uData.sSuperscript.pScript, pAstFirstArg);

        vlPushBack(pParentHorz->uData.sHorizontal.pList, pRenderNode);
    }
    else if (Utils_StringViewEqual(psvFuncName, "abs") && iNumArg == 1) {
        pRenderNode = createRenderNode(RN_ENCLOSURE);

        pRenderNode->uData.sEnclosure.pContent = createRenderNode(RN_HORIZONTAL);
        transform(pRenderNode->uData.sEnclosure.pContent, pAstFirstArg);

        pRenderNode->uData.sEnclosure.bCurve = 0;
        vlPushBack(pParentHorz->uData.sHorizontal.pList, pRenderNode);
    }
    else if ((
        Utils_StringViewEqual(psvFuncName, "sum") ||
        Utils_StringViewEqual(psvFuncName, "prd")
    ) && iNumArg == 4) {
        transformBigSymbol(pParentHorz, pAstNode, psvFuncName);
    }
    else if (Utils_StringViewEqual(psvFuncName, "int") && iNumArg == 4) {
        transformDefiniteIntegral(pParentHorz, pAstNode);
    }
    else if (Utils_StringViewEqual(psvFuncName, "int") && iNumArg == 2) {
        transformIndefiniteIntegral(pParentHorz, pAstNode);
        
    }
    else if (Utils_StringViewEqual(psvFuncName, "dif") && iNumArg == 2) {
        transformDerivative(pParentHorz, pAstNode, 0);
    }
    else if (Utils_StringViewEqual(psvFuncName, "dif") && iNumArg == 3) {
        transformDerivative(pParentHorz, pAstNode, 1);
    }
    else if (Utils_StringViewEqual(psvFuncName, "log") && iNumArg == 2) {
        transformLogBase(pParentHorz, pAstNode);
    }
    else if (Utils_StringViewEqual(psvFuncName, "lim") && iNumArg == 3) {
        transformLimitLike(pParentHorz, pAstNode, psvFuncName);
    }
    else {
        transformPlainFunction(pParentHorz, pAstNode);
    }
}

static void transform(RenderNode* pParentHorz, const FzAstNode* pAstNode) {
    RenderNode* pRenderNode;

    switch (pAstNode->iType){
        case AST_UNARY_OPERATOR: {
            transformUnaryOperator(pParentHorz, pAstNode);
            break;
        }
        case AST_BINARY_OPERATOR: {
            transformBinaryOperator(pParentHorz, pAstNode);
            break;
        }
        case AST_PAREN: {
            pRenderNode = createRenderNode(RN_ENCLOSURE);
            pRenderNode->uData.sEnclosure.pContent = createRenderNode(RN_HORIZONTAL);
            transform(pRenderNode->uData.sEnclosure.pContent, pAstNode->uData.sParen.pAstExpr);
            vlPushBack(pParentHorz->uData.sHorizontal.pList, pRenderNode);
            break;
        }
        case AST_LITERAL_NUMERIC: {
            pRenderNode = createRenderNode(RN_TEXT);
            pRenderNode->uData.sText.szText = Utils_StringViewDump(&pAstNode->uData.sLiteralNumeric.svNumber);
            vlPushBack(pParentHorz->uData.sHorizontal.pList, pRenderNode);
            break;
        }
        case AST_VARIABLE: {
            transformVariable(pParentHorz, pAstNode);
            break;
        }
        case AST_FUNCTION_CALL: {
            transformFunctionCall(pParentHorz, pAstNode);
            break;
        }
        default:
            break;
    }
}

static void reduceHorizontal(RenderNode* pNode) {
    switch (pNode->iType) {
        case RN_HORIZONTAL: {
            VlistNode* pListNode;
            for (
                pListNode = pNode->uData.sHorizontal.pList->pHead;
                pListNode != NULL;
                pListNode = pListNode->pNext
            ) {
                reduceHorizontal((RenderNode *)pListNode->pData);
            }
            /* Only one child, reduce */
            if (pNode->uData.sHorizontal.pList->iSize == 1) {
                RenderNode* pOnlyChild = (RenderNode *)vlPopBack(pNode->uData.sHorizontal.pList);
                cleanUpRenderNode(pNode);
                memcpy(pNode, pOnlyChild, sizeof(RenderNode));
                free(pOnlyChild);
            }
            break;
        }
        case RN_ENCLOSURE:
            reduceHorizontal(pNode->uData.sEnclosure.pContent);
            break;
        case RN_STACK:
            reduceHorizontal(pNode->uData.sStack.pTop);
            reduceHorizontal(pNode->uData.sStack.pBottom);
            break;
        case RN_ROOT:
            reduceHorizontal(pNode->uData.sRoot.pContent);
            break;
        case RN_SUPERSCRIPT:
            reduceHorizontal(pNode->uData.sSuperscript.pBody);
            reduceHorizontal(pNode->uData.sSuperscript.pScript);
            break;
        case RN_SUBSCRIPT:
            reduceHorizontal(pNode->uData.sSubscript.pBody);
            reduceHorizontal(pNode->uData.sSubscript.pScript);
            break;
        case RN_VERTICAL: {
            VlistNode* pListNode;
            for (
                pListNode = pNode->uData.sVertical.pList->pHead;
                pListNode != NULL;
                pListNode = pListNode->pNext
            ) {
                reduceHorizontal((RenderNode *)pListNode->pData);
            }
            break;
        }
        default:
            break;
    }
}

RenderNode* Render_Transform(const FzAstNode* pAstNode, const char* szPrefix, const char* szSuffix) {
    RenderNode* pHorz = createRenderNode(RN_HORIZONTAL);
    transform(pHorz, pAstNode);
    if (szPrefix != NULL) {
        RenderNode* pPrefix = RenderNode_Create(RN_TEXT);
        pPrefix->uData.sText.szText = Utils_StringDump(szPrefix);
        vlPushFront(pHorz->uData.sHorizontal.pList, pPrefix);
    }
    if (szSuffix != NULL) {
        RenderNode* pSuffix = RenderNode_Create(RN_TEXT);
        pSuffix->uData.sText.szText = Utils_StringDump(szSuffix);
        vlPushBack(pHorz->uData.sHorizontal.pList, pSuffix);
    }
    reduceHorizontal(pHorz);
    return pHorz;
}
