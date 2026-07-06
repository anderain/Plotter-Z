/*
 * PlotterZ.h
 *
 * header file for PlotterZ
 *
 * This wizard-generated code is based on code adapted from the
 * stationery files distributed as part of the Palm OS SDK 4.0.
 *
 * Copyright (c) 1999-2000 Palm, Inc. or its subsidiaries.
 * All rights reserved.
 */
 
#ifndef PLOTTERZ_H_
#define PLOTTERZ_H_

#include "BitmapBuffer.h"

/*********************************************************************
 * Internal Structures
 *********************************************************************/

typedef struct PlotterZPreferenceType {
    Boolean pref1;
    char pref2[256];
} PlotterZPreferenceType;

/*********************************************************************
 * Global variables
 *********************************************************************/

extern PlotterZPreferenceType g_prefs;

/*********************************************************************
 * Plotter-Z
 *********************************************************************/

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

#define ORTHOGRAPHIC        0
#define PERSPECTIVE         1

#define CURRENT_FONT_WIDTH  6
#define CURRENT_FONT_HEIGHT 8

#define FOV_DRAG_THRESHOLD  15
#define DRAW_ZOOM_THRESHOLD 8

#define CART_EXPR_LENGTH    150
#define PARM_EXPR_LENGTH    80

extern int                  g_iFuncType;
extern FzAstNode*           g_pAstCartZ;
extern EzMachine*           g_pVmCartZ;
extern FzAstNode*           g_pAstParm[];
extern EzMachine*           g_pVmParm[];
extern RenderNode*          g_pRenderNode;
extern RenderConfig         g_rzConfig;

typedef struct { NUMERIC x, y, z; } Vertex;
typedef struct { int i0, i1; } Edge;

#define X_GRID_MAX      25
#define Y_GRID_MAX      25
#define U_GRID_MAX      15
#define V_GRID_MAX      15
#define BUFFER_MAX(a,b) ((a) > (b) ? (a) : (b))
#define VERTEX_BUFFER_SIZE  BUFFER_MAX(X_GRID_MAX + Y_GRID_MAX + X_GRID_MAX * Y_GRID_MAX, U_GRID_MAX * V_GRID_MAX * 3)

#define CART_Z_BUF(x,y) (g_fCartZBuf[(x) + (y) * Camera.xGrid])
#define PARM_X_BUF(iu,iv) (g_fParmXBuf[(iu) + (iv) * Camera.uGrid])
#define PARM_Y_BUF(iu,iv) (g_fParmYBuf[(iu) + (iv) * Camera.uGrid])
#define PARM_Z_BUF(iu,iv) (g_fParmZBuf[(iu) + (iv) * Camera.uGrid])

extern NUMERIC *g_fCartXBuf;
extern NUMERIC *g_fCartYBuf;
extern NUMERIC *g_fCartZBuf;
extern NUMERIC *g_fParmXBuf;
extern NUMERIC *g_fParmYBuf;
extern NUMERIC *g_fParmZBuf;

/* Bitmap Canvas & intefaces */
extern BmpBuffer* g_pBmpBufFormula;
extern BmpBuffer* g_pBmpCanvas;
extern BmpBuffer* g_pBmpProgress;

void    RzSetPixel  (int x, int y);
void    RzPlotLine  (int x0, int y0, int x1, int y1);
void    RzPutChar   (int x, int y, UInt8 ch);

/* Common UI Interfaces */
void*   GetObjectPtr                    (UInt16 objectID);
Boolean GraphFormHandleEvent            (EventType * eventP);
Boolean MainFormHandleEvent             (EventType * eventP);
Boolean ImplicitFuncFormHandleEvent     (EventType * eventP);
void    RedrawRecalcProgress            (Int16 iPct);

/*********************************************************************
 * Internal Constants
 *********************************************************************/

#define appFileCreator      'KUKI'
#define appName             "PlotterZ"
#define appVersionNum       0x01
#define appPrefID           0x00
#define appPrefVersionNum   0x01

#endif /* PLOTTERZ_H_ */
