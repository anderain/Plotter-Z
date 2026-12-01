#include <stdlib.h>
#include "ez.h"
#include "../common/constants.h"

#define PUSH    1
#define POP     -1

typedef struct {
    int iStackMax;
    int iStackSize;
    int iInstructionLength;
} EstimationContext;

static void estimateOperandStack(EstimationContext* pCtx, int iAction) {
    if (iAction == PUSH) {
        pCtx->iStackSize++;
        if (pCtx->iStackMax < pCtx->iStackSize) {
            pCtx->iStackMax = pCtx->iStackSize;
        }
    }
    else if (iAction == POP) {
        pCtx->iStackSize--;
    }
}

static void estimateAddInstruction(EstimationContext* pCtx) {
    pCtx->iInstructionLength++;
}

static EzError estimateAndCheck(EzMachine* pVm, const FzAstNode* pAstNode, EstimationContext* pCtx, char* szErrorContent) {
    EzError iErrorCode;

    switch (pAstNode->iType) {
        default:
        case AST_EMPTY:
            break;
        case AST_LITERAL_NUMERIC:
            estimateAddInstruction(pCtx);
            estimateOperandStack(pCtx, PUSH);
            break;
        case AST_VARIABLE:
            /* Check if variable exist */
            if (EzMachine_GetVariableIndexByView(pVm, &pAstNode->uData.sVariable.svName) < 0) {
                Utils_StringViewCopyToBuffer(szErrorContent, EZ_ERROR_CONTENT_LENGTH, &pAstNode->uData.sVariable.svName);
                return EZERR_VARIABLE_UNDEFINED;
            }
            estimateAddInstruction(pCtx);
            estimateOperandStack(pCtx, PUSH);
            break;
        case AST_UNARY_OPERATOR:
            iErrorCode = estimateAndCheck(pVm, pAstNode->uData.sUnaryOperator.pAstOperand, pCtx, szErrorContent);
            if (iErrorCode) return iErrorCode;
            estimateAddInstruction(pCtx);
            estimateOperandStack(pCtx, POP);
            estimateOperandStack(pCtx, PUSH);
            break;
        case AST_BINARY_OPERATOR:
            iErrorCode = estimateAndCheck(pVm, pAstNode->uData.sBinaryOperator.pAstLeftOperand, pCtx, szErrorContent);
            if (iErrorCode) return iErrorCode;
            iErrorCode = estimateAndCheck(pVm, pAstNode->uData.sBinaryOperator.pAstRightOperand, pCtx, szErrorContent);
            if (iErrorCode) return iErrorCode;
            estimateOperandStack(pCtx, POP);
            estimateOperandStack(pCtx, POP);
            estimateAddInstruction(pCtx);
            estimateOperandStack(pCtx, PUSH);
            break;
        case AST_PAREN:
            iErrorCode = estimateAndCheck(pVm, pAstNode->uData.sParen.pAstExpr, pCtx, szErrorContent);
            if (iErrorCode) return iErrorCode;
            break;
        case AST_FUNCTION_CALL: {
            VlistNode*  pListNode;
            const PzFuncMeta* pFuncMeta;
            const StringView* psvFuncName = &pAstNode->uData.sFunctionCall.svFunction;
            Vlist* pListArgs = pAstNode->uData.sFunctionCall.pListArguments;
            int bIsIntegral = Utils_StringViewEqual(psvFuncName, "int");
            int bIsSum = Utils_StringViewEqual(psvFuncName, "sum");
            int bIsProduct = Utils_StringViewEqual(psvFuncName, "prd");
            int bIsBounded = bIsIntegral || bIsSum || bIsProduct;
            int bIsDerivative = Utils_StringViewEqual(psvFuncName, "dif");
            int i;

            /* Numerical calculus has special argument semantics */
            if (bIsBounded || bIsDerivative) {
                VlistNode* pArg1st;
                VlistNode* pArg2nd;
                VlistNode* pArg3rd;
                VlistNode* pArgExpr;
                const FzAstNode* pAstVar;
                int iStackBase;

                if (pListArgs->iSize != (bIsBounded ? 4 : 3)) {
                    Utils_StringViewCopyToBuffer(szErrorContent, EZ_ERROR_CONTENT_LENGTH, psvFuncName);
                    return EZERR_FUNCTION_PARAM_MISMATCH;
                }

                pArg1st = pListArgs->pHead;
                pArg2nd = pArg1st->pNext;
                pArg3rd = pArg2nd->pNext;
                pArgExpr = bIsBounded ? pArg3rd->pNext : pArg3rd;
                pAstVar = (const FzAstNode *)pArg1st->pData;
                iStackBase = pCtx->iStackSize;

                if (pAstVar->iType != AST_VARIABLE) {
                    Utils_StringViewCopyToBuffer(szErrorContent, EZ_ERROR_CONTENT_LENGTH, psvFuncName);
                    return EZERR_FUNCTION_PARAM_MISMATCH;
                }
                if (EzMachine_GetVariableIndexByView(pVm, &pAstVar->uData.sVariable.svName) < 0) {
                    Utils_StringViewCopyToBuffer(szErrorContent, EZ_ERROR_CONTENT_LENGTH, &pAstVar->uData.sVariable.svName);
                    return EZERR_VARIABLE_UNDEFINED;
                }

                /* Lower / value */
                iErrorCode = estimateAndCheck(pVm, (FzAstNode *)pArg2nd->pData, pCtx, szErrorContent);
                if (iErrorCode) return iErrorCode;

                if (bIsBounded) {
                    /* Upper bound */
                    iErrorCode = estimateAndCheck(pVm, (FzAstNode *)pArg3rd->pData, pCtx, szErrorContent);
                    if (iErrorCode) return iErrorCode;
                }

                estimateAddInstruction(pCtx);
                pCtx->iStackSize = iStackBase;

                iErrorCode = estimateAndCheck(pVm, (FzAstNode *)pArgExpr->pData, pCtx, szErrorContent);
                if (iErrorCode) return iErrorCode;
                break;
            }

            /* log(m, n) uses the base form */
            if (Utils_StringViewEqual(psvFuncName, "log") && pListArgs->iSize == 2) {
                VlistNode* pArg1st = pListArgs->pHead;
                VlistNode* pArg2nd = pArg1st->pNext;

                iErrorCode = estimateAndCheck(pVm, (FzAstNode *)pArg1st->pData, pCtx, szErrorContent);
                if (iErrorCode) return iErrorCode;
                iErrorCode = estimateAndCheck(pVm, (FzAstNode *)pArg2nd->pData, pCtx, szErrorContent);
                if (iErrorCode) return iErrorCode;

                estimateOperandStack(pCtx, POP);
                estimateOperandStack(pCtx, POP);
                estimateAddInstruction(pCtx);
                estimateOperandStack(pCtx, PUSH);
                break;
            }

            /* Check if function exist */
            pFuncMeta = Constant_GetFunctionMetadataByView(psvFuncName);
            if (pFuncMeta == NULL) {
                Utils_StringViewCopyToBuffer(szErrorContent, EZ_ERROR_CONTENT_LENGTH, psvFuncName);
                return EZERR_FUNCTION_UNDEFINED;
            }

            /* Check if the number of parameters is correct */
            if (pFuncMeta->iNumArguments != pAstNode->uData.sFunctionCall.pListArguments->iSize) {
                Utils_StringViewCopyToBuffer(szErrorContent, EZ_ERROR_CONTENT_LENGTH, &pAstNode->uData.sFunctionCall.svFunction);
                return EZERR_FUNCTION_PARAM_MISMATCH;
            }

            for (
                pListNode = pAstNode->uData.sFunctionCall.pListArguments->pHead;
                pListNode != NULL;
                pListNode = pListNode->pNext
            ) {
                iErrorCode = estimateAndCheck(pVm, (FzAstNode *)pListNode->pData, pCtx, szErrorContent);
                if (iErrorCode) return iErrorCode;
            }
            for (i = 0; i < pAstNode->uData.sFunctionCall.pListArguments->iSize; ++i) {
                estimateOperandStack(pCtx, POP);
            }
            estimateAddInstruction(pCtx);
            estimateOperandStack(pCtx, PUSH);
            break;
        }
    }

    return EZERR_NONE;
}

static void addInstructionPushImmediate(EzMachine* pVm, PZ_FLOAT fValue) {
    EzInstruction* pInst = pVm->pInstructions + pVm->iInstructionCur;

    pInst->iOpCode = EZOP_PUSH_IMD;
    pInst->uData.fImmediate = fValue;

    pVm->iInstructionCur++;
}

static void addInstructionPushVariable(EzMachine* pVm, int iVarIndex) {
    EzInstruction* pInst = pVm->pInstructions + pVm->iInstructionCur;

    pInst->iOpCode = EZOP_PUSH_VAR;
    pInst->uData.iVarIndex = iVarIndex;

    pVm->iInstructionCur++;
}

static void addInstructionOperator(EzMachine* pVm, FzOperatorId iOprId) {
    EzInstruction* pInst = pVm->pInstructions + pVm->iInstructionCur;
    EzOpCode iCode = EZOP_NOP;

    switch (iOprId) {
        case OPR_NEG:   iCode = EZOP_NEG;       break;
        case OPR_ADD:   iCode = EZOP_ADD;       break;
        case OPR_SUB:   iCode = EZOP_SUB;       break;
        case OPR_MUL:   iCode = EZOP_MUL;       break;
        case OPR_DIV:   iCode = EZOP_DIV;       break;
        case OPR_POW:   iCode = EZOP_POW;       break;
        case OPR_INTDIV:iCode = EZOP_INTDIV;    break;
        case OPR_MOD:   iCode = EZOP_MOD;       break;
        case OPR_NOT:   iCode = EZOP_NOT;       break;
        case OPR_AND:   iCode = EZOP_AND;       break;
        case OPR_OR:    iCode = EZOP_OR;        break;
        case OPR_EQUAL: iCode = EZOP_EQUAL;     break;
        case OPR_NEQ:   iCode = EZOP_NEQ;       break;
        case OPR_GT:    iCode = EZOP_GT;        break;
        case OPR_LT:    iCode = EZOP_LT;        break;
        case OPR_GTEQ:  iCode = EZOP_GTEQ;      break;
        case OPR_LTEQ:  iCode = EZOP_LTEQ;      break;
        default:
        case OPR_NONE:  iCode = EZOP_NOP;       break;
    }

    pInst->iOpCode = iCode;
    pInst->uData.iNop = 0;

    pVm->iInstructionCur++;
}

static void addInstructionFunctionCall(EzMachine* pVm, int iFuncIndex) {
    EzInstruction* pInst = pVm->pInstructions + pVm->iInstructionCur;

    pInst->iOpCode = EZOP_FUNC;
    pInst->uData.iFuncIndex = iFuncIndex;

    pVm->iInstructionCur++;
}

static int addInstructionSubProgram(EzMachine* pVm, EzOpCode iOpCode, int iVarIndex) {
    EzInstruction* pInst = pVm->pInstructions + pVm->iInstructionCur;
    int iIndex = pVm->iInstructionCur;

    pInst->iOpCode = iOpCode;
    pInst->uData.sSubProgram.iVarIndex = iVarIndex;
    pInst->uData.sSubProgram.iStart = 0;
    pInst->uData.sSubProgram.iEnd = 0;

    pVm->iInstructionCur++;
    return iIndex;
}

static void compile(EzMachine* pVm, const FzAstNode* pAstNode);
static void compileBoundedSubProgram(EzMachine* pVm, const FzAstNode* pAstNode, EzOpCode iOpCode);
static void compileDerivative(EzMachine* pVm, const FzAstNode* pAstNode);

static void compile(EzMachine* pVm, const FzAstNode* pAstNode) {
    switch (pAstNode->iType) {
        default:
        case AST_EMPTY:
            break;
        case AST_LITERAL_NUMERIC: {
            char szBuf[50];
            Utils_StringViewCopyToBuffer(szBuf, sizeof(szBuf), &pAstNode->uData.sLiteralNumeric.svNumber);
            addInstructionPushImmediate(pVm, (PZ_FLOAT)Utils_Atof(szBuf));
            break;
        }
        case AST_VARIABLE:
            addInstructionPushVariable(pVm, EzMachine_GetVariableIndexByView(pVm, &pAstNode->uData.sVariable.svName));
            break;
        case AST_UNARY_OPERATOR:
            compile(pVm, pAstNode->uData.sUnaryOperator.pAstOperand);
            addInstructionOperator(pVm, pAstNode->uData.sUnaryOperator.iOperatorId);
            break;
        case AST_BINARY_OPERATOR:
            compile(pVm, pAstNode->uData.sBinaryOperator.pAstLeftOperand);
            compile(pVm, pAstNode->uData.sBinaryOperator.pAstRightOperand);
            addInstructionOperator(pVm, pAstNode->uData.sBinaryOperator.iOperatorId);
            break;
        case AST_PAREN:
            compile(pVm, pAstNode->uData.sParen.pAstExpr);
            break;
        case AST_FUNCTION_CALL: {
            VlistNode* pListNode;
            const PzFuncMeta* pFuncMeta;
            const StringView* psvFuncName = &pAstNode->uData.sFunctionCall.svFunction;

            if (Utils_StringViewEqual(psvFuncName, "int")) {
                compileBoundedSubProgram(pVm, pAstNode, EZOP_INT);
                break;
            }
            if (Utils_StringViewEqual(psvFuncName, "sum")) {
                compileBoundedSubProgram(pVm, pAstNode, EZOP_SUM);
                break;
            }
            if (Utils_StringViewEqual(psvFuncName, "prd")) {
                compileBoundedSubProgram(pVm, pAstNode, EZOP_PRD);
                break;
            }
            if (Utils_StringViewEqual(psvFuncName, "dif")) {
                compileDerivative(pVm, pAstNode);
                break;
            }
            if (Utils_StringViewEqual(psvFuncName, "log") &&
                pAstNode->uData.sFunctionCall.pListArguments->iSize == 2) {
                VlistNode* pArg1st = pAstNode->uData.sFunctionCall.pListArguments->pHead;
                VlistNode* pArg2nd = pArg1st->pNext;

                compile(pVm, (const FzAstNode *)pArg1st->pData);
                compile(pVm, (const FzAstNode *)pArg2nd->pData);
                addInstructionFunctionCall(pVm, PZF_LOG_BASE);
                break;
            }

            pFuncMeta = Constant_GetFunctionMetadataByView(psvFuncName);
            for (
                pListNode = pAstNode->uData.sFunctionCall.pListArguments->pHead;
                pListNode != NULL;
                pListNode = pListNode->pNext
            ) {
                compile(pVm, (FzAstNode *)pListNode->pData);
            }
            addInstructionFunctionCall(pVm, pFuncMeta->iIndex);
            break;
        }
    }
}

static void compileBoundedSubProgram(EzMachine* pVm, const FzAstNode* pAstNode, EzOpCode iOpCode) {
    VlistNode* pArg1st = pAstNode->uData.sFunctionCall.pListArguments->pHead;
    VlistNode* pArg2nd = pArg1st->pNext;
    VlistNode* pArg3rd = pArg2nd->pNext;
    VlistNode* pArg4th = pArg3rd->pNext;
    const FzAstNode* pAstVar = (const FzAstNode *)pArg1st->pData;
    int iVarIndex = EzMachine_GetVariableIndexByView(pVm, &pAstVar->uData.sVariable.svName);
    int iInstIndex;
    int iStart;

    compile(pVm, (const FzAstNode *)pArg2nd->pData);
    compile(pVm, (const FzAstNode *)pArg3rd->pData);

    iInstIndex = addInstructionSubProgram(pVm, iOpCode, iVarIndex);
    iStart = pVm->iInstructionCur;
    compile(pVm, (const FzAstNode *)pArg4th->pData);

    pVm->pInstructions[iInstIndex].uData.sSubProgram.iStart = iStart;
    pVm->pInstructions[iInstIndex].uData.sSubProgram.iEnd = pVm->iInstructionCur;
}

static void compileDerivative(EzMachine* pVm, const FzAstNode* pAstNode) {
    VlistNode* pArg1st = pAstNode->uData.sFunctionCall.pListArguments->pHead;
    VlistNode* pArg2nd = pArg1st->pNext;
    VlistNode* pArg3rd = pArg2nd->pNext;
    const FzAstNode* pAstVar = (const FzAstNode *)pArg1st->pData;
    int iVarIndex = EzMachine_GetVariableIndexByView(pVm, &pAstVar->uData.sVariable.svName);
    int iInstIndex;
    int iStart;

    compile(pVm, (const FzAstNode *)pArg2nd->pData);

    iInstIndex = addInstructionSubProgram(pVm, EZOP_DIF, iVarIndex);
    iStart = pVm->iInstructionCur;
    compile(pVm, (const FzAstNode *)pArg3rd->pData);

    pVm->pInstructions[iInstIndex].uData.sSubProgram.iStart = iStart;
    pVm->pInstructions[iInstIndex].uData.sSubProgram.iEnd = pVm->iInstructionCur;
}

EzError EzMachine_Compile (EzMachine* pVm, const FzAstNode* pAstExpr, char* szErrorContent) {
    EstimationContext   ctx;
    EzError             iErrorCode;

    /* Clean up */
    ctx.iInstructionLength = 0;
    ctx.iStackMax = 0;
    ctx.iStackSize = 0;
    if (pVm->pStack) {
        free(pVm->pStack);
        pVm->pStack = NULL;
    }
    if (pVm->pInstructions) {
        free(pVm->pInstructions);
        pVm->pInstructions = NULL;
    }

    /* Estimate in advance the space of stack and instructions */
    /* required to perform the operations. */
    iErrorCode = estimateAndCheck(pVm, pAstExpr, &ctx, szErrorContent);
    if (iErrorCode != EZERR_NONE) {
        return iErrorCode;
    }

    /* Allocate space */
    pVm->iStackLength = ctx.iStackMax;
    pVm->pStack = (PZ_FLOAT *)malloc(pVm->iStackLength * sizeof(PZ_FLOAT));

    pVm->iInstructionLength = ctx.iInstructionLength = ctx.iInstructionLength;
    pVm->pInstructions = (EzInstruction *)malloc(pVm->iInstructionLength * sizeof(EzInstruction));

    /* Start compile */
    pVm->iInstructionCur = 0;
    compile(pVm, pAstExpr);
    pVm->iInstructionCur = 0;

    return EZERR_NONE;
}
