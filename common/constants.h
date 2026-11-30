#ifndef _CONSTANTS_H_
#define _CONSTANTS_H_

typedef enum {
    PZF_NONE = 0,
    PZF_SIN,
    PZF_COS,
    PZF_TAN,
    PZF_ASIN,
    PZF_ACOS,
    PZF_ATAN,
    PZF_SQR,
    PZF_EXP,
    PZF_ABS,
    PZF_LOG,
    PZF_LN,
    PZF_LOG_BASE,
    PZF_SINH,
    PZF_COSH,
    PZF_TANH,
    PZF_ASINH,
    PZF_ACOSH,
    PZF_ATANH
} PzFuncIndex;

typedef struct {
    char* szName;
    int iNumArguments;
    PzFuncIndex iIndex;
} PzFuncMeta;

const PzFuncMeta* Constant_GetFunctionMetadataByName    (const char* szFuncName);
const PzFuncMeta* Constant_GetFunctionMetadataByView    (const StringView* pStrView);
const PzFuncMeta* Constant_GetFunctionMetadataByIndex   (PzFuncIndex iIndex);

#endif