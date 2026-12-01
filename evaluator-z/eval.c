#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "ez.h"
#include "../common/constants.h"

static const char* EzOpCodeName[] = {
    "NOP",
    "NEG",
    /* Basic: + , - , * , / , ^ */
    "ADD", "SUB", "MUL", "DIV", "POW",
    /* Integer: INTDIV , MOD */
    "INTDIV", "MOD",
    /* Logic: ! , && , ||*/
    "NOT", "AND", "OR",
    /* Comparison */
    "EQUAL", "NEQ", "GT", "LT",
    "GTEQ", "LTEQ",
    /* Push immediate data / variable */
    "PUSH_IMD", "PUSH_VAR",
    /* Function call */
    "FUNC",
    /* Numerical calculus */
    "INT", "DIF", "SUM", "PRD"
};

const char* EzOpCode_GetName(EzOpCode iCode) {
    return EzOpCodeName[iCode];
}

EzMachine* EzMachine_Create () {
    EzMachine* pVm = NULL;
    pVm = (EzMachine *)malloc(sizeof(EzMachine));

    /* Variables */
    pVm->pListVariableName = vlNewList();
    pVm->pVariableValueArray = NULL;
    pVm->iVariableLength = 0;

    /* Operand Stack */
    pVm->pStack = NULL;
    pVm->iStackLength = 0;

    /* Instructions */
    pVm->iInstructionLength = 0;
    pVm->iInstructionCur = 0;
    pVm->pInstructions = NULL;

    /* Runtime error */
    pVm->iLastError = EZRT_ERR_NONE;

    return pVm;
}

void EzMachine_Destroy (EzMachine* pVm) {
    if (pVm == NULL) {
        return;
    }

    /* Variables */
    if (pVm->pVariableValueArray) free(pVm->pVariableValueArray);
    if (pVm->pListVariableName) vlDestroy(pVm->pListVariableName, free);

    /* Operand Stack */
    if (pVm->pStack) free(pVm->pStack);

    /* Instructions */
    if (pVm->pInstructions) free(pVm->pInstructions);

    free(pVm);
}

BOOL EzMachine_DeclareVariable (EzMachine* pVm, const char* szVarName) {
    VlistNode* pNode;
    Vlist* pListVar = pVm->pListVariableName;
    for (pNode = pListVar->pHead; pNode; pNode = pNode->pNext) {
        if (Utils_IsStringEqual((const char *)pNode->pData, szVarName)) {
            return FALSE;
        }
    }
    vlPushBack(pListVar, Utils_StringDump(szVarName));
    return TRUE;
}

void EzMachine_AllocateVariables(EzMachine* pVm) {
    int         iArraySizeInByte    = sizeof(PZ_FLOAT) * pVm->pListVariableName->iSize;
    PZ_FLOAT*   pNewArray           = NULL;
    PZ_FLOAT*   pOldArray           = pVm->pVariableValueArray;

    if (iArraySizeInByte <= 0) {
        if (pOldArray) {
            free(pOldArray);
        }
        pVm->pVariableValueArray = NULL;
        return;
    }

    pNewArray = (PZ_FLOAT *)malloc(iArraySizeInByte);
    memset(pNewArray, 0, iArraySizeInByte);

    if (pOldArray != NULL) {
        int i = 0;
        int iOldSize = pVm->iVariableLength;
        int iNewSize = pVm->pListVariableName->iSize;
        for (i = 0; i < iOldSize && i < iNewSize; ++i) {
            pNewArray[i] = pOldArray[i];
        }
    }

    pVm->iVariableLength = pVm->pListVariableName->iSize;
    pVm->pVariableValueArray = pNewArray;
}

int EzMachine_GetVariableIndexByName(EzMachine* pVm, const char* szVarName) {
    VlistNode*  pNode = NULL;
    int         i = 0;
    for (
        pNode = pVm->pListVariableName->pHead;
        pNode != NULL;
        pNode = pNode->pNext, i++
    ) {
        const char* szVarInVm = (const char *)pNode->pData;
        if (Utils_IsStringEqual(szVarName, szVarInVm)) {
            return i;
        }
    }
    return -1;
}

int EzMachine_GetVariableIndexByView(EzMachine* pVm, const StringView* pStrView) {
    VlistNode*  pNode = NULL;
    int         i = 0;
    for (
        pNode = pVm->pListVariableName->pHead;
        pNode != NULL;
        pNode = pNode->pNext, i++
    ) {
        const char* szVarInVm = (const char *)pNode->pData;
        if (Utils_StringViewEqual(pStrView, szVarInVm)) {
            return i;
        }
    }
    return -1;
}

void EzMachine_SetVariableByIndex(EzMachine* pVm, int iIndex, PZ_FLOAT fValue) {
    if (iIndex < 0 || iIndex >= pVm->iVariableLength) {
        return;
    }
    pVm->pVariableValueArray[iIndex] = fValue;
}

PZ_FLOAT EzMachine_GetVariableByIndex(EzMachine* pVm, int iIndex) {
    if (iIndex < 0 || iIndex >= pVm->iVariableLength) {
        return 0.0f;
    }
    return pVm->pVariableValueArray[iIndex];
}

#define evalPush(fValue)    (pVm->pStack[pVm->iStackSize++] = (fValue))
#define evalPop()           (pVm->pStack[--pVm->iStackSize])
#define handleSingleParamFunc(funcName) { fArg = evalPop(); evalPush((PZ_FLOAT)funcName(fArg)); } return
#define evalIsNan(fValue)   ((fValue) != (fValue))
#define evalIsInf(fValue)   ((fValue) == (PZ_FLOAT)HUGE_VAL || (fValue) == -(PZ_FLOAT)HUGE_VAL)

static void EzMachine_SetError(EzMachine* pVm, EzRtError iError) {
    if (pVm->iLastError == EZRT_ERR_NONE) {
        pVm->iLastError = iError;
    }
}

static PZ_FLOAT EzMath_Sinh(PZ_FLOAT fX) {
    return (PZ_FLOAT)((exp(fX) - exp(-fX)) / 2.0);
}

static PZ_FLOAT EzMath_Cosh(PZ_FLOAT fX) {
    return (PZ_FLOAT)((exp(fX) + exp(-fX)) / 2.0);
}

static PZ_FLOAT EzMath_Tanh(PZ_FLOAT fX) {
    PZ_FLOAT fExp;

    if (fX >= 0.0f) {
        fExp = (PZ_FLOAT)exp(-2.0 * fX);
        return (1.0f - fExp) / (1.0f + fExp);
    }

    fExp = (PZ_FLOAT)exp(2.0 * fX);
    return (fExp - 1.0f) / (fExp + 1.0f);
}

static PZ_FLOAT EzMath_ASinh(PZ_FLOAT fX) {
    PZ_FLOAT fAbs = (PZ_FLOAT)fabs(fX);
    PZ_FLOAT fResult = (PZ_FLOAT)log(fAbs + (PZ_FLOAT)sqrt(fAbs * fAbs + 1.0f));

    return (fX < 0.0f) ? -fResult : fResult;
}

static PZ_FLOAT EzMath_ACosh(PZ_FLOAT fX) {
    return (PZ_FLOAT)log(fX + (PZ_FLOAT)sqrt(fX * fX - 1.0f));
}

static PZ_FLOAT EzMath_ATanh(PZ_FLOAT fX) {
    return (PZ_FLOAT)(0.5 * log((1.0 + fX) / (1.0 - fX)));
}

static void EzMachine_Function (EzMachine* pVm, PzFuncIndex iFuncIndex) {
    PZ_FLOAT fArg;
    PZ_FLOAT fBase;
    PZ_FLOAT fResult;

    switch (iFuncIndex) {
        default:
        case PZF_NONE:  return;
        case PZF_SIN:   handleSingleParamFunc(sin);
        case PZF_COS:   handleSingleParamFunc(cos);
        case PZF_TAN:   handleSingleParamFunc(tan);
        case PZF_ASIN:
            fArg = evalPop();
            if (fArg < -1.0f || fArg > 1.0f) {
                EzMachine_SetError(pVm, EZRT_ERR_DOMAIN_ERROR);
            }
            evalPush((PZ_FLOAT)asin(fArg));
            return;
        case PZF_ACOS:
            fArg = evalPop();
            if (fArg < -1.0f || fArg > 1.0f) {
                EzMachine_SetError(pVm, EZRT_ERR_DOMAIN_ERROR);
            }
            evalPush((PZ_FLOAT)acos(fArg));
            return;
        case PZF_ATAN:  handleSingleParamFunc(atan);
        case PZF_SQR:
            fArg = evalPop();
            if (fArg < 0.0f) {
                EzMachine_SetError(pVm, EZRT_ERR_DOMAIN_ERROR);
            }
            evalPush((PZ_FLOAT)sqrt(fArg));
            return;
        case PZF_EXP:
            fArg = evalPop();
            fResult = (PZ_FLOAT)exp(fArg);
            if (evalIsInf(fResult)) {
                EzMachine_SetError(pVm, EZRT_ERR_NUMERIC_OVERFLOW);
            }
            evalPush(fResult);
            return;
        case PZF_ABS:   handleSingleParamFunc(fabs);
        case PZF_LOG:
            fArg = evalPop();
            if (fArg <= 0.0f) {
                EzMachine_SetError(pVm, EZRT_ERR_DOMAIN_ERROR);
            }
            evalPush((PZ_FLOAT)(log(fArg) / log(10.0)));
            return;
        case PZF_LN:
            fArg = evalPop();
            if (fArg <= 0.0f) {
                EzMachine_SetError(pVm, EZRT_ERR_DOMAIN_ERROR);
            }
            evalPush((PZ_FLOAT)(log(fArg) / log(PZ_E)));
            return;
        case PZF_LOG_BASE:
            fArg = evalPop();
            fBase = evalPop();
            if (fBase <= 0.0f || fBase == 1.0f || fArg <= 0.0f) {
                EzMachine_SetError(pVm, EZRT_ERR_DOMAIN_ERROR);
            }
            evalPush((PZ_FLOAT)(log(fArg) / log(fBase)));
            return;
        case PZF_SINH:
            fArg = evalPop();
            fResult = EzMath_Sinh(fArg);
            if (evalIsInf(fResult)) {
                EzMachine_SetError(pVm, EZRT_ERR_NUMERIC_OVERFLOW);
            }
            evalPush(fResult);
            return;
        case PZF_COSH:
            fArg = evalPop();
            fResult = EzMath_Cosh(fArg);
            if (evalIsInf(fResult)) {
                EzMachine_SetError(pVm, EZRT_ERR_NUMERIC_OVERFLOW);
            }
            evalPush(fResult);
            return;
        case PZF_TANH:
            fArg = evalPop();
            evalPush(EzMath_Tanh(fArg));
            return;
        case PZF_ASINH:
            fArg = evalPop();
            fResult = EzMath_ASinh(fArg);
            if (evalIsInf(fResult)) {
                EzMachine_SetError(pVm, EZRT_ERR_NUMERIC_OVERFLOW);
            }
            evalPush(fResult);
            return;
        case PZF_ACOSH:
            fArg = evalPop();
            if (fArg < 1.0f) {
                EzMachine_SetError(pVm, EZRT_ERR_DOMAIN_ERROR);
            }
            fResult = EzMath_ACosh(fArg);
            if (evalIsInf(fResult)) {
                EzMachine_SetError(pVm, EZRT_ERR_NUMERIC_OVERFLOW);
            }
            evalPush(fResult);
            return;
        case PZF_ATANH:
            fArg = evalPop();
            if (fArg <= -1.0f || fArg >= 1.0f) {
                EzMachine_SetError(pVm, EZRT_ERR_DOMAIN_ERROR);
            }
            evalPush(EzMath_ATanh(fArg));
            return;
    }
}

static void EzMachine_ExecRange(EzMachine* pVm, int iBegin, int iEnd);

static PZ_FLOAT EzMachine_EvalAt(EzMachine* pVm, int iBegin, int iEnd,
                                 int iVarIndex, PZ_FLOAT fX, int iBase) {
    PZ_FLOAT fSaved = pVm->pVariableValueArray[iVarIndex];
    PZ_FLOAT fValue;

    pVm->pVariableValueArray[iVarIndex] = fX;
    pVm->iStackSize = iBase;
    EzMachine_ExecRange(pVm, iBegin, iEnd);
    fValue = (pVm->iStackSize > iBase) ? pVm->pStack[iBase] : 0.0f;
    pVm->pVariableValueArray[iVarIndex] = fSaved;

    return fValue;
}

static PZ_FLOAT EzMachine_Simpson(EzMachine* pVm, int iBegin, int iEnd,
                                  int iVarIndex, PZ_FLOAT fLow, PZ_FLOAT fHigh,
                                  int n, int iBase) {
    PZ_FLOAT fH = (fHigh - fLow) / (PZ_FLOAT)n;
    PZ_FLOAT fSum = EzMachine_EvalAt(pVm, iBegin, iEnd, iVarIndex, fLow, iBase)
                  + EzMachine_EvalAt(pVm, iBegin, iEnd, iVarIndex, fHigh, iBase);
    int i;

    for (i = 1; i < n; ++i) {
        PZ_FLOAT fWeight = (i & 1) ? 4.0f : 2.0f;
        fSum += fWeight * EzMachine_EvalAt(
            pVm, iBegin, iEnd, iVarIndex, fLow + fH * (PZ_FLOAT)i, iBase
        );
    }

    return fSum * fH / 3.0f;
}

static PZ_FLOAT EzMachine_Integrate(EzMachine* pVm, int iBegin, int iEnd,
                                    int iVarIndex, PZ_FLOAT fLow, PZ_FLOAT fHigh,
                                    int iBase) {
    PZ_FLOAT fPrev = 0.0f;
    PZ_FLOAT fCur = 0.0f;
    int n = 2;
    int i;

    for (i = 0; i < EZ_INTEGRATION_MAX_ITER; ++i, n <<= 1) {
        fCur = EzMachine_Simpson(pVm, iBegin, iEnd, iVarIndex, fLow, fHigh, n, iBase);
        if (i > 0 && fabs(fCur - fPrev) <= EZ_NUMERIC_TOL * (1.0f + fabs(fCur))) {
            return fCur;
        }
        fPrev = fCur;
    }

    EzMachine_SetError(pVm, EZRT_ERR_INTEGRATION_TIMEOUT);
    return fCur;
}

static PZ_FLOAT EzMachine_Differentiate(EzMachine* pVm, int iBegin, int iEnd,
                                        int iVarIndex, PZ_FLOAT fValue, int iBase) {
    PZ_FLOAT fStep = EZ_DIFF_STEP * (fabs(fValue) > 1.0f ? (PZ_FLOAT)fabs(fValue) : 1.0f);
    PZ_FLOAT fPlus = EzMachine_EvalAt(pVm, iBegin, iEnd, iVarIndex, fValue + fStep, iBase);
    PZ_FLOAT fMinus = EzMachine_EvalAt(pVm, iBegin, iEnd, iVarIndex, fValue - fStep, iBase);

    return (fPlus - fMinus) / (2.0f * fStep);
}

static PZ_FLOAT EzMachine_Series(EzMachine* pVm, int iSubBegin, int iSubEnd,
                                 int iVarIndex, PZ_FLOAT fLow, PZ_FLOAT fHigh,
                                 int iBase, int bProduct) {
    PZ_FLOAT fAcc = bProduct ? 1.0f : 0.0f;
    double dStart = ceil((double)fLow);
    double dEnd = floor((double)fHigh);
    double dX;
    int iCount = 0;

    if (evalIsNan(fLow) || evalIsNan(fHigh) ||
        evalIsInf(fLow) || evalIsInf(fHigh)) {
        EzMachine_SetError(pVm, EZRT_ERR_DOMAIN_ERROR);
        return fAcc;
    }

    for (dX = dStart; dX <= dEnd; dX += 1.0) {
        PZ_FLOAT fTerm;

        if (iCount >= EZ_SERIES_MAX_ITER) {
            EzMachine_SetError(pVm, EZRT_ERR_SERIES_TIMEOUT);
            break;
        }
        iCount++;

        fTerm = EzMachine_EvalAt(
            pVm, iSubBegin, iSubEnd, iVarIndex, (PZ_FLOAT)dX, iBase
        );

        if (bProduct) {
            fAcc *= fTerm;
        }
        else {
            fAcc += fTerm;
        }

        if (evalIsInf(fAcc) || evalIsNan(fAcc)) {
            EzMachine_SetError(pVm, EZRT_ERR_NUMERIC_OVERFLOW);
            break;
        }
    }

    pVm->iStackSize = iBase;
    return fAcc;
}

static void EzMachine_ExecRange(EzMachine* pVm, int iBegin, int iEnd) {
    int i;
    PZ_FLOAT fLeft, fRight, fResult;

    for (i = iBegin; i < iEnd; ++i) {
        const EzInstruction* pInst = pVm->pInstructions + i;
        switch (pInst->iOpCode) {
            default:
            case EZOP_NOP: break;
            case EZOP_NEG:
                fLeft = evalPop();
                evalPush(-fLeft);
                break;
            case EZOP_ADD:
                fRight = evalPop();
                fLeft = evalPop();
                evalPush(fLeft + fRight);
                break;
            case EZOP_SUB:
                fRight = evalPop();
                fLeft = evalPop();
                evalPush(fLeft - fRight);
                break;
            case EZOP_MUL:
                fRight = evalPop();
                fLeft = evalPop();
                evalPush(fLeft * fRight);
                break;
            case EZOP_DIV:
                fRight = evalPop();
                fLeft = evalPop();
                if (fRight == 0.0f) {
                    EzMachine_SetError(pVm, EZRT_ERR_DIVISION_BY_ZERO);
                }
                evalPush(fLeft / fRight);
                break;
            case EZOP_POW:
                fRight = evalPop();
                fLeft = evalPop();
                if (fLeft == 0.0f && fRight < 0.0f) {
                    EzMachine_SetError(pVm, EZRT_ERR_DIVISION_BY_ZERO);
                }
                fResult = (PZ_FLOAT)pow(fLeft, fRight);
                if (evalIsNan(fResult)) {
                    EzMachine_SetError(pVm, EZRT_ERR_DOMAIN_ERROR);
                }
                else if (evalIsInf(fResult)) {
                    EzMachine_SetError(pVm, EZRT_ERR_NUMERIC_OVERFLOW);
                }
                evalPush(fResult);
                break;
            case EZOP_INTDIV:
                fRight = evalPop();
                fLeft = evalPop();
                if ((int)fRight == 0) {
                    EzMachine_SetError(pVm, EZRT_ERR_DIVISION_BY_ZERO);
                    evalPush(0.0f);
                    break;
                }
                evalPush((PZ_FLOAT)((int)fLeft / (int)fRight));
                break;
            case EZOP_MOD:
                fRight = evalPop();
                fLeft = evalPop();
                if ((int)fRight == 0) {
                    EzMachine_SetError(pVm, EZRT_ERR_DIVISION_BY_ZERO);
                    evalPush(0.0f);
                    break;
                }
                evalPush((PZ_FLOAT)((int)fLeft % (int)fRight));
                break;
            case EZOP_NOT:
                fLeft = evalPop();
                evalPush((PZ_FLOAT)(!(int)fLeft));
                break;
            case EZOP_AND:
                fRight = evalPop();
                fLeft = evalPop();
                evalPush((PZ_FLOAT)((int)fLeft && (int)fRight));
                break;
            case EZOP_OR:
                fRight = evalPop();
                fLeft = evalPop();
                evalPush((PZ_FLOAT)((int)fLeft || (int)fRight));
                break;
            case EZOP_EQUAL:
                fRight = evalPop();
                fLeft = evalPop();
                evalPush((PZ_FLOAT)(fLeft == fRight));
                break;
            case EZOP_NEQ:
                fRight = evalPop();
                fLeft = evalPop();
                evalPush((PZ_FLOAT)(fLeft != fRight));
                break;
            case EZOP_GT:
                fRight = evalPop();
                fLeft = evalPop();
                evalPush((PZ_FLOAT)(fLeft > fRight));
                break;
            case EZOP_LT:
                fRight = evalPop();
                fLeft = evalPop();
                evalPush((PZ_FLOAT)(fLeft < fRight));
                break;
            case EZOP_GTEQ:
                fRight = evalPop();
                fLeft = evalPop();
                evalPush((PZ_FLOAT)(fLeft >= fRight));
                break;
            case EZOP_LTEQ:
                fRight = evalPop();
                fLeft = evalPop();
                evalPush((PZ_FLOAT)(fLeft <= fRight));
                break;
            case EZOP_PUSH_IMD:
                evalPush(pInst->uData.fImmediate);
                break;
            case EZOP_PUSH_VAR:
                evalPush(pVm->pVariableValueArray[pInst->uData.iVarIndex]);
                break;
            case EZOP_FUNC:
                EzMachine_Function(pVm, pInst->uData.iFuncIndex);
                break;
            case EZOP_INT: {
                PZ_FLOAT fUpper = evalPop();
                PZ_FLOAT fLower = evalPop();
                int iBase = pVm->iStackSize;
                PZ_FLOAT fValue = EzMachine_Integrate(
                    pVm,
                    pInst->uData.sSubProgram.iStart,
                    pInst->uData.sSubProgram.iEnd,
                    pInst->uData.sSubProgram.iVarIndex,
                    fLower, fUpper, iBase
                );
                pVm->iStackSize = iBase;
                evalPush(fValue);
                i = pInst->uData.sSubProgram.iEnd - 1;
                break;
            }
            case EZOP_DIF: {
                PZ_FLOAT fValue = evalPop();
                int iBase = pVm->iStackSize;
                PZ_FLOAT fDerivative = EzMachine_Differentiate(
                    pVm,
                    pInst->uData.sSubProgram.iStart,
                    pInst->uData.sSubProgram.iEnd,
                    pInst->uData.sSubProgram.iVarIndex,
                    fValue, iBase
                );
                pVm->iStackSize = iBase;
                evalPush(fDerivative);
                i = pInst->uData.sSubProgram.iEnd - 1;
                break;
            }
            case EZOP_SUM:
            case EZOP_PRD: {
                PZ_FLOAT fUpper = evalPop();
                PZ_FLOAT fLower = evalPop();
                int iBase = pVm->iStackSize;
                PZ_FLOAT fValue = EzMachine_Series(
                    pVm,
                    pInst->uData.sSubProgram.iStart,
                    pInst->uData.sSubProgram.iEnd,
                    pInst->uData.sSubProgram.iVarIndex,
                    fLower, fUpper, iBase,
                    pInst->iOpCode == EZOP_PRD
                );
                pVm->iStackSize = iBase;
                evalPush(fValue);
                i = pInst->uData.sSubProgram.iEnd - 1;
                break;
            }
        }
    }
}

PZ_FLOAT EzMachine_Eval (EzMachine* pVm) {
    pVm->iStackSize = 0;
    pVm->iLastError = EZRT_ERR_NONE;

    EzMachine_ExecRange(pVm, 0, pVm->iInstructionLength);

    return pVm->iStackSize > 0 ? pVm->pStack[0] : 0.0f;
}
