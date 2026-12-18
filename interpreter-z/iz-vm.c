#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include "iz.h"

typedef struct {
    PZ_FLOAT* pData;
    int       iLength;
} IzArray;

typedef struct {
    int       iVarSlot;
    PZ_FLOAT  fEnd;
    PZ_FLOAT  fStep;
} IzLoopFrame;

struct IzVm {
    const IzProgram* pProgram;
    IzCanvas*        pCanvas;

    PZ_FLOAT*        pVars;
    int              iVarCount;
    int              iGlobalCount;
    int              iMaxLocal;

    EzMachine*       pEz;

    IzArray*         pArrays;
    int              iArrayCount;

    IzLoopFrame*     pLoopStack;
    int              iLoopCount;
    int              iLoopCap;

    int*             pRetPc;
    int*             pSavedLoopTop;
    PZ_FLOAT*        pSavedLocals;
    int              iCallDepth;
    int              iMaxCallDepth;

    int              iPc;
    int              iMaxSteps;
    int              iSteps;
    int              iHaltReason;
    int              bFinished;
    char             szError[256];
};

static void vmSetError(IzVm* pVm, const char* szMsg) {
    if (pVm->szError[0] == '\0') {
        sprintf(pVm->szError, "RUNTIME pc=%d: %s", pVm->iPc, szMsg);
    }
}

static const char* ezErrorName(EzRtError iErr) {
    switch (iErr) {
        case EZRT_ERR_DIVISION_BY_ZERO: return "DIVISION_BY_ZERO";
        case EZRT_ERR_DOMAIN_ERROR: return "DOMAIN_ERROR";
        case EZRT_ERR_NUMERIC_OVERFLOW: return "NUMERIC_OVERFLOW";
        case EZRT_ERR_INTEGRATION_TIMEOUT: return "INTEGRATION_TIMEOUT";
        case EZRT_ERR_SERIES_TIMEOUT: return "SERIES_TIMEOUT";
        default: return "EZ_ERROR";
    }
}

static int vmEval(IzVm* pVm, int iStart, int iEnd, int iExpectedResults) {
    if (iStart < 0 || iEnd < iStart || iEnd > pVm->pProgram->iEzInstructionCount) {
        vmSetError(pVm, "invalid ez range");
        pVm->bFinished = 1;
        return 0;
    }
    pVm->pEz->iStackSize = 0;
    pVm->pEz->iLastError = EZRT_ERR_NONE;
    EzMachine_ExecRange(pVm->pEz, iStart, iEnd);
    if (pVm->pEz->iLastError != EZRT_ERR_NONE) {
        vmSetError(pVm, ezErrorName(pVm->pEz->iLastError));
        pVm->bFinished = 1;
        return 0;
    }
    if (pVm->pEz->iStackSize != iExpectedResults) {
        vmSetError(pVm, "ez stack result mismatch");
        pVm->bFinished = 1;
        return 0;
    }
    return 1;
}

static int floatToIntTrunc(PZ_FLOAT fValue, int* pOut) {
    if (fValue != fValue) return 0;
    if (fValue > 2147483000.0f || fValue < -2147483000.0f) return 0;
    *pOut = (int)fValue;
    return 1;
}

static int coordToPixel(PZ_FLOAT fValue, int* pOut) {
    double d = (double)fValue;
    if (d != d || d > 1.0e30 || d < -1.0e30) return 0;
    d = floor(d);
    if (d < -1000000.0) d = -1000000.0;
    if (d > 1000000.0) d = 1000000.0;
    *pOut = (int)d;
    return 1;
}

static int vmPushLoop(IzVm* pVm, int iVarSlot, PZ_FLOAT fEnd, PZ_FLOAT fStep) {
    if (pVm->iLoopCount >= pVm->iLoopCap) {
        int iNewCap = pVm->iLoopCap > 0 ? pVm->iLoopCap * 2 : 8;
        IzLoopFrame* pNew = (IzLoopFrame*)realloc(
            pVm->pLoopStack, sizeof(IzLoopFrame) * iNewCap);
        if (pNew == NULL) {
            vmSetError(pVm, "out of memory");
            return 0;
        }
        pVm->pLoopStack = pNew;
        pVm->iLoopCap = iNewCap;
    }
    pVm->pLoopStack[pVm->iLoopCount].iVarSlot = iVarSlot;
    pVm->pLoopStack[pVm->iLoopCount].fEnd = fEnd;
    pVm->pLoopStack[pVm->iLoopCount].fStep = fStep;
    pVm->iLoopCount++;
    return 1;
}

static int vmJump(IzVm* pVm, int iTarget) {
    if (iTarget < 0 || iTarget > pVm->pProgram->iInstructionCount) {
        vmSetError(pVm, "jump target out of range");
        return 0;
    }
    pVm->iPc = iTarget;
    return 1;
}

IzVm* IzVm_Create(const IzProgram* pProgram, int iWidth, int iHeight,
                  int iMaxCallDepth, int iMaxSteps,
                  char* szError, int iErrorSize) {
    IzVm* pVm;
    int iTotalSlots;

    if (szError != NULL && iErrorSize > 0) szError[0] = '\0';
    if (pProgram == NULL) {
        if (szError && iErrorSize > 0) sprintf(szError, "RUNTIME: invalid program");
        return NULL;
    }
    iTotalSlots = pProgram->sHeader.iNumGlobal + pProgram->sHeader.iNumMaxLocal;
    if (iMaxCallDepth <= 0) iMaxCallDepth = 256;

    pVm = (IzVm*)calloc(1, sizeof(IzVm));
    if (pVm == NULL) {
        if (szError && iErrorSize > 0) sprintf(szError, "RUNTIME: out of memory");
        return NULL;
    }
    pVm->pProgram = pProgram;
    pVm->iGlobalCount = pProgram->sHeader.iNumGlobal;
    pVm->iMaxLocal = pProgram->sHeader.iNumMaxLocal;
    pVm->iVarCount = iTotalSlots;
    pVm->iArrayCount = pProgram->sHeader.iArrayCount;
    pVm->iMaxCallDepth = iMaxCallDepth;
    pVm->iMaxSteps = iMaxSteps;
    pVm->iMaxLocal = pProgram->sHeader.iNumMaxLocal;

    pVm->pCanvas = IzCanvas_Create(iWidth, iHeight);
    if (pVm->pCanvas == NULL) {
        if (szError && iErrorSize > 0) sprintf(szError, "RUNTIME: invalid canvas size");
        IzVm_Destroy(pVm);
        return NULL;
    }

    pVm->pVars = (PZ_FLOAT*)calloc((size_t)(iTotalSlots > 0 ? iTotalSlots : 1),
                                   sizeof(PZ_FLOAT));
    if (pVm->pVars == NULL) {
        if (szError && iErrorSize > 0) sprintf(szError, "RUNTIME: out of memory");
        IzVm_Destroy(pVm);
        return NULL;
    }

    if (pVm->iArrayCount > 0) {
        pVm->pArrays = (IzArray*)calloc((size_t)pVm->iArrayCount, sizeof(IzArray));
        if (pVm->pArrays == NULL) {
            if (szError && iErrorSize > 0) sprintf(szError, "RUNTIME: out of memory");
            IzVm_Destroy(pVm);
            return NULL;
        }
    }

    pVm->pEz = EzMachine_Create();
    if (pVm->pEz == NULL) {
        if (szError && iErrorSize > 0) sprintf(szError, "RUNTIME: out of memory");
        IzVm_Destroy(pVm);
        return NULL;
    }
    pVm->pEz->pVariableValueArray = pVm->pVars;
    pVm->pEz->iVariableLength = pVm->iVarCount;
    if (pProgram->iEzInstructionCount > 0) {
        pVm->pEz->pInstructions = (EzInstruction*)malloc(
            sizeof(EzInstruction) * pProgram->iEzInstructionCount);
        if (pVm->pEz->pInstructions == NULL) {
            if (szError && iErrorSize > 0) sprintf(szError, "RUNTIME: out of memory");
            IzVm_Destroy(pVm);
            return NULL;
        }
        memcpy(pVm->pEz->pInstructions, pProgram->pEzInstructions,
               sizeof(EzInstruction) * pProgram->iEzInstructionCount);
        pVm->pEz->iInstructionLength = pProgram->iEzInstructionCount;
    }
    pVm->pEz->iStackLength = pProgram->sHeader.iEzStackSize > 0
                           ? pProgram->sHeader.iEzStackSize : 1;
    pVm->pEz->pStack = (PZ_FLOAT*)malloc(sizeof(PZ_FLOAT) * pVm->pEz->iStackLength);
    if (pVm->pEz->pStack == NULL) {
        if (szError && iErrorSize > 0) sprintf(szError, "RUNTIME: out of memory");
        IzVm_Destroy(pVm);
        return NULL;
    }
    pVm->pEz->iStackSize = 0;
    pVm->pEz->iLastError = EZRT_ERR_NONE;

    pVm->pRetPc = (int*)malloc(sizeof(int) * iMaxCallDepth);
    pVm->pSavedLoopTop = (int*)malloc(sizeof(int) * iMaxCallDepth);
    pVm->pSavedLocals = (PZ_FLOAT*)malloc(
        sizeof(PZ_FLOAT) * (size_t)iMaxCallDepth *
        (size_t)(pVm->iMaxLocal > 0 ? pVm->iMaxLocal : 1));
    if (pVm->pRetPc == NULL || pVm->pSavedLoopTop == NULL ||
        pVm->pSavedLocals == NULL) {
        if (szError && iErrorSize > 0) sprintf(szError, "RUNTIME: out of memory");
        IzVm_Destroy(pVm);
        return NULL;
    }
    return pVm;
}

void IzVm_Destroy(IzVm* pVm) {
    int i;
    if (pVm == NULL) return;
    if (pVm->pArrays) {
        for (i = 0; i < pVm->iArrayCount; ++i) {
            if (pVm->pArrays[i].pData) free(pVm->pArrays[i].pData);
        }
        free(pVm->pArrays);
    }
    if (pVm->pLoopStack) free(pVm->pLoopStack);
    if (pVm->pRetPc) free(pVm->pRetPc);
    if (pVm->pSavedLoopTop) free(pVm->pSavedLoopTop);
    if (pVm->pSavedLocals) free(pVm->pSavedLocals);
    if (pVm->pEz) {
        pVm->pEz->pVariableValueArray = NULL;
        EzMachine_Destroy(pVm->pEz);
    }
    if (pVm->pVars) free(pVm->pVars);
    if (pVm->pCanvas) IzCanvas_Destroy(pVm->pCanvas);
    free(pVm);
}

int IzVm_Run(IzVm* pVm) {
    const IzProgram* pProg;
    if (pVm == NULL) return 1;
    if (pVm->bFinished) return pVm->szError[0] != '\0' ? 1 : 0;
    pProg = pVm->pProgram;
    pVm->szError[0] = '\0';

    while (!pVm->bFinished) {
        const IzInstruction* pInst;
        int iCurPc;

        if (pVm->iPc >= pProg->iInstructionCount) {
            pVm->bFinished = 1;
            pVm->iHaltReason = 0;
            return 0;
        }
        if (pVm->iMaxSteps > 0 && pVm->iSteps >= pVm->iMaxSteps) {
            vmSetError(pVm, "STEP_LIMIT");
            pVm->bFinished = 1;
            return 1;
        }
        pVm->iSteps++;
        iCurPc = pVm->iPc;
        pInst = &pProg->pInstructions[iCurPc];
        pVm->iPc = iCurPc + 1;

        switch (pInst->iOpCode) {
            case IZOP_NOP:
                break;

            case IZOP_ASSIGN:
                if (pInst->iFlags & IZFLAG_ASSIGN_ZERO) {
                    pVm->pVars[pInst->iA] = (PZ_FLOAT)0.0f;
                } else {
                    if (!vmEval(pVm, pInst->iB, pInst->iC, 1)) return 1;
                    pVm->pVars[pInst->iA] = pVm->pEz->pStack[0];
                }
                break;

            case IZOP_ARRAY: {
                PZ_FLOAT fSize;
                int iSize;
                if (!vmEval(pVm, pInst->iB, pInst->iC, 1)) return 1;
                fSize = pVm->pEz->pStack[0];
                if (!floatToIntTrunc(fSize, &iSize) || iSize <= 0) {
                    vmSetError(pVm, "ARRAY_SIZE_ERROR");
                    pVm->bFinished = 1;
                    return 1;
                }
                if (pInst->iA < 0 || pInst->iA >= pVm->iArrayCount) {
                    vmSetError(pVm, "ARRAY_INDEX_ERROR");
                    pVm->bFinished = 1;
                    return 1;
                }
                if (pVm->pArrays[pInst->iA].pData != NULL) {
                    vmSetError(pVm, "ARRAY_ALREADY_DEFINED");
                    pVm->bFinished = 1;
                    return 1;
                }
                pVm->pArrays[pInst->iA].pData = (PZ_FLOAT*)calloc(
                    (size_t)iSize, sizeof(PZ_FLOAT));
                if (pVm->pArrays[pInst->iA].pData == NULL) {
                    vmSetError(pVm, "OUT_OF_MEMORY");
                    pVm->bFinished = 1;
                    return 1;
                }
                pVm->pArrays[pInst->iA].iLength = iSize;
                break;
            }

            case IZOP_SET: {
                int iIndex;
                if (!vmEval(pVm, pInst->iB, pInst->iC, 2)) return 1;
                if (!floatToIntTrunc(pVm->pEz->pStack[0], &iIndex)) {
                    vmSetError(pVm, "ARRAY_INDEX_ERROR");
                    pVm->bFinished = 1;
                    return 1;
                }
                if (pInst->iA < 0 || pInst->iA >= pVm->iArrayCount ||
                    pVm->pArrays[pInst->iA].pData == NULL ||
                    iIndex < 0 || iIndex >= pVm->pArrays[pInst->iA].iLength) {
                    vmSetError(pVm, pInst->iA < 0 || pInst->iA >= pVm->iArrayCount ||
                               pVm->pArrays[pInst->iA].pData == NULL
                               ? "ARRAY_NOT_INITIALIZED" : "ARRAY_INDEX_ERROR");
                    pVm->bFinished = 1;
                    return 1;
                }
                pVm->pArrays[pInst->iA].pData[iIndex] = pVm->pEz->pStack[1];
                break;
            }

            case IZOP_GET: {
                int iIndex;
                if (!vmEval(pVm, pInst->iB, pInst->iC, 1)) return 1;
                if (!floatToIntTrunc(pVm->pEz->pStack[0], &iIndex)) {
                    vmSetError(pVm, "ARRAY_INDEX_ERROR");
                    pVm->bFinished = 1;
                    return 1;
                }
                if (pInst->iParam < 0 || pInst->iParam >= pVm->iArrayCount ||
                    pVm->pArrays[pInst->iParam].pData == NULL ||
                    iIndex < 0 || iIndex >= pVm->pArrays[pInst->iParam].iLength) {
                    vmSetError(pVm, pInst->iParam < 0 || pInst->iParam >= pVm->iArrayCount ||
                               pVm->pArrays[pInst->iParam].pData == NULL
                               ? "ARRAY_NOT_INITIALIZED" : "ARRAY_INDEX_ERROR");
                    pVm->bFinished = 1;
                    return 1;
                }
                pVm->pVars[pInst->iA] = pVm->pArrays[pInst->iParam].pData[iIndex];
                break;
            }

            case IZOP_JMP:
                if (!vmJump(pVm, pInst->iA)) {
                    pVm->bFinished = 1;
                    return 1;
                }
                break;

            case IZOP_JZ:
                if (!vmEval(pVm, pInst->iB, pInst->iC, 1)) return 1;
                if (pVm->pEz->pStack[0] == (PZ_FLOAT)0.0f) {
                    if (!vmJump(pVm, pInst->iA)) {
                        pVm->bFinished = 1;
                        return 1;
                    }
                }
                break;

            case IZOP_FOR_INIT: {
                PZ_FLOAT fBegin, fEnd, fStep;
                if (!vmEval(pVm, pInst->iB, pInst->iC, 3)) return 1;
                fBegin = pVm->pEz->pStack[0];
                fEnd = pVm->pEz->pStack[1];
                fStep = pVm->pEz->pStack[2];
                if (pInst->iA < 0 || pInst->iA >= pVm->iVarCount) {
                    vmSetError(pVm, "VARIABLE_INDEX_ERROR");
                    pVm->bFinished = 1;
                    return 1;
                }
                pVm->pVars[pInst->iA] = fBegin;
                if (!vmPushLoop(pVm, pInst->iA, fEnd, fStep)) {
                    pVm->bFinished = 1;
                    return 1;
                }
                break;
            }

            case IZOP_FOR_TEST: {
                IzLoopFrame* pFrame;
                PZ_FLOAT fValue;
                int bContinue;
                if (pVm->iLoopCount <= 0) {
                    vmSetError(pVm, "LOOP_STACK_EMPTY");
                    pVm->bFinished = 1;
                    return 1;
                }
                pFrame = &pVm->pLoopStack[pVm->iLoopCount - 1];
                fValue = pVm->pVars[pFrame->iVarSlot];
                if (pFrame->fStep >= (PZ_FLOAT)0.0f) {
                    bContinue = (fValue <= pFrame->fEnd);
                } else {
                    bContinue = (fValue >= pFrame->fEnd);
                }
                if (!bContinue) {
                    pVm->iLoopCount--;
                    if (!vmJump(pVm, pInst->iA)) {
                        pVm->bFinished = 1;
                        return 1;
                    }
                }
                break;
            }

            case IZOP_FOR_NEXT: {
                IzLoopFrame* pFrame;
                if (pVm->iLoopCount <= 0) {
                    vmSetError(pVm, "LOOP_STACK_EMPTY");
                    pVm->bFinished = 1;
                    return 1;
                }
                pFrame = &pVm->pLoopStack[pVm->iLoopCount - 1];
                if (pFrame->iVarSlot != pInst->iParam) {
                    vmSetError(pVm, "LOOP_VARIABLE_MISMATCH");
                    pVm->bFinished = 1;
                    return 1;
                }
                pVm->pVars[pFrame->iVarSlot] += pFrame->fStep;
                if (!vmJump(pVm, pInst->iA)) {
                    pVm->bFinished = 1;
                    return 1;
                }
                break;
            }

            case IZOP_BREAK:
                if (pInst->iParam < 0 || pInst->iParam > pVm->iLoopCount) {
                    vmSetError(pVm, "LOOP_STACK_EMPTY");
                    pVm->bFinished = 1;
                    return 1;
                }
                pVm->iLoopCount -= pInst->iParam;
                if (!vmJump(pVm, pInst->iA)) {
                    pVm->bFinished = 1;
                    return 1;
                }
                break;

            case IZOP_SUB_ENTER:
                break;

            case IZOP_RET: {
                int iDepth;
                int i;
                if (pVm->iCallDepth <= 0) {
                    vmSetError(pVm, "RETURN_STACK_EMPTY");
                    pVm->bFinished = 1;
                    return 1;
                }
                pVm->iCallDepth--;
                iDepth = pVm->iCallDepth;
                for (i = 0; i < pVm->iMaxLocal; ++i) {
                    pVm->pVars[pVm->iGlobalCount + i] =
                        pVm->pSavedLocals[(long)iDepth * pVm->iMaxLocal + i];
                }
                pVm->iLoopCount = pVm->pSavedLoopTop[iDepth];
                pVm->iPc = pVm->pRetPc[iDepth];
                break;
            }

            case IZOP_GOSUB: {
                int iArgCount = pInst->iParam;
                int iDepth;
                int i;
                if (iArgCount < 0 || iArgCount > pVm->iMaxLocal) {
                    vmSetError(pVm, "INVALID_ARGUMENT_COUNT");
                    pVm->bFinished = 1;
                    return 1;
                }
                if (!vmEval(pVm, pInst->iB, pInst->iC, iArgCount)) return 1;
                if (pVm->iCallDepth >= pVm->iMaxCallDepth) {
                    vmSetError(pVm, "CALL_STACK_OVERFLOW");
                    pVm->bFinished = 1;
                    return 1;
                }
                if (pInst->iA < 0 || pInst->iA >= pProg->iInstructionCount ||
                    pProg->pInstructions[pInst->iA].iOpCode != IZOP_SUB_ENTER) {
                    vmSetError(pVm, "INVALID_SUB_TARGET");
                    pVm->bFinished = 1;
                    return 1;
                }
                iDepth = pVm->iCallDepth;
                pVm->pRetPc[iDepth] = pVm->iPc;
                pVm->pSavedLoopTop[iDepth] = pVm->iLoopCount;
                for (i = 0; i < pVm->iMaxLocal; ++i) {
                    pVm->pSavedLocals[(long)iDepth * pVm->iMaxLocal + i] =
                        pVm->pVars[pVm->iGlobalCount + i];
                    pVm->pVars[pVm->iGlobalCount + i] = (PZ_FLOAT)0.0f;
                }
                for (i = 0; i < iArgCount; ++i) {
                    pVm->pVars[pVm->iGlobalCount + i] = pVm->pEz->pStack[i];
                }
                pVm->iCallDepth++;
                pVm->iPc = pInst->iA;
                break;
            }

            case IZOP_STOP:
                pVm->bFinished = 1;
                pVm->iHaltReason = 1;
                return 0;

            case IZOP_POINT: {
                int iX, iY, iColor;
                if (!vmEval(pVm, pInst->iB, pInst->iC, 3)) return 1;
                if (!coordToPixel(pVm->pEz->pStack[0], &iX) ||
                    !coordToPixel(pVm->pEz->pStack[1], &iY) ||
                    !floatToIntTrunc(pVm->pEz->pStack[2], &iColor)) {
                    vmSetError(pVm, "COORDINATE_ERROR");
                    pVm->bFinished = 1;
                    return 1;
                }
                IzCanvas_SetPixel(pVm->pCanvas, iX, iY, iColor);
                break;
            }

            case IZOP_LINE: {
                int iX0, iY0, iX1, iY1, iColor;
                if (!vmEval(pVm, pInst->iB, pInst->iC, 5)) return 1;
                if (!coordToPixel(pVm->pEz->pStack[0], &iX0) ||
                    !coordToPixel(pVm->pEz->pStack[1], &iY0) ||
                    !coordToPixel(pVm->pEz->pStack[2], &iX1) ||
                    !coordToPixel(pVm->pEz->pStack[3], &iY1) ||
                    !floatToIntTrunc(pVm->pEz->pStack[4], &iColor)) {
                    vmSetError(pVm, "COORDINATE_ERROR");
                    pVm->bFinished = 1;
                    return 1;
                }
                IzCanvas_DrawLine(pVm->pCanvas, iX0, iY0, iX1, iY1, iColor);
                break;
            }

            case IZOP_CLR:
                IzCanvas_Clear(pVm->pCanvas);
                break;

            default:
                vmSetError(pVm, "INVALID_OPCODE");
                pVm->bFinished = 1;
                return 1;
        }
    }
    pVm->bFinished = 1;
    pVm->iHaltReason = 0;
    return 0;
}

const char* IzVm_GetError(IzVm* pVm) {
    return pVm ? pVm->szError : "invalid vm";
}

int IzVm_GetHaltReason(IzVm* pVm) {
    return pVm ? pVm->iHaltReason : 0;
}

int IzVm_GetCurrentPc(IzVm* pVm) {
    return pVm ? pVm->iPc : 0;
}

PZ_FLOAT* IzVm_GetVariables(IzVm* pVm) {
    return pVm ? pVm->pVars : NULL;
}

int IzVm_GetVariableCount(IzVm* pVm) {
    return pVm ? pVm->iVarCount : 0;
}

int IzVm_GetGlobalCount(IzVm* pVm) {
    return pVm ? pVm->iGlobalCount : 0;
}

int IzVm_GetArrayCount(IzVm* pVm) {
    return pVm ? pVm->iArrayCount : 0;
}

PZ_FLOAT* IzVm_GetArray(IzVm* pVm, int iIndex, int* pLength) {
    if (pLength) *pLength = 0;
    if (pVm == NULL || iIndex < 0 || iIndex >= pVm->iArrayCount) return NULL;
    if (pLength) *pLength = pVm->pArrays[iIndex].iLength;
    return pVm->pArrays[iIndex].pData;
}

IzCanvas* IzVm_GetCanvas(IzVm* pVm) {
    return pVm ? pVm->pCanvas : NULL;
}
