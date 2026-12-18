#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "iz.h"
#include "../evaluator-z/ez.h"
#include "../common/constants.h"

static char* readFileText(const char* szPath) {
    FILE* fp;
    long lSize;
    char* pBuf;
    if (strcmp(szPath, "-") == 0) {
        size_t iCap = 4096;
        size_t iLen = 0;
        char* pData = (char*)malloc(iCap);
        if (pData == NULL) return NULL;
        for (;;) {
            int ch = fgetc(stdin);
            if (ch == EOF) break;
            if (iLen + 1 >= iCap) {
                char* pNew;
                iCap *= 2;
                pNew = (char*)realloc(pData, iCap);
                if (pNew == NULL) {
                    free(pData);
                    return NULL;
                }
                pData = pNew;
            }
            pData[iLen++] = (char)ch;
        }
        pData[iLen] = '\0';
        return pData;
    }
    fp = fopen(szPath, "rb");
    if (fp == NULL) return NULL;
    fseek(fp, 0, SEEK_END);
    lSize = ftell(fp);
    if (lSize < 0) {
        fclose(fp);
        return NULL;
    }
    fseek(fp, 0, SEEK_SET);
    pBuf = (char*)malloc((size_t)lSize + 1);
    if (pBuf == NULL) {
        fclose(fp);
        return NULL;
    }
    if (lSize > 0 && fread(pBuf, 1, (size_t)lSize, fp) != (size_t)lSize) {
        free(pBuf);
        fclose(fp);
        return NULL;
    }
    fclose(fp);
    pBuf[lSize] = '\0';
    return pBuf;
}

static void printHeader(const IzHeader* pH) {
    printf("HEADER header_size=%d flags=%d iz_offset=%d iz_count=%d "
           "ez_offset=%d ez_count=%d entry_pc=%d num_global=%d "
           "num_max_local=%d array_count=%d ez_stack_size=%d sub_count=%d\n",
           pH->iHeaderSize, pH->iFlags, pH->iIzOffset, pH->iIzCount,
           pH->iEzOffset, pH->iEzCount, pH->iEntryPc, pH->iNumGlobal,
           pH->iNumMaxLocal, pH->iArrayCount, pH->iEzStackSize, pH->iSubCount);
}

static void printListing(const IzProgram* pProgram) {
    int i;
    printf("--- IZ (%d) ---\n", pProgram->iInstructionCount);
    for (i = 0; i < pProgram->iInstructionCount; ++i) {
        const IzInstruction* pInst = &pProgram->pInstructions[i];
        printf("%04d %-10s flags=%d param=%d a=%d b=%d c=%d\n",
               i, IzOpCode_GetName(pInst->iOpCode), pInst->iFlags,
               pInst->iParam, pInst->iA, pInst->iB, pInst->iC);
    }
    printf("--- EZ (%d) ---\n", pProgram->iEzInstructionCount);
    for (i = 0; i < pProgram->iEzInstructionCount; ++i) {
        const EzInstruction* pInst = &pProgram->pEzInstructions[i];
        printf("%04d %-10s", i, EzOpCode_GetName(pInst->iOpCode));
        if (pInst->iOpCode == EZOP_PUSH_IMD) {
            printf(" value=%.7g", (double)pInst->uData.fImmediate);
        } else if (pInst->iOpCode == EZOP_PUSH_VAR) {
            printf(" var=%d", pInst->uData.iVarIndex);
        } else if (pInst->iOpCode == EZOP_FUNC) {
            const PzFuncMeta* pMeta = Constant_GetFunctionMetadataByIndex(
                (PzFuncIndex)pInst->uData.iFuncIndex);
            printf(" func=%s", pMeta ? pMeta->szName : "?");
        } else if (pInst->iOpCode == EZOP_INT || pInst->iOpCode == EZOP_DIF ||
                   pInst->iOpCode == EZOP_SUM || pInst->iOpCode == EZOP_PRD) {
            printf(" var=%d start=%d end=%d",
                   pInst->uData.sSubProgram.iVarIndex,
                   pInst->uData.sSubProgram.iStart,
                   pInst->uData.sSubProgram.iEnd);
        }
        printf("\n");
    }
}

static int findDebugName(char** ppNames, int iCount, const char* szName) {
    int i;
    if (ppNames == NULL) return -1;
    for (i = 0; i < iCount; ++i) {
        if (ppNames[i] != NULL && strcmp(ppNames[i], szName) == 0) return i;
    }
    return -1;
}

static void printCanvas(IzCanvas* pCanvas) {
    int x, y;
    int w = IzCanvas_GetWidth(pCanvas);
    int h = IzCanvas_GetHeight(pCanvas);
    printf("CANVAS %dx%d\n", w, h);
    for (y = 0; y < h; ++y) {
        for (x = 0; x < w; ++x) {
            putchar(IzCanvas_GetPixel(pCanvas, x, y) ? '#' : '.');
        }
        putchar('\n');
    }
}

int main(int argc, char* argv[]) {
    const char* szSourceFile = NULL;
    const char* szExpr = NULL;
    const char* szLoadPath = NULL;
    const char* szSavePath = NULL;
    const char* pVarNames[64];
    const char* pArrayNames[64];
    int iVarNameCount = 0;
    int iArrayNameCount = 0;
    int bRun = 0;
    int bList = 0;
    int bHeader = 0;
    int bCanvas = 0;
    int bGlobals = 0;
    int iWidth = 16;
    int iHeight = 16;
    int iMaxDepth = 256;
    int iMaxSteps = 1000000;
    int i;
    char* szSource = NULL;
    IzProgram* pProgram = NULL;
    char szError[512];
    int iResult = 0;

    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-r") == 0) {
            bRun = 1;
        } else if (strcmp(argv[i], "-l") == 0) {
            bList = 1;
        } else if (strcmp(argv[i], "--header") == 0) {
            bHeader = 1;
        } else if (strcmp(argv[i], "--canvas") == 0) {
            bCanvas = 1;
            bRun = 1;
        } else if (strcmp(argv[i], "--globals") == 0) {
            bGlobals = 1;
            bRun = 1;
        } else if (strcmp(argv[i], "--var") == 0 && i + 1 < argc) {
            if (iVarNameCount < 64) pVarNames[iVarNameCount++] = argv[++i];
            else return 2;
            bRun = 1;
        } else if (strcmp(argv[i], "--array") == 0 && i + 1 < argc) {
            if (iArrayNameCount < 64) pArrayNames[iArrayNameCount++] = argv[++i];
            else return 2;
            bRun = 1;
        } else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) {
            if (sscanf(argv[++i], "%dx%d", &iWidth, &iHeight) != 2) {
                fprintf(stderr, "invalid canvas size\n");
                return 2;
            }
        } else if (strcmp(argv[i], "--max-steps") == 0 && i + 1 < argc) {
            iMaxSteps = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--max-depth") == 0 && i + 1 < argc) {
            iMaxDepth = atoi(argv[++i]);
        } else if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            szSavePath = argv[++i];
        } else if (strcmp(argv[i], "-i") == 0 && i + 1 < argc) {
            szLoadPath = argv[++i];
        } else if (strcmp(argv[i], "-e") == 0 && i + 1 < argc) {
            szExpr = argv[++i];
        } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            printf("Usage: iz-test [options] [source-file | -]\n");
            return 0;
        } else if (strcmp(argv[i], "-") == 0) {
            szSourceFile = "-";
        } else if (szSourceFile == NULL && szExpr == NULL) {
            szSourceFile = argv[i];
        } else {
            fprintf(stderr, "unknown or extra argument: %s\n", argv[i]);
            return 2;
        }
    }

    if (szLoadPath != NULL) {
        pProgram = Iz_BinaryLoad(szLoadPath, szError, sizeof(szError));
        if (pProgram == NULL) {
            printf("ERROR %s\n", szError);
            return 1;
        }
    } else {
        if (szExpr != NULL) {
            szSource = (char*)malloc(strlen(szExpr) + 1);
            if (szSource != NULL) strcpy(szSource, szExpr);
        } else if (szSourceFile != NULL) {
            szSource = readFileText(szSourceFile);
        } else {
            szSource = readFileText("-");
        }
        if (szSource == NULL) {
            printf("ERROR COMPILE cannot read source\n");
            return 1;
        }
        pProgram = Iz_CompileSource(szSource, szError, sizeof(szError));
        free(szSource);
        if (pProgram == NULL) {
            printf("ERROR COMPILE %s\n", szError);
            return 1;
        }
    }

    if (szSavePath != NULL) {
        if (!Iz_BinarySave(pProgram, szSavePath, szError, sizeof(szError))) {
            printf("ERROR %s\n", szError);
            IzProgram_Destroy(pProgram);
            return 1;
        }
    }
    if (bHeader) printHeader(&pProgram->sHeader);
    if (bList) printListing(pProgram);

    if (bRun) {
        IzVm* pVm;
        pVm = IzVm_Create(pProgram, iWidth, iHeight, iMaxDepth, iMaxSteps,
                          szError, sizeof(szError));
        if (pVm == NULL) {
            printf("ERROR %s\n", szError);
            IzProgram_Destroy(pProgram);
            return 1;
        }
        if (IzVm_Run(pVm) != 0) {
            printf("ERROR %s\n", IzVm_GetError(pVm));
            IzVm_Destroy(pVm);
            IzProgram_Destroy(pProgram);
            return 1;
        }
        printf("HALT %s\n", IzVm_GetHaltReason(pVm) ? "stop" : "end");

        for (i = 0; i < iVarNameCount; ++i) {
            int iIndex = findDebugName(pProgram->ppGlobalNames,
                                       pProgram->iGlobalNameCount, pVarNames[i]);
            if (iIndex < 0) {
                printf("ERROR UNKNOWN_VAR %s\n", pVarNames[i]);
                iResult = 1;
            } else {
                printf("VAR %s = %.9g\n", pVarNames[i],
                       (double)IzVm_GetVariables(pVm)[iIndex]);
            }
        }
        if (bGlobals) {
            int iGlobalCount = IzVm_GetGlobalCount(pVm);
            int iG;
            for (iG = 0; iG < iGlobalCount; ++iG) {
                printf("GLOBAL %d = %.9g\n", iG,
                       (double)IzVm_GetVariables(pVm)[iG]);
            }
        }
        for (i = 0; i < iArrayNameCount; ++i) {
            int iIndex = findDebugName(pProgram->ppArrayNames,
                                       pProgram->iArrayNameCount, pArrayNames[i]);
            int iLen = 0;
            PZ_FLOAT* pData = NULL;
            if (iIndex < 0) {
                printf("ERROR UNKNOWN_ARRAY %s\n", pArrayNames[i]);
                iResult = 1;
            } else {
                pData = IzVm_GetArray(pVm, iIndex, &iLen);
                printf("ARRAY %s =", pArrayNames[i]);
                if (pData == NULL) {
                    printf(" unallocated");
                } else {
                    int j;
                    for (j = 0; j < iLen; ++j) {
                        printf(" %.9g", (double)pData[j]);
                    }
                }
                printf("\n");
            }
        }
        if (bCanvas) printCanvas(IzVm_GetCanvas(pVm));
        IzVm_Destroy(pVm);
    }

    IzProgram_Destroy(pProgram);
    return iResult;
}
