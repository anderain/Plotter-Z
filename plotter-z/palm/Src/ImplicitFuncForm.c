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

/*====================================================
 * IA subdivision block and stack
 *====================================================*/
typedef struct {
    Int16 x0, y0, x1, y1;
} Block;

#define BLOCK_STACK_SIZE    512

static Block    g_blocks[BLOCK_STACK_SIZE];
static Int16    g_iBlockTop;

static void PushBlock(Int16 x0, Int16 y0, Int16 x1, Int16 y1) {
    Block* p = &g_blocks[g_iBlockTop];
    p->x0 = x0; p->y0 = y0;
    p->x1 = x1; p->y1 = y1;
    ++g_iBlockTop;
}

static void SubdivideBlock(Int16 x0, Int16 y0, Int16 x1, Int16 y1) {
    Int16 xm, ym;
    if (x1 - x0 <= 1 && y1 - y0 <= 1) return;
    xm = (Int16)((x0 + x1) / 2);
    ym = (Int16)((y0 + y1) / 2);
    PushBlock(x0, y0, xm, ym);
    PushBlock(xm, y0, x1, ym);
    PushBlock(x0, ym, xm, y1);
    PushBlock(xm, ym, x1, y1);
}

/*====================================================
 * IA-based implicit function plot
 *====================================================*/
static void RenderImplicitFunction(void) {
    EzIaMachine* pIaVm;
    PZ_FLOAT xScale, yScale;
    Int16 iW, iH;
    Int16 iInitBlockNum = 0, iNumBlockLeft;

    if (g_pVmCartZ == NULL) return;
    if (g_pBmpCanvas == NULL) return;

    pIaVm = EzIaMachine_CreateFrom(g_pVmCartZ);
    if (pIaVm == NULL) return;

    iW = g_pBmpCanvas->iW;
    iH = g_pBmpCanvas->iH;

    xScale = (Camera.xMax - Camera.xMin) / iW;
    if (xScale <= 0.0f) xScale = 1.0f / iW;
    yScale = (Camera.yMax - Camera.yMin) / iH;
    if (yScale <= 0.0f) yScale = 1.0f / iH;

    BmpBuffer_AllClear(g_pBmpCanvas);

    /* Push 32×32 top-level blocks */
    g_iBlockTop = 0;
    {
        Int16 bx, by;
        for (by = 0; by < iH; by += 32) {
            for (bx = 0; bx < iW; bx += 32) {
                PushBlock(bx, by,
                    (Int16)(bx + 32 < iW ? bx + 32 : iW),
                    (Int16)(by + 32 < iH ? by + 32 : iH));
            }
        }
    }
    iNumBlockLeft = iInitBlockNum = g_iBlockTop;

    while (g_iBlockTop > 0) {
        Block* pB;
        Int16 x0, y0, x1, y1;
        EzInterval ivlX, ivlY, ivlResult;

        --g_iBlockTop;
        pB = &g_blocks[g_iBlockTop];
        x0 = pB->x0; y0 = pB->y0;
        x1 = pB->x1; y1 = pB->y1;

        if (x1 <= x0 || y1 <= y0) continue;

        /* IA evaluation on this block */
        ivlX.fLow  = Camera.xMin + x0 * xScale;
        ivlX.fHigh = Camera.xMin + x1 * xScale;
        ivlY.fHigh = Camera.yMax - y0 * yScale;
        ivlY.fLow  = Camera.yMax - y1 * yScale;

        EzIaMachine_SetVariableByIndex(pIaVm, 0, ivlX.fLow, ivlX.fHigh);
        EzIaMachine_SetVariableByIndex(pIaVm, 1, ivlY.fLow, ivlY.fHigh);
        EzIaMachine_Eval(pIaVm, &ivlResult);

        /* No root in this block */
        if (ivlResult.fHigh < 0.0f || ivlResult.fLow > 0.0f)
            continue;

        /* At 1×1 pixel: interval contains zero, draw pixel */
        if (x1 - x0 == 1 && y1 - y0 == 1) {
            BmpBuffer_SetPixel(g_pBmpCanvas, x0, y0, 1);
            continue;
        }

        /* Subdivide */
        SubdivideBlock(x0, y0, x1, y1);

        if (x1 - x0 > 16 && y1 - y0 > 16) {
            WinDrawBitmap(g_pBmpCanvas->pBmp, 0, 0);
            RedrawRecalcProgress(100 - 100 * iNumBlockLeft / iInitBlockNum);
            iNumBlockLeft--;
        }
    }

    /* Final redraw */
    WinDrawBitmap(g_pBmpCanvas->pBmp, 0, 0);

    EzIaMachine_Destroy(pIaVm);
}

Boolean ImplicitFuncFormHandleEvent(EventType * eventP) {
    Boolean handled = false;
    FormType * frmP;

    switch (eventP->eType) {
        case frmOpenEvent:
        {
            frmP = FrmGetActiveForm();
            FrmDrawForm(frmP);

            RenderImplicitFunction();

            WinDrawBitmap(g_pBmpCanvas->pBmp, 0, 0);
            handled = true;
            break;
        }
        case penDownEvent:
            if (FrmAlert(ConfirmReturnAlert) == 0)
                FrmGotoForm(MainForm);
            handled = true;
            break;
    }

    return handled;
}
