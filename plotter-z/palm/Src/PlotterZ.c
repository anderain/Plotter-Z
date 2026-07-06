#include <PalmOS.h>
#include <PalmOSGlue.h>

/* MathLib headers */
#include "MathLib.h"

/* Core modules */
#include "../../formula-z/fz.h"
#include "../../evaluator-z/ez.h"
#include "../../renderer-z/rz.h"
#include "../../common/utils.h"
#include "../../common/constants.h"

#include "PlotterZ.h"
#include "PlotterZ_Rsc.h"
#include "../../plotter-z/utils/samples.h"

/*********************************************************************
 * Global variables
 *********************************************************************/
PlotterZPreferenceType  g_prefs;
BmpBuffer*              g_pBmpBufFormula;
BmpBuffer*              g_pBmpCanvas;
BmpBuffer*              g_pBmpProgress;

int             g_iFuncType     = FUNC_TYPE_CARTESIAN;
FzAstNode*      g_pAstCartZ     = NULL;
EzMachine*      g_pVmCartZ      = NULL;

FzAstNode*      g_pAstParm[]    = { NULL, NULL, NULL };
EzMachine*      g_pVmParm[]     = { NULL, NULL, NULL };

RenderNode*     g_pRenderNode   = NULL;
RenderConfig    g_rzConfig;

/*====================================================
 * Surface data
 *====================================================*/

static const char* szFuncTypeLabel[] = { "CARTESIAN", "PARAMETRIC" };

/* Vertex Buffer */
NUMERIC g_fVertexBuf[VERTEX_BUFFER_SIZE];

/* Cartesian */
NUMERIC *g_fCartXBuf = g_fVertexBuf;
NUMERIC *g_fCartYBuf = g_fVertexBuf + X_GRID_MAX;
NUMERIC *g_fCartZBuf = g_fVertexBuf + X_GRID_MAX + Y_GRID_MAX;

/* Parametric */
NUMERIC *g_fParmXBuf = g_fVertexBuf;
NUMERIC *g_fParmYBuf = g_fVertexBuf + U_GRID_MAX * V_GRID_MAX;
NUMERIC *g_fParmZBuf = g_fVertexBuf + U_GRID_MAX * V_GRID_MAX * 2;

/*********************************************************************
 * Internal Constants
 *********************************************************************/

/* Define the minimum OS version we support */
#define ourMinVersion    sysMakeROMVersion(3,0,0,sysROMStageDevelopment,0)
#define kPalmOS20Version sysMakeROMVersion(2,0,0,sysROMStageDevelopment,0)

/* Common function */
void* GetObjectPtr(UInt16 objectID) {
    FormType * frmP;

    frmP = FrmGetActiveForm();
    return FrmGetObjectPtr(frmP, FrmGetObjectIndex(frmP, objectID));
}

void RedrawRecalcProgress(Int16 iPct) {
    char szBuf[32];
    Int16 iLen, iBarW, iBarH, iBarX, iBarY, iFillW;
    Int16 iTextX, iTextY;
    Int16 iCW, iCH;

    iCW = g_pBmpProgress->iW;
    iCH = g_pBmpProgress->iH;
    iBarW = iCW - 8;
    iBarH = CURRENT_FONT_HEIGHT * 2;
    iBarX = (iCW - iBarW) / 2;
    iBarY = 2 + CURRENT_FONT_HEIGHT + 2;  /* 2px gap + text + 2px gap */

    BmpBuffer_AllClear(g_pBmpProgress);

    /* "Recalc ..." label, centered */
    iLen = (Int16)(StrLen("Recalc ...") * CURRENT_FONT_WIDTH);
    BmpBuffer_PutText(g_pBmpProgress, (iCW - iLen) / 2, 2,
        (UInt8*)"Recalc ...", 1);

    /* Progress bar fill */
    BmpBuffer_FillRect(g_pBmpProgress, iBarX, iBarY, iBarW, iBarH, 0);

    /* Progress bar border */
    BmpBuffer_PlotLine(g_pBmpProgress,
        iBarX, iBarY, (Int16)(iBarX + iBarW - 1), iBarY, 1);
    BmpBuffer_PlotLine(g_pBmpProgress,
        iBarX, (Int16)(iBarY + iBarH - 1),
        (Int16)(iBarX + iBarW - 1), (Int16)(iBarY + iBarH - 1), 1);
    BmpBuffer_PlotLine(g_pBmpProgress,
        iBarX, iBarY, iBarX, (Int16)(iBarY + iBarH - 1), 1);
    BmpBuffer_PlotLine(g_pBmpProgress,
        (Int16)(iBarX + iBarW - 1), iBarY,
        (Int16)(iBarX + iBarW - 1), (Int16)(iBarY + iBarH - 1), 1);

    /* Percentage text */
    StrPrintF(szBuf, "%d%%", iPct);
    iLen = (Int16)(StrLen(szBuf) * CURRENT_FONT_WIDTH);
    iTextX = iBarX + (iBarW - iLen) / 2;
    iTextY = iBarY + (iBarH - CURRENT_FONT_HEIGHT) / 2;
    BmpBuffer_PutText(g_pBmpProgress, iTextX, iTextY, (UInt8*)szBuf, 1);

    /* Filled portion invert */
    iFillW = iBarW * iPct / 100;
    if (iFillW > iBarW) iFillW = iBarW;
    if (iFillW > 0)
        BmpBuffer_InvertRect(g_pBmpProgress, iBarX + 1, iBarY + 1,
            (Int16)(iFillW - 2), (Int16)(iBarH - 2));

    WinDrawBitmap(g_pBmpProgress->pBmp, (160 - iCW) / 2, (160 - iCH) / 2);
}

/*********************************************************************
 * Application
 *********************************************************************/

static Boolean AppHandleEvent(EventType * eventP) {
    UInt16 formId;
    FormType * frmP;

    if (eventP->eType == frmLoadEvent) {
        formId = eventP->data.frmLoad.formID;
        frmP = FrmInitForm(formId);
        FrmSetActiveForm(frmP);

        switch (formId) {
            case MainForm:
                FrmSetEventHandler(frmP, MainFormHandleEvent);
                break;

            case GraphForm:
                FrmSetEventHandler(frmP, GraphFormHandleEvent);
                break;

            case ImplicitFuncForm:
                FrmSetEventHandler(frmP, ImplicitFuncFormHandleEvent);
                break;
        }
        return true;
    }

    return false;
}

static void AppEventLoop(void) {
    UInt16 error;
    EventType event;

    do
    {
        EvtGetEvent(&event, evtWaitForever);

        if (! SysHandleEvent(&event)) {
            if (! MenuHandleEvent(0, &event, &error)) {
                if (! AppHandleEvent(&event)) {
                    FrmDispatchEvent(&event);
                }
            }
        }
    } while (event.eType != appStopEvent);
}

static Err AppStart(void) {
    UInt16 prefsSize;

    /* load the MathLib library */
    {
        MathLibRef = sysInvalidRefNum;

        if (errNone != SysLibFind(MathLibName, &MathLibRef)) {
            SysLibLoad(LibType, MathLibCreator, &MathLibRef);
        }

        if (MathLibRef != sysInvalidRefNum) {
            if (mlErrNone != MathLibOpen(MathLibRef, MathLibVersion)) {
                MathLibRef = sysInvalidRefNum;
            }
        }
    }

    /* Create bitmap buffers */
    g_pBmpBufFormula    = BmpBuffer_Create(160, 130);
    g_pBmpCanvas        = BmpBuffer_Create(160, 160);
    g_pBmpProgress      = BmpBuffer_Create(80, 32);

    /* Set up renderer-Z config */
    RenderConfig_GetDefaultStyle(&g_rzConfig);
    RenderConfig_CalculateBigSymbolPoints(&g_rzConfig);
    g_rzConfig.sInterfaces.setPixel = RzSetPixel;
    g_rzConfig.sInterfaces.plotLine = RzPlotLine;
    g_rzConfig.sInterfaces.putChar  = RzPutChar;

    /* Initialize Camera defaults */
    PzCamera_Initialize();
    Camera.uGrid = U_GRID_MAX;
    Camera.vGrid = V_GRID_MAX;

    /* Read saved preferences */
    prefsSize = sizeof(g_prefs);
    if (PrefGetAppPreferences(
        appFileCreator, appPrefID, &g_prefs, &prefsSize, true) ==
        noPreferenceFound) {
        g_prefs.pref1 = false;
        g_prefs.pref2[0] = '\0';
    }

    return errNone;
}

static void AppStop(void) {
    int i;

    PrefSetAppPreferences(
        appFileCreator, appPrefID, appPrefVersionNum,
        &g_prefs, sizeof(g_prefs), true);

    FrmCloseAllForms();

    /* Destroy renderer-Z objects */
    if (g_pRenderNode != NULL) {
        RenderNode_Destroy(g_pRenderNode);
        g_pRenderNode = NULL;
    }
    if (g_pAstCartZ != NULL) {
        FzAstNode_Destroy(g_pAstCartZ);
        g_pAstCartZ = NULL;
    }
    for (i = 0; i < 3; ++i) {
        if (g_pAstParm[i] != NULL) {
            FzAstNode_Destroy(g_pAstParm[i]);
            g_pAstParm[i] = NULL;
        }
    }
    if (g_pVmCartZ != NULL) {
        EzMachine_Destroy(g_pVmCartZ);
        g_pVmCartZ = NULL;
    }
    for (i = 0; i < 3; ++i) {
        if (g_pVmParm[i] != NULL) {
            EzMachine_Destroy(g_pVmParm[i]);
            g_pVmParm[i] = NULL;
        }
    }

    /* Destroy bitmap buffers */
    BmpBuffer_Destroy(g_pBmpCanvas);
    BmpBuffer_Destroy(g_pBmpBufFormula);
    BmpBuffer_Destroy(g_pBmpProgress);

    /* unload the MathLib library */
    if (MathLibRef != sysInvalidRefNum) {
        UInt16 useCount;

        MathLibClose(MathLibRef, &useCount);
        if (useCount == 0) {
            SysLibRemove(MathLibRef);
        }

        MathLibRef = sysInvalidRefNum;
    }
}

static Err RomVersionCompatible(UInt32 requiredVersion, UInt16 launchFlags) {
    UInt32 romVersion;

    FtrGet(sysFtrCreator, sysFtrNumROMVersion, &romVersion);
    if (romVersion < requiredVersion) {
        if ((launchFlags &
            (sysAppLaunchFlagNewGlobals | sysAppLaunchFlagUIApp)) ==
            (sysAppLaunchFlagNewGlobals | sysAppLaunchFlagUIApp)) {
            FrmAlert (RomIncompatibleAlert);

            if (romVersion < kPalmOS20Version) {
                AppLaunchWithCommand(
                    sysFileCDefaultApp,
                    sysAppLaunchCmdNormalLaunch, NULL);
            }
        }

        return sysErrRomIncompatible;
    }

    return errNone;
}

UInt32 PilotMain(UInt16 cmd, MemPtr cmdPBP, UInt16 launchFlags) {
    Err error;

    error = RomVersionCompatible (ourMinVersion, launchFlags);
    if (error) return (error);

    switch (cmd) {
        case sysAppLaunchCmdNormalLaunch:
            error = AppStart();
            if (error)
                return error;

            FrmGotoForm(MainForm);
            AppEventLoop();

            AppStop();
            break;
    }

    return errNone;
}
