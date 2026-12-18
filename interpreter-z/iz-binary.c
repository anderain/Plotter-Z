#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "iz.h"
#include "../common/constants.h"

static void writeU16(FILE* fp, unsigned int v) {
    unsigned char b[2];
    b[0] = (unsigned char)(v & 0xffU);
    b[1] = (unsigned char)((v >> 8) & 0xffU);
    fwrite(b, 1, 2, fp);
}

static void writeU32(FILE* fp, unsigned int v) {
    unsigned char b[4];
    b[0] = (unsigned char)(v & 0xffU);
    b[1] = (unsigned char)((v >> 8) & 0xffU);
    b[2] = (unsigned char)((v >> 16) & 0xffU);
    b[3] = (unsigned char)((v >> 24) & 0xffU);
    fwrite(b, 1, 4, fp);
}

static unsigned int readU16(const unsigned char* p) {
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8);
}

static unsigned int readU32(const unsigned char* p) {
    return (unsigned int)p[0] |
           ((unsigned int)p[1] << 8) |
           ((unsigned int)p[2] << 16) |
           ((unsigned int)p[3] << 24);
}

static unsigned int floatToBits(PZ_FLOAT f) {
    union {
        PZ_FLOAT f;
        unsigned int u;
    } conv;
    conv.f = f;
    return conv.u;
}

static PZ_FLOAT bitsToFloat(unsigned int u) {
    union {
        PZ_FLOAT f;
        unsigned int u;
    } conv;
    conv.u = u;
    return conv.f;
}

static int isSubProgramOp(int iOp) {
    return iOp == EZOP_INT || iOp == EZOP_DIF ||
           iOp == EZOP_SUM || iOp == EZOP_PRD;
}

static void setLoadError(char* szError, int iErrorSize, const char* szMsg) {
    if (szError != NULL && iErrorSize > 0) {
        sprintf(szError, "LOAD: %s", szMsg);
    }
}

static int validateProgram(IzProgram* pProgram, char* szError, int iErrorSize) {
    IzHeader* pH = &pProgram->sHeader;
    int i;
    int iTotalSlots;

    if (pH->iNumGlobal < 0 || pH->iNumMaxLocal < 0 ||
        pH->iNumGlobal > 0x3fffffff || pH->iNumMaxLocal > 0x3fffffff) {
        setLoadError(szError, iErrorSize, "invalid variable counts");
        return 0;
    }
    iTotalSlots = pH->iNumGlobal + pH->iNumMaxLocal;
    if (pH->iArrayCount < 0) {
        setLoadError(szError, iErrorSize, "invalid array count");
        return 0;
    }
    if (pH->iEzStackSize <= 0) {
        setLoadError(szError, iErrorSize, "invalid ez stack size");
        return 0;
    }
    if (pH->iEntryPc < 0 || pH->iEntryPc > pH->iIzCount) {
        setLoadError(szError, iErrorSize, "invalid entry pc");
        return 0;
    }

    for (i = 0; i < pH->iEzCount; ++i) {
        EzInstruction* pInst = &pProgram->pEzInstructions[i];
        if (pInst->iOpCode < 0 || pInst->iOpCode > EZOP_PRD) {
            setLoadError(szError, iErrorSize, "invalid ez opcode");
            return 0;
        }
        if (pInst->iOpCode == EZOP_PUSH_VAR) {
            if (pInst->uData.iVarIndex < 0 || pInst->uData.iVarIndex >= iTotalSlots) {
                setLoadError(szError, iErrorSize, "invalid ez variable index");
                return 0;
            }
        } else if (pInst->iOpCode == EZOP_FUNC) {
            const PzFuncMeta* pMeta;
            if (pInst->uData.iFuncIndex <= 0) {
                setLoadError(szError, iErrorSize, "invalid ez function index");
                return 0;
            }
            pMeta = Constant_GetFunctionMetadataByIndex((PzFuncIndex)pInst->uData.iFuncIndex);
            if (pMeta == NULL || pMeta->iIndex == PZF_NONE) {
                setLoadError(szError, iErrorSize, "invalid ez function index");
                return 0;
            }
        } else if (isSubProgramOp(pInst->iOpCode)) {
            if (pInst->uData.sSubProgram.iVarIndex < 0 ||
                pInst->uData.sSubProgram.iVarIndex >= iTotalSlots ||
                pInst->uData.sSubProgram.iStart < 0 ||
                pInst->uData.sSubProgram.iEnd < pInst->uData.sSubProgram.iStart ||
                pInst->uData.sSubProgram.iEnd > pH->iEzCount) {
                setLoadError(szError, iErrorSize, "invalid ez subprogram range");
                return 0;
            }
        }
    }

    for (i = 0; i < pH->iIzCount; ++i) {
        IzInstruction* pInst = &pProgram->pInstructions[i];
        int iOp = pInst->iOpCode;
        if (iOp < IZOP_NOP || iOp > IZOP_CLR) {
            setLoadError(szError, iErrorSize, "invalid iz opcode");
            return 0;
        }
        switch (iOp) {
            case IZOP_ASSIGN:
                if (pInst->iA < 0 || pInst->iA >= iTotalSlots) {
                    setLoadError(szError, iErrorSize, "invalid assign slot");
                    return 0;
                }
                if (pInst->iFlags & IZFLAG_ASSIGN_ZERO) {
                    if (pInst->iB != 0 || pInst->iC != 0) {
                        setLoadError(szError, iErrorSize, "invalid zero assign range");
                        return 0;
                    }
                } else if (pInst->iB < 0 || pInst->iB >= pInst->iC ||
                           pInst->iC > pH->iEzCount) {
                    setLoadError(szError, iErrorSize, "invalid ez range");
                    return 0;
                }
                break;
            case IZOP_ARRAY:
            case IZOP_SET:
                if (pInst->iA < 0 || pInst->iA >= pH->iArrayCount) {
                    setLoadError(szError, iErrorSize, "invalid array index");
                    return 0;
                }
                if (pInst->iB < 0 || pInst->iB >= pInst->iC || pInst->iC > pH->iEzCount) {
                    setLoadError(szError, iErrorSize, "invalid ez range");
                    return 0;
                }
                break;
            case IZOP_GET:
                if (pInst->iA < 0 || pInst->iA >= iTotalSlots ||
                    pInst->iParam < 0 || pInst->iParam >= pH->iArrayCount) {
                    setLoadError(szError, iErrorSize, "invalid get operands");
                    return 0;
                }
                if (pInst->iB < 0 || pInst->iB >= pInst->iC || pInst->iC > pH->iEzCount) {
                    setLoadError(szError, iErrorSize, "invalid ez range");
                    return 0;
                }
                break;
            case IZOP_JMP:
                if (pInst->iA < 0 || pInst->iA > pH->iIzCount) {
                    setLoadError(szError, iErrorSize, "invalid jump target");
                    return 0;
                }
                break;
            case IZOP_JZ:
                if (pInst->iA < 0 || pInst->iA > pH->iIzCount ||
                    pInst->iB < 0 || pInst->iB >= pInst->iC || pInst->iC > pH->iEzCount) {
                    setLoadError(szError, iErrorSize, "invalid jz operands");
                    return 0;
                }
                break;
            case IZOP_FOR_INIT:
                if (pInst->iA < 0 || pInst->iA >= iTotalSlots ||
                    pInst->iB < 0 || pInst->iB >= pInst->iC || pInst->iC > pH->iEzCount) {
                    setLoadError(szError, iErrorSize, "invalid for_init operands");
                    return 0;
                }
                break;
            case IZOP_FOR_TEST:
                if (pInst->iA < 0 || pInst->iA > pH->iIzCount) {
                    setLoadError(szError, iErrorSize, "invalid for_test target");
                    return 0;
                }
                break;
            case IZOP_FOR_NEXT:
                if (pInst->iParam < 0 || pInst->iParam >= iTotalSlots ||
                    pInst->iA < 0 || pInst->iA >= pH->iIzCount ||
                    pProgram->pInstructions[pInst->iA].iOpCode != IZOP_FOR_TEST) {
                    setLoadError(szError, iErrorSize, "invalid for_next operands");
                    return 0;
                }
                break;
            case IZOP_BREAK:
                if (pInst->iA < 0 || pInst->iA > pH->iIzCount || pInst->iParam < 0) {
                    setLoadError(szError, iErrorSize, "invalid break operands");
                    return 0;
                }
                break;
            case IZOP_SUB_ENTER:
                if (pInst->iParam < 0 || pInst->iA < 0) {
                    setLoadError(szError, iErrorSize, "invalid sub_enter operands");
                    return 0;
                }
                break;
            case IZOP_RET:
            case IZOP_STOP:
            case IZOP_CLR:
            case IZOP_NOP:
                break;
            case IZOP_GOSUB:
                if (pInst->iA < 0 || pInst->iA >= pH->iIzCount ||
                    pProgram->pInstructions[pInst->iA].iOpCode != IZOP_SUB_ENTER ||
                    pInst->iParam < 0 ||
                    pProgram->pInstructions[pInst->iA].iParam != pInst->iParam) {
                    setLoadError(szError, iErrorSize, "invalid gosub target");
                    return 0;
                }
                if (pInst->iB < 0 || pInst->iB > pInst->iC || pInst->iC > pH->iEzCount) {
                    setLoadError(szError, iErrorSize, "invalid ez range");
                    return 0;
                }
                if (pInst->iParam > 0 && pInst->iB == pInst->iC) {
                    setLoadError(szError, iErrorSize, "empty gosub argument range");
                    return 0;
                }
                break;
            case IZOP_POINT:
            case IZOP_LINE:
                if (pInst->iB < 0 || pInst->iB >= pInst->iC || pInst->iC > pH->iEzCount) {
                    setLoadError(szError, iErrorSize, "invalid ez range");
                    return 0;
                }
                break;
            default:
                break;
        }
    }
    return 1;
}

int Iz_BinarySave(const IzProgram* pProgram, const char* szPath, char* szError, int iErrorSize) {
    FILE* fp;
    int i;
    if (pProgram == NULL || szPath == NULL) {
        if (szError != NULL && iErrorSize > 0) sprintf(szError, "SAVE: invalid argument");
        return 0;
    }
    fp = fopen(szPath, "wb");
    if (fp == NULL) {
        if (szError != NULL && iErrorSize > 0) sprintf(szError, "SAVE: cannot open file");
        return 0;
    }

    fwrite(pProgram->sHeader.szMagic, 1, IZ_MAGIC_LENGTH, fp);
    writeU32(fp, (unsigned int)pProgram->sHeader.iHeaderSize);
    writeU32(fp, (unsigned int)pProgram->sHeader.iFlags);
    writeU32(fp, (unsigned int)pProgram->sHeader.iIzOffset);
    writeU32(fp, (unsigned int)pProgram->sHeader.iIzCount);
    writeU32(fp, (unsigned int)pProgram->sHeader.iEzOffset);
    writeU32(fp, (unsigned int)pProgram->sHeader.iEzCount);
    writeU32(fp, (unsigned int)pProgram->sHeader.iEntryPc);
    writeU32(fp, (unsigned int)pProgram->sHeader.iNumGlobal);
    writeU32(fp, (unsigned int)pProgram->sHeader.iNumMaxLocal);
    writeU32(fp, (unsigned int)pProgram->sHeader.iArrayCount);
    writeU32(fp, (unsigned int)pProgram->sHeader.iEzStackSize);
    writeU32(fp, (unsigned int)pProgram->sHeader.iSubCount);
    writeU32(fp, (unsigned int)pProgram->sHeader.iChecksum);
    writeU32(fp, (unsigned int)pProgram->sHeader.iReserved);

    for (i = 0; i < pProgram->iInstructionCount; ++i) {
        IzInstruction* pInst = &pProgram->pInstructions[i];
        unsigned char b[IZ_INSTRUCTION_SIZE];
        memset(b, 0, sizeof(b));
        b[0] = (unsigned char)(pInst->iOpCode & 0xff);
        b[1] = (unsigned char)(pInst->iFlags & 0xff);
        b[2] = (unsigned char)(pInst->iParam & 0xff);
        b[3] = (unsigned char)((pInst->iParam >> 8) & 0xff);
        b[4] = (unsigned char)(pInst->iA & 0xff);
        b[5] = (unsigned char)((pInst->iA >> 8) & 0xff);
        b[6] = (unsigned char)((pInst->iA >> 16) & 0xff);
        b[7] = (unsigned char)((pInst->iA >> 24) & 0xff);
        b[8] = (unsigned char)(pInst->iB & 0xff);
        b[9] = (unsigned char)((pInst->iB >> 8) & 0xff);
        b[10] = (unsigned char)((pInst->iB >> 16) & 0xff);
        b[11] = (unsigned char)((pInst->iB >> 24) & 0xff);
        b[12] = (unsigned char)(pInst->iC & 0xff);
        b[13] = (unsigned char)((pInst->iC >> 8) & 0xff);
        b[14] = (unsigned char)((pInst->iC >> 16) & 0xff);
        b[15] = (unsigned char)((pInst->iC >> 24) & 0xff);
        fwrite(b, 1, sizeof(b), fp);
    }

    for (i = 0; i < pProgram->iEzInstructionCount; ++i) {
        EzInstruction* pInst = &pProgram->pEzInstructions[i];
        unsigned int d0 = 0, d1 = 0, d2 = 0;
        if (pInst->iOpCode == EZOP_PUSH_IMD) {
            d0 = floatToBits(pInst->uData.fImmediate);
        } else if (pInst->iOpCode == EZOP_PUSH_VAR) {
            d0 = (unsigned int)pInst->uData.iVarIndex;
        } else if (pInst->iOpCode == EZOP_FUNC) {
            d0 = (unsigned int)pInst->uData.iFuncIndex;
        } else if (isSubProgramOp(pInst->iOpCode)) {
            d0 = (unsigned int)pInst->uData.sSubProgram.iVarIndex;
            d1 = (unsigned int)pInst->uData.sSubProgram.iStart;
            d2 = (unsigned int)pInst->uData.sSubProgram.iEnd;
        }
        {
            unsigned char b[IZ_INSTRUCTION_SIZE];
            b[0] = (unsigned char)(pInst->iOpCode & 0xff);
            b[1] = 0; b[2] = 0; b[3] = 0;
            b[4] = (unsigned char)(d0 & 0xff);
            b[5] = (unsigned char)((d0 >> 8) & 0xff);
            b[6] = (unsigned char)((d0 >> 16) & 0xff);
            b[7] = (unsigned char)((d0 >> 24) & 0xff);
            b[8] = (unsigned char)(d1 & 0xff);
            b[9] = (unsigned char)((d1 >> 8) & 0xff);
            b[10] = (unsigned char)((d1 >> 16) & 0xff);
            b[11] = (unsigned char)((d1 >> 24) & 0xff);
            b[12] = (unsigned char)(d2 & 0xff);
            b[13] = (unsigned char)((d2 >> 8) & 0xff);
            b[14] = (unsigned char)((d2 >> 16) & 0xff);
            b[15] = (unsigned char)((d2 >> 24) & 0xff);
            fwrite(b, 1, sizeof(b), fp);
        }
    }

    if (ferror(fp)) {
        fclose(fp);
        if (szError != NULL && iErrorSize > 0) sprintf(szError, "SAVE: write error");
        return 0;
    }
    fclose(fp);
    return 1;
}

static unsigned char* readWholeFile(const char* szPath, long* pSize) {
    FILE* fp = fopen(szPath, "rb");
    unsigned char* pData;
    long lSize;
    if (fp == NULL) return NULL;
    fseek(fp, 0, SEEK_END);
    lSize = ftell(fp);
    if (lSize < 0) {
        fclose(fp);
        return NULL;
    }
    fseek(fp, 0, SEEK_SET);
    pData = (unsigned char*)malloc((size_t)lSize + 1);
    if (pData == NULL) {
        fclose(fp);
        return NULL;
    }
    if (lSize > 0 && fread(pData, 1, (size_t)lSize, fp) != (size_t)lSize) {
        free(pData);
        fclose(fp);
        return NULL;
    }
    fclose(fp);
    *pSize = lSize;
    return pData;
}

IzProgram* Iz_BinaryLoad(const char* szPath, char* szError, int iErrorSize) {
    unsigned char* pData = NULL;
    long lSize = 0;
    IzProgram* pProgram = NULL;
    const unsigned char* p;
    const unsigned char* pIzBase;
    const unsigned char* pEzBase;
    int i;
    long lIzBlockBytes;

    if (szPath == NULL) {
        setLoadError(szError, iErrorSize, "invalid argument");
        return NULL;
    }
    pData = readWholeFile(szPath, &lSize);
    if (pData == NULL) {
        setLoadError(szError, iErrorSize, "cannot open file");
        return NULL;
    }
    if (lSize < IZ_HEADER_SIZE) {
        setLoadError(szError, iErrorSize, "file too small");
        free(pData);
        return NULL;
    }
    p = pData;
    if (memcmp(p, IZ_MAGIC, IZ_MAGIC_LENGTH) != 0) {
        setLoadError(szError, iErrorSize, "bad magic");
        free(pData);
        return NULL;
    }
    pProgram = (IzProgram*)calloc(1, sizeof(IzProgram));
    if (pProgram == NULL) {
        setLoadError(szError, iErrorSize, "out of memory");
        free(pData);
        return NULL;
    }
    memcpy(pProgram->sHeader.szMagic, p, IZ_MAGIC_LENGTH);
    p += 8;
    pProgram->sHeader.iHeaderSize = (int)readU32(p); p += 4;
    pProgram->sHeader.iFlags = (int)readU32(p); p += 4;
    pProgram->sHeader.iIzOffset = (int)readU32(p); p += 4;
    pProgram->sHeader.iIzCount = (int)readU32(p); p += 4;
    pProgram->sHeader.iEzOffset = (int)readU32(p); p += 4;
    pProgram->sHeader.iEzCount = (int)readU32(p); p += 4;
    pProgram->sHeader.iEntryPc = (int)readU32(p); p += 4;
    pProgram->sHeader.iNumGlobal = (int)readU32(p); p += 4;
    pProgram->sHeader.iNumMaxLocal = (int)readU32(p); p += 4;
    pProgram->sHeader.iArrayCount = (int)readU32(p); p += 4;
    pProgram->sHeader.iEzStackSize = (int)readU32(p); p += 4;
    pProgram->sHeader.iSubCount = (int)readU32(p); p += 4;
    pProgram->sHeader.iChecksum = (int)readU32(p); p += 4;
    pProgram->sHeader.iReserved = (int)readU32(p); p += 4;

    if (pProgram->sHeader.iHeaderSize != IZ_HEADER_SIZE ||
        pProgram->sHeader.iIzCount < 0 ||
        pProgram->sHeader.iEzCount < 0 ||
        pProgram->sHeader.iIzOffset != IZ_HEADER_SIZE ||
        pProgram->sHeader.iEzOffset < IZ_HEADER_SIZE) {
        setLoadError(szError, iErrorSize, "invalid header fields");
        IzProgram_Destroy(pProgram);
        free(pData);
        return NULL;
    }
    if (pProgram->sHeader.iIzCount > 0x3fffffff ||
        pProgram->sHeader.iEzCount > 0x3fffffff) {
        setLoadError(szError, iErrorSize, "invalid instruction count");
        IzProgram_Destroy(pProgram);
        free(pData);
        return NULL;
    }
    lIzBlockBytes = (long)pProgram->sHeader.iIzCount * IZ_INSTRUCTION_SIZE;
    if ((long)pProgram->sHeader.iEzOffset !=
        (long)pProgram->sHeader.iIzOffset + lIzBlockBytes) {
        setLoadError(szError, iErrorSize, "invalid block offsets");
        IzProgram_Destroy(pProgram);
        free(pData);
        return NULL;
    }
    {
        long lExpected = (long)pProgram->sHeader.iEzOffset +
                         (long)pProgram->sHeader.iEzCount * IZ_INSTRUCTION_SIZE;
        if (lExpected != lSize) {
            setLoadError(szError, iErrorSize, "file size mismatch");
            IzProgram_Destroy(pProgram);
            free(pData);
            return NULL;
        }
    }

    pProgram->iInstructionCount = pProgram->sHeader.iIzCount;
    if (pProgram->iInstructionCount > 0) {
        pProgram->pInstructions = (IzInstruction*)calloc(
            (size_t)pProgram->iInstructionCount, sizeof(IzInstruction));
        if (pProgram->pInstructions == NULL) {
            setLoadError(szError, iErrorSize, "out of memory");
            IzProgram_Destroy(pProgram);
            free(pData);
            return NULL;
        }
        pIzBase = pData + pProgram->sHeader.iIzOffset;
        for (i = 0; i < pProgram->iInstructionCount; ++i) {
            const unsigned char* q = pIzBase + (long)i * IZ_INSTRUCTION_SIZE;
            IzInstruction* pInst = &pProgram->pInstructions[i];
            pInst->iOpCode = q[0];
            pInst->iFlags = q[1];
            pInst->iParam = (int)readU16(q + 2);
            pInst->iA = (int)readU32(q + 4);
            pInst->iB = (int)readU32(q + 8);
            pInst->iC = (int)readU32(q + 12);
        }
    }

    pProgram->iEzInstructionCount = pProgram->sHeader.iEzCount;
    if (pProgram->iEzInstructionCount > 0) {
        pProgram->pEzInstructions = (EzInstruction*)calloc(
            (size_t)pProgram->iEzInstructionCount, sizeof(EzInstruction));
        if (pProgram->pEzInstructions == NULL) {
            setLoadError(szError, iErrorSize, "out of memory");
            IzProgram_Destroy(pProgram);
            free(pData);
            return NULL;
        }
        pEzBase = pData + pProgram->sHeader.iEzOffset;
        for (i = 0; i < pProgram->iEzInstructionCount; ++i) {
            const unsigned char* q = pEzBase + (long)i * IZ_INSTRUCTION_SIZE;
            EzInstruction* pInst = &pProgram->pEzInstructions[i];
            unsigned int d0 = readU32(q + 4);
            unsigned int d1 = readU32(q + 8);
            unsigned int d2 = readU32(q + 12);
            memset(pInst, 0, sizeof(EzInstruction));
            pInst->iOpCode = q[0];
            if (pInst->iOpCode == EZOP_PUSH_IMD) {
                pInst->uData.fImmediate = bitsToFloat(d0);
            } else if (pInst->iOpCode == EZOP_PUSH_VAR) {
                pInst->uData.iVarIndex = (int)d0;
            } else if (pInst->iOpCode == EZOP_FUNC) {
                pInst->uData.iFuncIndex = (int)d0;
            } else if (isSubProgramOp(pInst->iOpCode)) {
                pInst->uData.sSubProgram.iVarIndex = (int)d0;
                pInst->uData.sSubProgram.iStart = (int)d1;
                pInst->uData.sSubProgram.iEnd = (int)d2;
            } else {
                pInst->uData.iNop = 0;
            }
        }
    }

    if (!validateProgram(pProgram, szError, iErrorSize)) {
        IzProgram_Destroy(pProgram);
        free(pData);
        return NULL;
    }
    free(pData);
    return pProgram;
}
