#ifndef _INTERPRETER_Z_
#define _INTERPRETER_Z_

/* Workaround for fx-9860 SHC compiler's inability to parse paths correctly */
#if defined(_SH3) || defined(_SH4)
#   ifndef PLATFORM_FX9860
#       define PLATFORM_FX9860
#   endif
#endif

#ifdef PLATFORM_FX9860
#   include "../../evaluator-z/ez.h"
#else
#   include "../evaluator-z/ez.h"
#endif

/*================================================
 * Binary format
 *------------------------------------------------
 *================================================*/

#define IZ_MAGIC                "IZBIN100"
#define IZ_MAGIC_LENGTH         8
#define IZ_HEADER_SIZE          64
#define IZ_INSTRUCTION_SIZE     16

#define IZFLAG_ASSIGN_ZERO      0x01

typedef enum {
    IZOP_NOP = 0,
    IZOP_ASSIGN,
    IZOP_ARRAY,
    IZOP_SET,
    IZOP_GET,
    IZOP_JMP,
    IZOP_JZ,
    IZOP_FOR_INIT,
    IZOP_FOR_TEST,
    IZOP_FOR_NEXT,
    IZOP_BREAK,
    IZOP_SUB_ENTER,
    IZOP_RET,
    IZOP_GOSUB,
    IZOP_STOP,
    IZOP_POINT,
    IZOP_LINE,
    IZOP_CLR
} IzOpCode;

typedef struct {
    int iOpCode;
    int iFlags;
    int iParam;
    int iA;
    int iB;
    int iC;
} IzInstruction;

typedef struct {
    char szMagic[IZ_MAGIC_LENGTH];
    int  iHeaderSize;
    int  iFlags;
    int  iIzOffset;
    int  iIzCount;
    int  iEzOffset;
    int  iEzCount;
    int  iEntryPc;
    int  iNumGlobal;
    int  iNumMaxLocal;
    int  iArrayCount;
    int  iEzStackSize;
    int  iSubCount;
    int  iChecksum;
    int  iReserved;
} IzHeader;

typedef struct {
    IzHeader        sHeader;
    IzInstruction*  pInstructions;
    int             iInstructionCount;
    EzInstruction*  pEzInstructions;
    int             iEzInstructionCount;

    /* Debug information, only populated when compiled from source */
    char**          ppGlobalNames;
    int             iGlobalNameCount;
    char**          ppArrayNames;
    int             iArrayNameCount;
} IzProgram;

const char* IzOpCode_GetName(int iOpCode);

/*================================================
 * Compiler / Binary
 *------------------------------------------------
 *================================================*/

IzProgram*  Iz_CompileSource          (const char* szSource, char* szError, int iErrorSize);
void        IzProgram_Destroy         (IzProgram* pProgram);
int         Iz_BinarySave             (const IzProgram* pProgram, const char* szPath, char* szError, int iErrorSize);
IzProgram*  Iz_BinaryLoad             (const char* szPath, char* szError, int iErrorSize);

/*================================================
 * Canvas
 *------------------------------------------------
 *================================================*/

typedef struct IzCanvas IzCanvas;

IzCanvas*   IzCanvas_Create           (int iWidth, int iHeight);
void        IzCanvas_Destroy          (IzCanvas* pCanvas);
int         IzCanvas_GetWidth         (const IzCanvas* pCanvas);
int         IzCanvas_GetHeight        (const IzCanvas* pCanvas);
void        IzCanvas_Clear            (IzCanvas* pCanvas);
void        IzCanvas_SetPixel         (IzCanvas* pCanvas, int iX, int iY, int iColor);
int         IzCanvas_GetPixel         (const IzCanvas* pCanvas, int iX, int iY);
void        IzCanvas_DrawLine         (IzCanvas* pCanvas, int iX0, int iY0, int iX1, int iY1, int iColor);

/*================================================
 * VM
 *------------------------------------------------
 *================================================*/

typedef struct IzVm IzVm;

IzVm*       IzVm_Create               (const IzProgram* pProgram, int iWidth, int iHeight,
                                       int iMaxCallDepth, int iMaxSteps,
                                       char* szError, int iErrorSize);
void        IzVm_Destroy              (IzVm* pVm);
int         IzVm_Run                  (IzVm* pVm);
const char* IzVm_GetError             (IzVm* pVm);
int         IzVm_GetHaltReason        (IzVm* pVm);
int         IzVm_GetCurrentPc         (IzVm* pVm);

PZ_FLOAT*   IzVm_GetVariables         (IzVm* pVm);
int         IzVm_GetVariableCount     (IzVm* pVm);
int         IzVm_GetGlobalCount       (IzVm* pVm);
int         IzVm_GetArrayCount        (IzVm* pVm);
PZ_FLOAT*   IzVm_GetArray             (IzVm* pVm, int iIndex, int* pLength);
IzCanvas*   IzVm_GetCanvas            (IzVm* pVm);

#endif
