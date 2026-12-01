#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "ez.h"
#include "../common/constants.h"

static int g_bList = 0;
static int g_bEval = 0;

void printFloatPretty(float fValue) {
    char szBuf[100];
    int iLen = sprintf(szBuf, "%f", fValue);
    for (--iLen; szBuf[iLen] && szBuf[iLen] == '0'; --iLen) {
        szBuf[iLen] = '\0';
    }
    if (szBuf[iLen] == '.') szBuf[iLen] = '\0';
    printf("%s", szBuf);
}

void printInstructions(EzMachine* pVm) {
    int i;
    for (i = 0; i < pVm->iInstructionLength; ++i) {
        EzInstruction* pInst = pVm->pInstructions + i;
        switch(pInst->iOpCode) {
            case EZOP_PUSH_IMD:
                printf("%-12s", EzOpCode_GetName(pInst->iOpCode));
                printFloatPretty(pInst->uData.fImmediate);
                printf("\n");
                break;
            case EZOP_PUSH_VAR:
                printf("%-12s%d\n", EzOpCode_GetName(pInst->iOpCode), pInst->uData.iVarIndex);
                break;
            case EZOP_FUNC: {
                const PzFuncMeta* pFuncMeta = Constant_GetFunctionMetadataByIndex(pInst->uData.iFuncIndex);
                printf("%-12s%s\n", EzOpCode_GetName(pInst->iOpCode), pFuncMeta->szName);
                break;
            }
            default:
                printf("%-12s\n", EzOpCode_GetName(pInst->iOpCode));
                break;
        }
    }
}

int main(int argc, char* argv[]) {
    const char* szExpr      = NULL;
    int         i           = 0;
    int         iVarCount   = 0;
    int         iModeCount  = 0;
    char*       pszVarNames[100];
    float       fVarValues[100];
    FzAstNode*  pAstExpr    = NULL;
    EzMachine*  pVm         = NULL;
    EzError     iError      = EZERR_NONE;
    char        szError[EZ_ERROR_CONTENT_LENGTH];
    PZ_FLOAT    fResult;

    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-v") == 0) {
            if (i + 2 >= argc) {
                fprintf(stderr, "Error: -v requires <name> <value>\n");
                return 2;
            }
            pszVarNames[iVarCount] = argv[i + 1];
            fVarValues[iVarCount] = (float)atof(argv[i + 2]);
            iVarCount++;
            i += 2;
        } else if (strcmp(argv[i], "-l") == 0) {
            g_bList = 1;
            iModeCount++;
        } else if (strcmp(argv[i], "-e") == 0) {
            g_bEval = 1;
            iModeCount++;
        } else if (szExpr == NULL) {
            szExpr = argv[i];
        }
    }

    if (iModeCount == 0) {
        fprintf(stderr, "Usage: %s [-v <name> <value> ...] (-l | -e) <expression>\n", argv[0]);
        return 2;
    }

    pAstExpr = FzParser_ParseExpression(szExpr);

    if (!pAstExpr) {
        fprintf(stderr, "Syntax Error\n");
        return 1;
    }

    pVm = EzMachine_Create();

    for (i = 0; i < iVarCount; ++i) {
        EzMachine_DeclareVariable(pVm, pszVarNames[i]);
    }
    EzMachine_AllocateVariables(pVm);

    for (i = 0; i < iVarCount; ++i) {
        int iIndex = EzMachine_GetVariableIndexByName(pVm, pszVarNames[i]);
        if (iIndex >= 0) {
            EzMachine_SetVariableByIndex(pVm, iIndex, fVarValues[i]);
        }
    }

    iError = EzMachine_Compile(pVm, pAstExpr, szError);
    FzAstNode_Destroy(pAstExpr);

    switch (iError) {
        default:
        case EZERR_NONE:
            break;
        case EZERR_VARIABLE_UNDEFINED:
            printf("VARIABLE_UNDEFINED: '%s'\n", szError);
            goto cleanUp;
        case EZERR_FUNCTION_UNDEFINED:
            printf("FUNCTION_UNDEFINED: '%s'\n", szError);
            goto cleanUp;
        case EZERR_FUNCTION_PARAM_MISMATCH:
            printf("FUNCTION_PARAM_MISMATCH: '%s'\n", szError);
            goto cleanUp;
    }

    if (g_bList) {
        printInstructions(pVm);
    }
    if (g_bEval) {
        fResult = EzMachine_Eval(pVm);
        if (g_bList) {
            printf("Result = ");
        }
        printFloatPretty(fResult);
        printf("\n");

        switch (pVm->iLastError) {
            case EZRT_ERR_NONE:
                break;
            case EZRT_ERR_DIVISION_BY_ZERO:
                printf("DIVISION_BY_ZERO\n");
                break;
            case EZRT_ERR_DOMAIN_ERROR:
                printf("DOMAIN_ERROR\n");
                break;
            case EZRT_ERR_NUMERIC_OVERFLOW:
                printf("NUMERIC_OVERFLOW\n");
                break;
            case EZRT_ERR_INTEGRATION_TIMEOUT:
                printf("INTEGRATION_TIMEOUT\n");
                break;
            case EZRT_ERR_SERIES_TIMEOUT:
                printf("SERIES_TIMEOUT\n");
                break;
        }
    }

cleanUp:
    EzMachine_Destroy(pVm);

    return iError == EZERR_NONE ? 0 : 1;
}
