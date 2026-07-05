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

int g_iProjection = PERSPECTIVE;

/* Canvas UI*/
#define CORNER_SIZE         10
#define CORNER_TEXT_X       2
#define CORNER_TEXT_Y       1

/* Interaction */
static Int16 	g_iDrawMode = 0; /* 0=Camera, 1=Pan Move, 2=Zoom, 3=Fov */
static Boolean 	g_bDrawBox = false;
static Boolean 	g_bDrawAxes = false;
static Boolean 	g_bDrawFooter = true;
static Boolean 	g_bDrawPenDown = false;
static Int16 	g_iDrawPrevX, g_iDrawPrevY;
static Int16 	g_iDrawZoomAccum = 0;
static Int16 	g_iFovAccum = 0;
static Int16 	g_iSurfaceDragThreshold = 12;
static UInt32 	g_dwLastDrawUpdate = 0;

/*====================================================
 * Recalculate surface geometry
 *====================================================*/

static void RedrawRecalcProgress(Int16 iPct) {
    char szBuf[32];
    Int16 iLen, iBarW, iBarH, iBarX, iBarY, iFillW;
    Int16 iTextX, iTextY, iLabelY;
    Int16 iCW, iCH;

    iCW = g_pBmpProgress->iW;
    iCH = g_pBmpProgress->iH;
    iBarW = iCW * 2 / 3;
    iBarH = CURRENT_FONT_HEIGHT * 2;
    iBarX = (iCW - iBarW) / 2;
    iBarY = (iCH - iBarH) / 2;

    BmpBuffer_AllClear(g_pBmpProgress);

    /* "Recalc ..." label above bar */
    iLen = (Int16)(StrLen("Recalc ...") * CURRENT_FONT_WIDTH);
    iLabelY = iBarY - CURRENT_FONT_HEIGHT - 2;
    if (iLabelY < 0) iLabelY = 0;
    BmpBuffer_PutText(g_pBmpProgress, (iCW - iLen) / 2,
        iLabelY, (UInt8*)"Recalc ...", 1);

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

    WinDrawBitmap(g_pBmpProgress->pBmp, 0, (160 - g_pBmpProgress->iH) / 2);
}

static void RecalcCartesian(void) {
    int iX, iY;
    PZ_FLOAT fX[X_GRID_MAX];
    PZ_FLOAT fY[Y_GRID_MAX];
    PZ_FLOAT fZ;

    /* Compute actual x, y sample positions and store in buffers */
    for (iX = 0; iX < Camera.xGrid; ++iX) {
        fX[iX] = Camera.xMin + (Camera.xMax - Camera.xMin) * iX / (Camera.xGrid - 1);
    }
    for (iY = 0; iY < Camera.yGrid; ++iY) {
        fY[iY] = Camera.yMin + (Camera.yMax - Camera.yMin) * iY / (Camera.yGrid - 1);
    }

    /* Evaluate z = f(x, y) for every grid point */
    for (iX = 0; iX < Camera.xGrid; ++iX) {
        for (iY = 0; iY < Camera.yGrid; ++iY) {
            EzMachine_SetVariableByIndex(g_pVmCartZ, 0, fX[iX]);
            EzMachine_SetVariableByIndex(g_pVmCartZ, 1, fY[iY]);
            /* Evaluate the z value */
            fZ = EzMachine_Eval(g_pVmCartZ);
            /* Normalize z into [-1, 1] based on the z-axis bounds */
            CART_Z_BUF(iX, iY) = NUM_VAL(2.0f * (fZ - (Camera.zMax + Camera.zMin) / 2.0f) / (Camera.zMax - Camera.zMin));
        }
        RedrawRecalcProgress((iX + 1) * 100 / Camera.xGrid);
    }

    /* Normalize x and y grid coordinates into [-1, 1] */
    for (iX = 0; iX < Camera.xGrid; ++iX) {
        g_fCartXBuf[iX] = NUM_VAL(2.0f * (fX[iX] - (Camera.xMax + Camera.xMin) / 2.0f) / (Camera.xMax - Camera.xMin));
    }
    for (iY = 0; iY < Camera.yGrid; ++iY) {
        g_fCartYBuf[iY] = NUM_VAL(2.0f * (fY[iY] - (Camera.yMax + Camera.yMin) / 2.0f) / (Camera.yMax - Camera.yMin));
    }
}

static void RecalcParametric(void) {
    int iU, iV, i;
    PZ_FLOAT fU, fV;
    PZ_FLOAT fPoint[3];

    if (!g_pVmParm[0] || !g_pVmParm[1] || !g_pVmParm[2]) {
        return;
    }

    for (iU = 0; iU < Camera.uGrid; ++iU) {
        fU = Camera.uMin + (Camera.uMax - Camera.uMin) * iU / (Camera.uGrid - 1);
        for (iV = 0; iV < Camera.vGrid; ++iV) {
            fV = Camera.vMin + (Camera.vMax - Camera.vMin) * iV / (Camera.vGrid - 1);
            /* Evaluate x */
            for (i = 0; i < 3; ++i) {
                EzMachine_SetVariableByIndex(g_pVmParm[i], 0, fU);
                EzMachine_SetVariableByIndex(g_pVmParm[i], 1, fV);
                fPoint[i] = EzMachine_Eval(g_pVmParm[i]);
            }
            /* Normalize */
            PARM_X_BUF(iU, iV) = NUM_VAL(2.0f * (fPoint[0] - (Camera.xMax + Camera.xMin) / 2.0f) / (Camera.xMax - Camera.xMin));
            PARM_Y_BUF(iU, iV) = NUM_VAL(2.0f * (fPoint[1] - (Camera.yMax + Camera.yMin) / 2.0f) / (Camera.yMax - Camera.yMin));
            PARM_Z_BUF(iU, iV) = NUM_VAL(2.0f * (fPoint[2] - (Camera.zMax + Camera.zMin) / 2.0f) / (Camera.zMax - Camera.zMin));
        }
        RedrawRecalcProgress((iU + 1) * 100 / Camera.uGrid);
    }
}

static int RecalcSurface() {
    RedrawRecalcProgress(0);

    switch (g_iFuncType) {
        case FUNC_TYPE_CARTESIAN:
            RecalcCartesian();
            break;
        case FUNC_TYPE_PARAMETRIC:
            RecalcParametric();
            break;
    }
    return 1;
}

/*====================================================
 * Draw wireframe to bitmap
 *====================================================*/
static void DrawCartSurfaceWireframe(void (*xyz2xy)(NUMERIC, NUMERIC, NUMERIC, int*, int *)) {
    int iX, iY, x0, y0, x1, y1;
    NUMERIC z0, z1;

    for (iX = 0; iX < Camera.xGrid; ++iX) {
        iY = 0;
        xyz2xy(g_fCartXBuf[iX], g_fCartYBuf[iY], z0 = CART_Z_BUF(iX, iY), &x0, &y0); 
        for (iY = 0; iY < Camera.yGrid; ++iY) {
            xyz2xy(g_fCartXBuf[iX], g_fCartYBuf[iY], z1 = CART_Z_BUF(iX, iY), &x1, &y1); 
            if (
                z0 <= NUM_VAL(1.0f) &&
                z0 >= NUM_VAL(-1.0f) &&
                z1 <= NUM_VAL(1.0f) &&
                z1 >= NUM_VAL(-1.0f)
            ) {
                BmpBuffer_PlotLine(g_pBmpCanvas, x0, y0, x1, y1, 1);
            }
            x0 = x1, y0 = y1, z0 = z1;
        }
    }

    for (iY = 0; iY < Camera.yGrid; ++iY) {
        iX = 0;
        xyz2xy(g_fCartXBuf[iX], g_fCartYBuf[iY], z0 = CART_Z_BUF(iX, iY), &x0, &y0); 
        for (iX = 0; iX < Camera.xGrid; ++iX) {
            xyz2xy(g_fCartXBuf[iX], g_fCartYBuf[iY], z1 = CART_Z_BUF(iX, iY), &x1, &y1); 
            if (
                z0 <= NUM_VAL(1.0f) &&
                z0 >= NUM_VAL(-1.0f) &&
                z1 <= NUM_VAL(1.0f) &&
                z1 >= NUM_VAL(-1.0f)
            ) {
                BmpBuffer_PlotLine(g_pBmpCanvas, x0, y0, x1, y1, 1);
            }
            x0 = x1, y0 = y1, z0 = z1;
        }
    }
}

static void DrawParmSurfaceWireframe(void (*xyz2xy)(NUMERIC, NUMERIC, NUMERIC, int*, int *)) {
    int iU, iV, x0, y0, x1, y1;
    for (iV = 0; iV < Camera.vGrid; ++iV) {
        iU = 0;
        xyz2xy(PARM_X_BUF(iU, iV), PARM_Y_BUF(iU, iV), PARM_Z_BUF(iU, iV), &x0, &y0); 
        for (iU = 0; iU < Camera.uGrid; ++iU) {
            xyz2xy(PARM_X_BUF(iU, iV), PARM_Y_BUF(iU, iV), PARM_Z_BUF(iU, iV), &x1, &y1);
            BmpBuffer_PlotLine(g_pBmpCanvas, x0, y0, x1, y1, 1);
            x0 = x1, y0 = y1;
        }
    }
    for (iU = 0; iU < Camera.uGrid; ++iU) {
        iV = 0;
        xyz2xy(PARM_X_BUF(iU, iV), PARM_Y_BUF(iU, iV), PARM_Z_BUF(iU, iV), &x0, &y0); 
        for (iV = 0; iV < Camera.vGrid; ++iV) {
            xyz2xy(PARM_X_BUF(iU, iV), PARM_Y_BUF(iU, iV), PARM_Z_BUF(iU, iV), &x1, &y1); 
            BmpBuffer_PlotLine(g_pBmpCanvas, x0, y0, x1, y1, 1);
            x0 = x1, y0 = y1;
        }
    }
}

/*====================================================
 * Redraw wireframe on canvas
 *====================================================*/
static void RefreshCameraTrigBuf(void) {
#ifdef USE_FIXED_POINT
    Camera.uTrigBuf.sFixed.sinA = PZ_FLOAT_TO_FIXED(sin(Camera.iAlphaDeg * PZ_PI / 180));
    Camera.uTrigBuf.sFixed.cosA = PZ_FLOAT_TO_FIXED(cos(Camera.iAlphaDeg * PZ_PI / 180));
    Camera.uTrigBuf.sFixed.sinB = PZ_FLOAT_TO_FIXED(sin(Camera.iBetaDeg * PZ_PI / 180));
    Camera.uTrigBuf.sFixed.cosB = PZ_FLOAT_TO_FIXED(cos(Camera.iBetaDeg * PZ_PI / 180));
#else
    Camera.uTrigBuf.sFloat.sinA = (PZ_FLOAT)sin(Camera.iAlphaDeg * PZ_PI / 180);
    Camera.uTrigBuf.sFloat.cosA = (PZ_FLOAT)cos(Camera.iAlphaDeg * PZ_PI / 180);
    Camera.uTrigBuf.sFloat.sinB = (PZ_FLOAT)sin(Camera.iBetaDeg * PZ_PI / 180);
    Camera.uTrigBuf.sFloat.cosB = (PZ_FLOAT)cos(Camera.iBetaDeg * PZ_PI / 180);
#endif
}

static void DrawBoxEdges(void (*xyz2xy)(NUMERIC, NUMERIC, NUMERIC, int*, int *)) {
    static const Vertex BoxVertices[] = {
        { NUM_VAL(1.0f),    NUM_VAL(1.0f),  NUM_VAL(1.0f)   },
        { NUM_VAL(-1.0f),   NUM_VAL(1.0f),  NUM_VAL(1.0f)   },
        { NUM_VAL(-1.0f),   NUM_VAL(-1.0f), NUM_VAL(1.0f)   },
        { NUM_VAL(1.0f),    NUM_VAL(-1.0f), NUM_VAL(1.0f)   },
        { NUM_VAL(1.0f),    NUM_VAL(1.0f),  NUM_VAL(-1.0f)  },
        { NUM_VAL(-1.0f),   NUM_VAL(1.0f),  NUM_VAL(-1.0f)  },
        { NUM_VAL(-1.0f),   NUM_VAL(-1.0f), NUM_VAL(-1.0f)  },
        { NUM_VAL(1.0f),    NUM_VAL(-1.0f), NUM_VAL(-1.0f)  },
    };

    static const Edge BoxEdges[] = {
        { 0, 1 }, { 1, 2 }, { 2, 3 }, { 3, 0 },
        { 4, 5 }, { 5, 6 }, { 6, 7 }, { 7, 4 },
        { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 }
    };

    static const int numEdges = sizeof(BoxEdges) / sizeof(BoxEdges[0]);
    int i;

    for (i = 0; i < numEdges; ++i) {
        const Edge* e = BoxEdges + i;
        const Vertex* v0 = BoxVertices + e->i0;
        const Vertex* v1 = BoxVertices + e->i1;
        int x0, y0, x1, y1;

        xyz2xy(v0->x, v0->y, v0->z, &x0, &y0); 
        xyz2xy(v1->x, v1->y, v1->z, &x1, &y1); 
        BmpBuffer_PlotLine(g_pBmpCanvas, x0, y0, x1, y1, 1);
    }
}

#define AXES_ARROW_SIZE (0.05f)

static void DrawAxes(void (*xyz2xy)(NUMERIC, NUMERIC, NUMERIC, int*, int *)) {
    static const Vertex AxesVertices[] = {
        /* [0] Origin */
        { NUM_VAL(0), NUM_VAL(0),  NUM_VAL(0) },
        /* [1] X-axis direction */
        { NUM_VAL(1), NUM_VAL(0),  NUM_VAL(0) },
        /* [2] X-axis arrow line (upper) */
        { NUM_VAL(1 - AXES_ARROW_SIZE), NUM_VAL(AXES_ARROW_SIZE),  NUM_VAL(0) },
        /* [3] X-axis arrow line (lower) */
        { NUM_VAL(1 - AXES_ARROW_SIZE), NUM_VAL(-AXES_ARROW_SIZE),  NUM_VAL(0) },
        /* [4] Y-axis direction */
        { NUM_VAL(0), NUM_VAL(1),  NUM_VAL(0) },
        /* [5] Y-axis arrow line (upper) */
        { NUM_VAL(AXES_ARROW_SIZE), NUM_VAL(1 - AXES_ARROW_SIZE),  NUM_VAL(0) },
        /* [6] Y-axis arrow line (lower) */
        { NUM_VAL(-AXES_ARROW_SIZE), NUM_VAL(1 - AXES_ARROW_SIZE),  NUM_VAL(0) },
        /* [7] Z-axis direction */
        { NUM_VAL(0), NUM_VAL(0),  NUM_VAL(1) },
        /* [8] Z-axis arrow line (upper) */
        { NUM_VAL(AXES_ARROW_SIZE), NUM_VAL(0),  NUM_VAL(1 - AXES_ARROW_SIZE ) },
        /* [9] Z-axis arrow line (lower) */
        { NUM_VAL(-AXES_ARROW_SIZE), NUM_VAL(-0),  NUM_VAL(1 - AXES_ARROW_SIZE) },
    };

    static const Edge AxesEdges[] = {
        { 0, 1 }, { 1, 2 }, { 1, 3 },   /* X-axis */
        { 0, 4 }, { 4, 5 }, { 4, 6 },   /* Y-axis */
        { 0, 7 }, { 7, 8 }, { 7, 9 }    /* Z-axis */
    };

    static const int numEdges = sizeof(AxesEdges) / sizeof(AxesEdges[0]);
    int i;

    for (i = 0; i < numEdges; ++i) {
        const Edge* e = AxesEdges + i;
        const Vertex* v0 = AxesVertices + e->i0;
        const Vertex* v1 = AxesVertices + e->i1;
        int x0, y0, x1, y1;

        xyz2xy(v0->x, v0->y, v0->z, &x0, &y0); 
        xyz2xy(v1->x, v1->y, v1->z, &x1, &y1); 
        BmpBuffer_PlotLine(g_pBmpCanvas, x0, y0, x1, y1, 1);
    }
}

static void RedrawCanvas() {
    void (*xyz2xy)(NUMERIC, NUMERIC, NUMERIC, int*, int *) = NULL;

    switch (g_iProjection) {
        case PERSPECTIVE:
            xyz2xy = PerspProject;
            break;
        case ORTHOGRAPHIC:
        default:
            xyz2xy = OrthoProject;
            break;
    }

	RefreshCameraTrigBuf();
    BmpBuffer_AllClear(g_pBmpCanvas);

	/* Box */
    if (g_bDrawBox) DrawBoxEdges(xyz2xy);

	/* Aexs */
    if (g_bDrawAxes) DrawAxes(xyz2xy);

	/* Surface */
    switch (g_iFuncType) {
        case FUNC_TYPE_CARTESIAN:
            DrawCartSurfaceWireframe(xyz2xy);
            break;
        case FUNC_TYPE_PARAMETRIC:
            DrawParmSurfaceWireframe(xyz2xy);
            break;
    }
}

/*====================================================
 * Draw UI indicators on canvas
 *====================================================*/
static void DrawGraphUI(BmpBuffer* pBuf) {
    Int16 iW, iH, iBarY;

    iW = pBuf->iW;
    iH = pBuf->iH;
    iBarY = (Int16)(iH - CURRENT_FONT_HEIGHT);

    /* Top-left: back icon */
    BmpBuffer_FillRect(pBuf, 0, 0, CORNER_SIZE, CORNER_SIZE, 1);
    BmpBuffer_PutChar(pBuf, CORNER_TEXT_X, CORNER_TEXT_Y, '\x17', 0);

    if (!g_bDrawFooter) {
        /* Footer hidden - show only H at bottom-right to re-show */
        BmpBuffer_FillRect(pBuf, (Int16)(iW - CORNER_SIZE),
            (Int16)(iH - CORNER_SIZE), CORNER_SIZE, CORNER_SIZE, 1);
        BmpBuffer_PutChar(pBuf, (Int16)(iW - CORNER_SIZE + CORNER_TEXT_X),
            (Int16)(iH - CORNER_SIZE + CORNER_TEXT_Y), 'H', 0);
        return;
    }

    /* Clear footer area */
    BmpBuffer_FillRect(pBuf, 0, iBarY, iW, CURRENT_FONT_HEIGHT, 0);

    /* Bottom bar: draw text in color 1, then reverse bar */
    {
        /* Mode letters: C P Z [F] */
        BmpBuffer_PutChar(pBuf, 3,  iBarY, 'C', 1);
        BmpBuffer_PutChar(pBuf, 13, iBarY, 'P', 1);
        BmpBuffer_PutChar(pBuf, 23, iBarY, 'Z', 1);
        if (g_iProjection == PERSPECTIVE)
            BmpBuffer_PutChar(pBuf, 33, iBarY, 'F', 1);

        /* Middle: ORTHO/PERSP */
        {
            const char* szProj = (g_iProjection == ORTHOGRAPHIC) ? "ORTHO" : "PERSP";
            Int16 iLen = (Int16)(5 * CURRENT_FONT_WIDTH);
            BmpBuffer_PutText(pBuf, (Int16)((iW - iLen) / 2), iBarY,
                (const UInt8*)szProj, 1);
        }

        /* Right: R B A H */
        BmpBuffer_PutChar(pBuf, (Int16)(iW - 40), iBarY, 'R', 1);
        BmpBuffer_PutChar(pBuf, (Int16)(iW - 30), iBarY,
            g_bDrawBox ? 'B' : 'b', 1);
        BmpBuffer_PutChar(pBuf, (Int16)(iW - 20), iBarY,
            g_bDrawAxes ? 'A' : 'a', 1);
        BmpBuffer_PutChar(pBuf, (Int16)(iW - 10), iBarY, 'H', 1);
    }

    /* Invert entire bar */
    BmpBuffer_InvertRect(pBuf, 0, iBarY, iW, CURRENT_FONT_HEIGHT);

    /* Highlight selected mode */
    {
        Int16 iX = (Int16)(2 + g_iDrawMode * 10);
        BmpBuffer_InvertRect(pBuf, iX, iBarY, 8, CURRENT_FONT_HEIGHT);
    }
}

Boolean GraphFormHandleEvent(EventType * eventP) {
	Boolean handled = false;
	FormType * frmP;

	switch (eventP->eType) {
		case frmOpenEvent:
		{
			frmP = FrmGetActiveForm();
			FrmDrawForm(frmP);
			Camera.iViewportS = g_pBmpCanvas->iH / 2;
			Camera.iViewportX = g_pBmpCanvas->iW / 2;
			Camera.iViewportY = g_pBmpCanvas->iH / 2;

			if (RecalcSurface()) {
				RedrawCanvas(g_pBmpCanvas);
				DrawGraphUI(g_pBmpCanvas);
			}
			WinDrawBitmap(g_pBmpCanvas->pBmp, 0, 0);
			handled = true;
			break;
		}

		case penDownEvent:
		{
			Int16 iTapX = eventP->screenX;
			Int16 iTapY = eventP->screenY;
			Int16 iBarY = (Int16)(g_pBmpCanvas->iH - CURRENT_FONT_HEIGHT);

			/* Top-left corner (back icon) */
			if (iTapX >= 0 && iTapX < CORNER_SIZE
			    && iTapY >= 0 && iTapY < CORNER_SIZE) {
				FrmGotoForm(MainForm);
				handled = true;
				break;
			}

			/* Bottom bar interaction */
			if (g_bDrawFooter && iTapY >= iBarY) {
				/* Left mode buttons: C P Z [F] */
				if (iTapX < 42) {
					Int16 iMode;
					iMode = iTapX / 10;
					if (iMode >= 0 && iMode < 3) {
						g_iDrawMode = iMode;
					} else if (iMode == 3 && g_iProjection == PERSPECTIVE) {
						g_iDrawMode = 3;
					} else {
						handled = true;
						break;
					}
					RedrawCanvas(g_pBmpCanvas);
					DrawGraphUI(g_pBmpCanvas);
					WinDrawBitmap(g_pBmpCanvas->pBmp, 0, 0);
					handled = true;
					break;
				}

				/* Middle: ORTHO/PERSP toggle */
				if (iTapX >= 55 && iTapX <= 105) {
					g_iProjection = !g_iProjection;
					RedrawCanvas(g_pBmpCanvas);
					DrawGraphUI(g_pBmpCanvas);
					WinDrawBitmap(g_pBmpCanvas->pBmp, 0, 0);
					handled = true;
					break;
				}

				/* Right buttons: R B A H */
				{
					Int16 iRightX = (Int16)(g_pBmpCanvas->iW - 40);
					if (iTapX >= iRightX && iTapX < iRightX + 10) {
						/* Reset */
						PzCamera_Reset(g_pBmpCanvas->iW / 2, g_pBmpCanvas->iH / 2);
						RedrawCanvas(g_pBmpCanvas);
						DrawGraphUI(g_pBmpCanvas);
						WinDrawBitmap(g_pBmpCanvas->pBmp, 0, 0);
						handled = true;
						break;
					}
					if (iTapX >= iRightX + 10 && iTapX < iRightX + 20) {
						/* Toggle bounding box */
						g_bDrawBox = !g_bDrawBox;
						RedrawCanvas(g_pBmpCanvas);
						DrawGraphUI(g_pBmpCanvas);
						WinDrawBitmap(g_pBmpCanvas->pBmp, 0, 0);
						handled = true;
						break;
					}
					if (iTapX >= iRightX + 20 && iTapX < iRightX + 30) {
						/* Toggle axes */
						g_bDrawAxes = !g_bDrawAxes;
						RedrawCanvas(g_pBmpCanvas);
						DrawGraphUI(g_pBmpCanvas);
						WinDrawBitmap(g_pBmpCanvas->pBmp, 0, 0);
						handled = true;
						break;
					}
					if (iTapX >= iRightX + 30 && iTapX < iRightX + 40) {
						/* Toggle footer */
						g_bDrawFooter = !g_bDrawFooter;
						RedrawCanvas(g_pBmpCanvas);
						DrawGraphUI(g_pBmpCanvas);
						WinDrawBitmap(g_pBmpCanvas->pBmp, 0, 0);
						handled = true;
						break;
					}
				}
				handled = true;
				break;
			}

			/* Footer hidden: tap bottom-right to re-show */
			if (!g_bDrawFooter
			    && iTapX >= g_pBmpCanvas->iW - CORNER_SIZE
			    && iTapY >= g_pBmpCanvas->iH - CORNER_SIZE) {
				g_bDrawFooter = true;
				RedrawCanvas(g_pBmpCanvas);
				DrawGraphUI(g_pBmpCanvas);
				WinDrawBitmap(g_pBmpCanvas->pBmp, 0, 0);
				handled = true;
				break;
			}

			/* Canvas drag (no footer interference) */
			g_bDrawPenDown = true;
			g_iDrawPrevX = iTapX;
			g_iDrawPrevY = iTapY;
			g_iDrawZoomAccum = 0;
			g_iFovAccum = 0;
			handled = true;
			break;
		}

		case penMoveEvent:
			if (g_bDrawPenDown) {
				Int16 iDeltaX, iDeltaY;
				Int16 iCurX, iCurY;
				Boolean bChanged = false;

				iCurX = eventP->screenX;
				iCurY = eventP->screenY;
				iDeltaX = iCurX - g_iDrawPrevX;
				iDeltaY = iCurY - g_iDrawPrevY;
				g_iDrawPrevX = iCurX;
				g_iDrawPrevY = iCurY;

				if (iDeltaX == 0 && iDeltaY == 0) break;

				switch (g_iDrawMode) {
					case 0: /* Camera */
						Camera.iBetaDeg  = (Int16)(Camera.iBetaDeg - iDeltaX);
						Camera.iAlphaDeg = (Int16)(Camera.iAlphaDeg - iDeltaY);
						Camera.iBetaDeg  = (Int16)(Camera.iBetaDeg % 360);
						if (Camera.iBetaDeg < 0) Camera.iBetaDeg = (Int16)(Camera.iBetaDeg + 360);
						Camera.iAlphaDeg = (Int16)(Camera.iAlphaDeg % 360);
						if (Camera.iAlphaDeg < 0) Camera.iAlphaDeg = (Int16)(Camera.iAlphaDeg + 360);
						bChanged = true;
						break;
					case 1: /* Pan Move */
						Camera.iViewportX = (Int16)(Camera.iViewportX + iDeltaX);
						Camera.iViewportY = (Int16)(Camera.iViewportY + iDeltaY);
						bChanged = true;
						break;
					case 2: /* Zoom */
						g_iDrawZoomAccum = (Int16)(g_iDrawZoomAccum - iDeltaY);
						if (g_iDrawZoomAccum >= DRAW_ZOOM_THRESHOLD) {
							if (Camera.iZoomLevel > 0) Camera.iZoomLevel--;
							g_iDrawZoomAccum = 0;
							bChanged = true;
						} else if (g_iDrawZoomAccum <= -DRAW_ZOOM_THRESHOLD) {
							if (Camera.iZoomLevel < iNumZoomLevel - 1) Camera.iZoomLevel++;
							g_iDrawZoomAccum = 0;
							bChanged = true;
						}
						break;
					case 3: /* Fov */
						g_iFovAccum = (Int16)(g_iFovAccum - iDeltaY);
						if (g_iFovAccum >= FOV_DRAG_THRESHOLD) {
							if (Camera.iFovLevel > FOV_LEVEL_MIN)
								Camera.iFovLevel--;
							g_iFovAccum = 0;
							bChanged = true;
						} else if (g_iFovAccum <= -FOV_DRAG_THRESHOLD) {
							if (Camera.iFovLevel < FOV_LEVEL_MAX)
								Camera.iFovLevel++;
							g_iFovAccum = 0;
							bChanged = true;
						}
						break;
				}

				if (bChanged) {
					UInt32 dwNow;
					dwNow = TimGetTicks();
					if (dwNow - g_dwLastDrawUpdate
					    >= (UInt32)g_iSurfaceDragThreshold) {
						RedrawCanvas(g_pBmpCanvas);
						DrawGraphUI(g_pBmpCanvas);
						WinDrawBitmap(g_pBmpCanvas->pBmp, 0, 0);
						g_dwLastDrawUpdate = dwNow;
					}
				}
			}
			handled = true;
			break;

		case penUpEvent:
			if (g_bDrawPenDown) {
				RedrawCanvas(g_pBmpCanvas);
				DrawGraphUI(g_pBmpCanvas);
				WinDrawBitmap(g_pBmpCanvas->pBmp, 0, 0);
			}
			g_bDrawPenDown = false;
			g_iDrawZoomAccum = 0;
			g_iFovAccum = 0;
			g_dwLastDrawUpdate = 0;
			handled = true;
			break;

	}

	return handled;
}