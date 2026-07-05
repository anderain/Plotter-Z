#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "ez.h"
#include "../common/constants.h"

int main(int argc, char* argv[]) {
    const char* szExpr      = NULL;
    int         i           = 0;
    int         iVarCount   = 0;
    int         iModeCount  = 0;
    char*       pszVarNames[100];
    EzInterval  ivlVar[100];
    FzAstNode*  pAstExpr    = NULL;
    EzMachine*  pVm         = NULL;
    EzError     iError      = EZERR_NONE;
    char        szError[EZ_ERROR_CONTENT_LENGTH];
    EzInterval ivlResult;

    EzIaMachine* pIaVm = NULL;

    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-v") == 0) {
            if (i + 3 >= argc) {
                fprintf(stderr, "Error: -v requires <name> <value>\n");
                return 2;
            }
            pszVarNames[iVarCount] = argv[i + 1];
            ivlVar[iVarCount].fLow = (float)atof(argv[i + 2]);
            ivlVar[iVarCount].fHigh = (float)atof(argv[i + 3]);
            iVarCount++;
            i += 3;
        } else if (szExpr == NULL) {
            szExpr = argv[i];
            iModeCount++;
        }
    }

    if (iModeCount == 0) {
        fprintf(stderr, "Usage: %s [-v <name> <value> ...] <expression>\n", argv[0]);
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

    pIaVm = EzIaMachine_CreateFrom(pVm);
    for (i = 0; i < iVarCount; ++i) {
        int iIndex = EzMachine_GetVariableIndexByName(pVm, pszVarNames[i]);
        if (iIndex >= 0) {
            EzIaMachine_SetVariableByIndex(pIaVm, iIndex, ivlVar[i].fLow, ivlVar[i].fHigh);
        }
    }

    EzIaMachine_Eval(pIaVm, &ivlResult);

    printf("[%f,%f]\n", ivlResult.fLow, ivlResult.fHigh);

cleanUp:
    EzIaMachine_Destroy(pIaVm);   puts("dispose eziam success"); getchar();
    EzMachine_Destroy(pVm);  puts("dispose ezm success"); getchar();
    return iError == EZERR_NONE ? 0 : 1;
}
