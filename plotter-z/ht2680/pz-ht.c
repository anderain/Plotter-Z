#include <stdio.h>
#include <conio.h>
#include <math.h>
#include "htlcd.h"
#include "../../formula-z/fz.h"
#include "../../evaluator-z/ez.h"
#include "../../renderer-z/rz.h"
#include "../utils/hybird_6x8.h"
#include "../utils/samples.h"

#define ORTHOGRAPHIC    0
#define PERSPECTIVE     1

#define SCR_WIDTH   128
#define SCR_HEIGHT  128

#define EXPR_MAX    200

#define USE_FIXED_POINT

#ifdef USE_FIXED_POINT
#   define NUMERIC          PZ_FIXED
#   define NUM_VAL(v)       (PZ_FLOAT_TO_FIXED(v))
#   define TO_FLOAT(v)      (PZ_FIXED_TO_FLOAT(v))
#   define OrthoProject     PzCamera_OrthoProjectFixed
#   define PerspProject     PzCamera_PerspProjectFixed
#else
#   define NUMERIC          PZ_FLOAT
#   define NUM_VAL(v)       (v)
#   define TO_FLOAT(v)      (v)
#   define OrthoProject     PzCamera_OrthoProjectFloat
#   define PerspProject     PzCamera_PerspProjectFloat
#endif

typedef struct { NUMERIC x, y, z; } Vertex;
typedef struct { int i0, i1; } Edge;

#define X_GRID_MAX      20
#define Y_GRID_MAX      20
#define U_GRID_MAX      10
#define V_GRID_MAX      10
#define BUFFER_MAX(a,b) ((a) > (b) ? (a) : (b))
#define VERTEX_BUFFER_SIZE  BUFFER_MAX(X_GRID_MAX + Y_GRID_MAX + X_GRID_MAX * Y_GRID_MAX, U_GRID_MAX * V_GRID_MAX * 3)

NUMERIC g_fVertexBuf[VERTEX_BUFFER_SIZE];

/* Cartesian */
NUMERIC *g_fCartXBuf = g_fVertexBuf;
NUMERIC *g_fCartYBuf = g_fVertexBuf + X_GRID_MAX;
NUMERIC *g_fCartZBuf = g_fVertexBuf + X_GRID_MAX + Y_GRID_MAX;

#define CART_Z_BUF(x,y) (g_fCartZBuf[(x) + (y) * Camera.xGrid])

/* Parametric */
NUMERIC *g_fParmXBuf = g_fVertexBuf;
NUMERIC *g_fParmYBuf = g_fVertexBuf + U_GRID_MAX * V_GRID_MAX;
NUMERIC *g_fParmZBuf = g_fVertexBuf + U_GRID_MAX * V_GRID_MAX * 2;

#define PARM_X_BUF(iu,iv) (g_fParmXBuf[(iu) + (iv) * Camera.uGrid])
#define PARM_Y_BUF(iu,iv) (g_fParmYBuf[(iu) + (iv) * Camera.uGrid])
#define PARM_Z_BUF(iu,iv) (g_fParmZBuf[(iu) + (iv) * Camera.uGrid])

char            g_szExprCart[EXPR_MAX];
RenderConfig    g_RzConfig;
FzAstNode*      g_pAstCartZ     = NULL;
RenderNode*     g_pRenderNode   = NULL;
EzMachine*      g_pVmCartZ      = NULL;
int             g_iProjection = PERSPECTIVE;

/*====================================================
 * Graphics utils
 *====================================================*/
void HideCursor(void) {
    _asm {
        mov   ah, 01h
        mov   cx, 2000h
        int   10h
    }
}

void ShowCursor(void) {
    _asm {
        mov   ax, 0100h
        mov   cx, 0607h
        int   10h
    }
}

static const char ClearScreenCommands[] = {
    'C', 0, 'M', 't', 0, 0, 'S', 't', SCR_WIDTH - 1, SCR_HEIGHT - 1, '$'
};

#define ClearVram(color) Draw(ClearScreenCommands)

static void DrawGraph8x8(unsigned char startX, unsigned char startY, unsigned char* pGraph, int bRev) {
    unsigned char px8, dot;
    unsigned char destX, destY = startY;
    int x, y;
    bRev = !!bRev;
    for (y = 0; y < 8; ++y, ++destY) {
        px8 = pGraph[y];
        if (destY >= SCR_HEIGHT) break;
        destX = startX;
        for (x = 0; x < 8; ++x, ++destX) {
            if (destX >= SCR_WIDTH) break;
            dot = (((px8 >> (7 - x)) & 1) ^ bRev) ? _col_BLK : _col_WHR;
            _asm {
                mov   dh, destY
                mov   dl, destX
                mov   bl, dot
                mov   ax, 1412h
                int   10h
            }
        }
    }
}

static void SetPixel(int x0, int y0) {
    DotWrite(x0, y0, _col_BLK);
}

static void PlotLine(int x0, int y0, int x1, int y1) {

#define ABS(v) ((v) < 0 ? -(v) : (v))

    int dx = ABS(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -ABS(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy, e2;
    unsigned char px, py;

    for (;;) {
        if (x0 >= 0 && x0 < SCR_WIDTH && y0 >= 0 && y0 <= SCR_HEIGHT) {
            px = x0, py = y0;
            _asm {
                mov   dh, py
                mov   dl, px
                mov   bl, 1
                mov   ax, 1412h
                int   10h
            }
        }
        if (x0 == x1 && y0 == y1) break;
        e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }

#undef ABS
}

void PutChar(int x, int y, unsigned char ch) {
    if (x < 0 || y < 0 || x >= SCR_WIDTH || y >= SCR_HEIGHT) return;
    DrawGraph8x8(x, y, FONT_HYBIRD_6x8 + 8 * ch, 0);
}

void PutText(int x, int y, int bRev, const unsigned char* pText) {
    for (; *pText; ++pText, x += 6) {
        DrawGraph8x8(x, y, FONT_HYBIRD_6x8 + 8 * (*pText), bRev);
    }
}

/*====================================================
 * Recalc
 *====================================================*/

static void RecalcRedrawFullscreen(int iPct) {
    char szProgress[30];

    sprintf(szProgress, "    Redraw... %3d%%   ", iPct);

    ClearVram();
    PutText(0, 60, 1, szProgress);
    RefreshLCD();
}

static void RecalcCartesian(void (*pfnRedraw)(int iPct)) {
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
        if (pfnRedraw) pfnRedraw((iX + 1) * 100 / Camera.xGrid);
    }

    /* Normalize x and y grid coordinates into [-1, 1] */
    for (iX = 0; iX < Camera.xGrid; ++iX) {
        g_fCartXBuf[iX] = NUM_VAL(2.0f * (fX[iX] - (Camera.xMax + Camera.xMin) / 2.0f) / (Camera.xMax - Camera.xMin));
    }
    for (iY = 0; iY < Camera.yGrid; ++iY) {
        g_fCartYBuf[iY] = NUM_VAL(2.0f * (fY[iY] - (Camera.yMax + Camera.yMin) / 2.0f) / (Camera.yMax - Camera.yMin));
    }
}

/*====================================================
 * Redraw function screen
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
        PlotLine(x0, y0, x1, y1);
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
        PlotLine(x0, y0, x1, y1);
    }
}

BOOL g_bDrawBox = TRUE;
BOOL g_bDrawAxes = FALSE;
BOOL g_bFooter = TRUE;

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
                PlotLine(x0, y0, x1, y1);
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
                PlotLine(x0, y0, x1, y1);
            }
            x0 = x1, y0 = y1, z0 = z1;
        }
    }
}


void RedrawFuncScreen(void) {
    void (*xyz2xy)(NUMERIC, NUMERIC, NUMERIC, int*, int *) = NULL;

    PutText(0, 0, 1, "BUSY");
    RefreshLCD();

    switch (g_iProjection) {
        case PERSPECTIVE:
            xyz2xy = PerspProject;
            break;
        case ORTHOGRAPHIC:
        default:
            xyz2xy = OrthoProject;
            break;
    }

    ClearVram();
    RefreshCameraTrigBuf();
    /* Box */
    if (g_bDrawBox) {
        DrawBoxEdges(xyz2xy);
    }
    /* Aexs */
    if (g_bDrawAxes) {
        DrawAxes(xyz2xy);
    }
    /* Surface */
    DrawCartSurfaceWireframe(xyz2xy);

    /* Footer */
    if (g_bFooter) {
        static char szFooter[30];
        sprintf(
            szFooter,
            "%3d,%3d    %s,%3s%%",
            Camera.iAlphaDeg,
            Camera.iBetaDeg,
            g_iProjection ? "ORTHO" : "PERSP",
            szZoomLevels[Camera.iZoomLevel]
        );
        PutText(0, 120, 1, szFooter);
    }

    RefreshLCD();
}

int CleanUpResources() {
    if (g_pRenderNode != NULL) RenderNode_Destroy(g_pRenderNode);
    g_pRenderNode = NULL;

    if (g_pVmCartZ != NULL) EzMachine_Destroy(g_pVmCartZ);
    g_pVmCartZ = NULL;
    
    if (g_pAstCartZ != NULL) FzAstNode_Destroy(g_pAstCartZ);
    g_pAstCartZ = NULL;
}

/*====================================================
 * Main program
 *====================================================*/

int ExitWithError(const char* szErrMsg) {
    ShowCursor();
    ClrLCDScr();
    CleanUpResources();
    PutText(0, 0, 0, g_szExprCart);
    PutText(0, 8, 0, "Error:");
    PutText(0, 16, 1, szErrMsg);
    PutText(0, 24, 0, "Press any key...");
    RefreshLCD();
    getch();
    return -1;
}

int SelectSampleStage() {
    int i;
    int ch;
    int iPage = 0;
    int iNum = 8;
    int iStart;
    int iTotal = sizeof(PlotterZSamples) / sizeof(PlotterZSamples[0]);
    char szLabel[] = "[0]";
    while (1) {
        ClearVram();
        PutText(0, 0, 1, "    Select Sample    ");
        for (i = 0; i < iNum && iPage * iNum + i < iTotal; ++i) {
            szLabel[1] = '0' + i + 1;
            PutText(0, 8 * (i + 2), 0, szLabel);
            PutText(18, 8 * (i + 2), 0, PlotterZSamples[i + iPage * iNum].szName);
        }
        PutText(0, 120, 1, "    [9] Next Page    ");
        RefreshLCD();
        ch = getch();
        i = ch - '1';
        if (i == 9) {
            iPage += 1;
            if (iNum && iPage * iNum >= iTotal) {
                iPage = 0;
            }
        }
        else if (i >= 0 && i <= 8 && iPage * iNum + i < iTotal) {
            const PzSample* p = PlotterZSamples + iPage * iNum + i;
            if (p->iFuncType == FUNC_TYPE_PARAMETRIC) {
                continue;
            }
            Camera.xMin = p->xMin;
            Camera.xMax = p->xMax;
            Camera.yMin = p->yMin;
            Camera.yMax = p->yMax;
            Camera.zMin = p->zMin;
            Camera.zMax = p->zMax;
            Camera.xGrid = 20;
            Camera.yGrid = 20;
            Camera.uMin = p->uMin;
            Camera.uMax = p->uMax;
            Camera.vMin = p->vMin;
            Camera.vMax = p->vMax;
            Camera.uGrid = 10;
            Camera.vGrid = 10;
            strcpy(g_szExprCart, PlotterZSamples[i].szExpr[0]);
            return 0;
        }
    }
    return 1;
}

int InputStage() {
    int ch;

    PutText(0, 0, 1, "      PlotterZ       ");
    PutText(0, 16, 0, "[1] Default");
    PutText(0, 24, 0, "[2] Input");
    PutText(0, 32, 0, "[3] Samples");
    RefreshLCD();
    ch = getch();

    if (ch == '1') {
        strcpy(g_szExprCart, "(sin(x)+cos(y))/2");
    }
    else if (ch == '2') {
        ShowCursor();
        ClrLCDScr();
        printf("Input>\n");
        gets(g_szExprCart);
        HideCursor();
    }
    else {
        SelectSampleStage();
    }
}


int PrefStage() {

}

int FormulaStage() {
    int iStartX = (SCR_WIDTH - g_pRenderNode->sLayout.iWidth) / 2;
    int iStartY = (SCR_HEIGHT - g_pRenderNode->sLayout.iAscent - g_pRenderNode->sLayout.iDescent) / 2;
    int ch;

    if (iStartX < 0) iStartX = 0;

    while (1) {
        ClearVram();
        PutText(0, 0, 1, "       Formula       ");
        RenderNode_Draw(g_pRenderNode, &g_RzConfig, iStartX, iStartY);
        PutText(0, 112, 1, "[2][4][6][8] Pan Move");
        PutText(0, 120, 1, "[1] Plot     [9] Exit");
        RefreshLCD();
        ch = getch();
        switch (ch) {
            case '1': return 1;
            case '9': return 0;
            case '4': iStartX -= 5; break;
            case '6': iStartX += 5; break;
            case '2': iStartY -= 5; break;
            case '8': iStartY += 5; break;
        }
    }
    return 1;
}

int ViewStage() {
    int ch;
    BOOL bLoop = TRUE;

    RecalcCartesian(RecalcRedrawFullscreen);

    while (bLoop) {
        RedrawFuncScreen();
        ch = getch();
        switch (ch) {
            case 'q':
            case '9': bLoop = 0; break;
            case '2': Camera.iAlphaDeg -= 10; break;
            case '8': Camera.iAlphaDeg += 10; break;
            case '4': Camera.iBetaDeg -= 10; break;
            case '6': Camera.iBetaDeg -= 10; break;
            case '1':
                if (Camera.iZoomLevel < iNumZoomLevel - 1)
                    Camera.iZoomLevel++;
                break;
            case '3':
                if (Camera.iZoomLevel > 0)
                    Camera.iZoomLevel--;
                break;
            case '.':
                g_iProjection = !g_iProjection;
                break;
            case '0':
                g_bDrawBox = !g_bDrawBox;
                break;
            case '5':
                g_bFooter = !g_bFooter;
                break;
        }
        if (Camera.iAlphaDeg >= 360) Camera.iAlphaDeg = Camera.iAlphaDeg % 360;
        if (Camera.iBetaDeg >= 360) Camera.iBetaDeg = Camera.iBetaDeg % 360;
        if (Camera.iAlphaDeg < 0) Camera.iAlphaDeg = Camera.iAlphaDeg + 360;
        if (Camera.iBetaDeg < 0) Camera.iBetaDeg = Camera.iBetaDeg + 360;
    }
}

int main() {
    EzError iCompileError = EZERR_NONE;
    char szErrorRet[EXPR_MAX / 2];
    char szErrorBuf[EXPR_MAX];

    PzCamera_Initialize();
    Camera.iViewportS = SCR_HEIGHT / 2;
    Camera.iViewportX = SCR_WIDTH / 2;
    Camera.iViewportY = SCR_HEIGHT / 2;
    Camera.xGrid = 20;
    Camera.yGrid = 20;

    ClrLCDScr();
    HideCursor();

    InputStage();

    g_pAstCartZ = FzParser_ParseExpression(g_szExprCart);
    if (!g_pAstCartZ) {
        return ExitWithError("Syntax Error");
    }

    RenderConfig_GetDefaultStyle(&g_RzConfig);
    RenderConfig_CalculateBigSymbolPoints(&g_RzConfig);
    g_RzConfig.sInterfaces.setPixel = SetPixel;
    g_RzConfig.sInterfaces.plotLine = PlotLine;
    g_RzConfig.sInterfaces.putChar = PutChar;
    g_pRenderNode = Render_Transform(g_pAstCartZ, "z=", NULL);
    RenderNode_CalculateSize(g_pRenderNode, &g_RzConfig);

    /* Compile expression to VM */
    g_pVmCartZ = EzMachine_Create();
    EzMachine_DeclareVariable(g_pVmCartZ, "x");
    EzMachine_DeclareVariable(g_pVmCartZ, "y");
    EzMachine_DeclareVariable(g_pVmCartZ, "pi");
    EzMachine_AllocateVariables(g_pVmCartZ);
    EzMachine_SetVariableByIndex(g_pVmCartZ, 2, PZ_PI);

    iCompileError = EzMachine_Compile(g_pVmCartZ, g_pAstCartZ, szErrorRet);
    if (iCompileError != EZERR_NONE) {
        switch (iCompileError) {
            case EZERR_VARIABLE_UNDEFINED:
                sprintf(szErrorBuf, "Undefined var \"%s\"", szErrorRet);
                break;
            case EZERR_FUNCTION_UNDEFINED:
                sprintf(szErrorBuf, "Undefined func: \"%s\"", szErrorRet);
                break;
            case EZERR_FUNCTION_PARAM_MISMATCH:
                sprintf(szErrorBuf, "Func param mismatch: \"%s\"", szErrorRet);
                break;
        }
        ExitWithError(szErrorBuf);
    }

    if (FormulaStage()) {
        ViewStage();
    }

    CleanUpResources();

    ShowCursor();
    return 0;
}
