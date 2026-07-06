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

#define MAIN_FORM_IDLE		0
#define MAIN_FORM_ERROR		1
#define MAIN_FORM_READY		2

char    g_szCartExpr[CART_EXPR_LENGTH] = "sin(sqr(x^2+y^2))*cos(sqr(x^2+y^2))";
char    g_szImplicit[CART_EXPR_LENGTH] = "sin(x^2+y^2)=0.5";
char    g_szParmExpr[3][PARM_EXPR_LENGTH] = { "5*sin(u)*cos(v)", "5*sin(u)*sin(v)", "5/2*cos(u)" };
char    g_szErrMsgLine1[EZ_ERROR_CONTENT_LENGTH] = "";
char    g_szErrMsgLine2[EZ_ERROR_CONTENT_LENGTH] = "";

static const char* szFuncTypeLabel[] = { "CARTESIAN", "PARAMETRIC", "IMPLICIT" };

/* Interaction */
static Int16 	g_iFormulaX = 0;
static Int16 	g_iFormulaY = 0;
static Int16 	g_iMainFormState = MAIN_FORM_IDLE;
static Boolean	g_bParseSuccess = false;
static Boolean 	g_bDrawPenDown = false;
static Int16 	g_iDrawPrevX, g_iDrawPrevY;
static UInt32 	g_dwLastDrawUpdate = 0;
static Int16 	g_iFormulaDragThreshold = 6;

/*====================================================
 * Renderer-Z interface wrappers (draw on formula bmp)
 *====================================================*/
void RzSetPixel(int x, int y) {
    BmpBuffer_SetPixel(g_pBmpBufFormula, x, y, 1);
}

void RzPlotLine(int x0, int y0, int x1, int y1) {
    BmpBuffer_PlotLine(g_pBmpBufFormula, x0, y0, x1, y1, 1);
}

void RzPutChar(int x, int y, UInt8 ch) {
    BmpBuffer_PutChar(g_pBmpBufFormula, x, y, ch, 1);
}

/*====================================================
 * Parse expression (AST, compile, build RenderNode)
 *====================================================*/
static void HandleParseError(
    int bIsSyntaxError,
    int iCompileError,
    const char* szErrorBuf,
    int bIsParm,
    int iParamIndex
) {
    static const char* szParmLabel[] = { "x", "y", "z" };

    g_szErrMsgLine1[0] = 0;
    g_szErrMsgLine2[0] = 0;

    if (bIsSyntaxError) {
        if (bIsParm) {
            StrPrintF(g_szErrMsgLine1, "Failed to parse \"%s=\":", szParmLabel[iParamIndex]);
        } else {
            StrCopy(g_szErrMsgLine1, "Failed to parse:");
        }
        StrCopy(g_szErrMsgLine2, "Syntax error.");
    }
    else {
        switch (iCompileError) {
            case EZERR_VARIABLE_UNDEFINED:
                StrCopy(g_szErrMsgLine1, "Undefined variable:");
                StrPrintF(g_szErrMsgLine2, "\"%s\"", szErrorBuf);
                break;
            case EZERR_FUNCTION_UNDEFINED:
                StrCopy(g_szErrMsgLine1, "Undefined function:");
                StrPrintF(g_szErrMsgLine2, "\"%s\"", szErrorBuf);
                break;
            case EZERR_FUNCTION_PARAM_MISMATCH:
                StrCopy(g_szErrMsgLine1, "Function parameter");
                StrPrintF(g_szErrMsgLine2, "mismatch: \"%s\"", szErrorBuf);
                break;
        }
    }

	g_iMainFormState = MAIN_FORM_ERROR;
}

static int ParseAndRenderExpr(void) {
    int iW = g_pBmpBufFormula->iW, iH = g_pBmpBufFormula->iH - 16, i;
    char szErrorBuf[EZ_ERROR_CONTENT_LENGTH];
    int iCompileError;

	g_bParseSuccess = true;

    /* Destroy previous AST, RenderNode */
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

    if (g_iFuncType == FUNC_TYPE_CARTESIAN) {
        /* Parse */
        g_pAstCartZ = FzParser_ParseExpression(g_szCartExpr);
        if (g_pAstCartZ == NULL) {
            HandleParseError(1, EZERR_NONE, NULL, 0, 0);
            return 0;
        }

        /* Create VM singleton */
        if (g_pVmCartZ == NULL) {
            g_pVmCartZ = EzMachine_Create();
            if (g_pVmCartZ != NULL) {
                EzMachine_DeclareVariable(g_pVmCartZ, "x");
                EzMachine_DeclareVariable(g_pVmCartZ, "y");
                EzMachine_DeclareVariable(g_pVmCartZ, "pi");
                EzMachine_DeclareVariable(g_pVmCartZ, "t");
                EzMachine_AllocateVariables(g_pVmCartZ);
                EzMachine_SetVariableByIndex(g_pVmCartZ, 2, PZ_PI);
            }
        }

        /* Compile */
        if (g_pVmCartZ != NULL) {
            iCompileError = EzMachine_Compile(g_pVmCartZ, g_pAstCartZ, szErrorBuf);
            if (iCompileError != EZERR_NONE) {
                HandleParseError(0, iCompileError, szErrorBuf, 0, 0);
				return 0;
            }
        }

        /* Build render tree */
        g_pRenderNode = Render_Transform(g_pAstCartZ, "z=", NULL);
    }
    else if (g_iFuncType == FUNC_TYPE_PARAMETRIC) {
        const char *szPrefix[] = { "x=", "y=", "z=" };
        /* Parse */
        for (i = 0; i < 3; ++i) {
            g_pAstParm[i] = FzParser_ParseExpression(g_szParmExpr[i]);
            if (g_pAstParm[i] == NULL) {
                HandleParseError(1, EZERR_NONE, NULL, 1, i);
                return 0;
            }
        }

        /* Build render tree */
        g_pRenderNode = RenderNode_Create(RN_VERTICAL);
        for (i = 0; i < 3; ++i) {
            vlPushBack(g_pRenderNode->uData.sVertical.pList, Render_Transform(g_pAstParm[i], szPrefix[i], NULL));
        }

        /* Compile */
        for (i = 0; i < 3; ++i) {
            /* Create VM singleton */
            if (g_pVmParm[i] == NULL) {
                g_pVmParm[i] = EzMachine_Create();
                EzMachine_DeclareVariable(g_pVmParm[i], "u");
                EzMachine_DeclareVariable(g_pVmParm[i], "v");
                EzMachine_DeclareVariable(g_pVmParm[i], "pi");
                EzMachine_DeclareVariable(g_pVmParm[i], "t");
                EzMachine_AllocateVariables(g_pVmParm[i]);
                EzMachine_SetVariableByIndex(g_pVmParm[i], 2, PZ_PI);
            }
            /* Compile expression to VM */
            if (g_pVmParm[i] != NULL) {
                iCompileError = EzMachine_Compile(g_pVmParm[i], g_pAstParm[i], szErrorBuf);
                if (iCompileError != EZERR_NONE) {
                    HandleParseError(0, iCompileError, szErrorBuf, 1, i);
					return 0;
                }
            }
        }
    }
    else if (g_iFuncType == FUNC_TYPE_IMPLICIT) {
        /* Parse */
        g_pAstCartZ = FzParser_ParseExpression(g_szImplicit);
        if (g_pAstCartZ == NULL) {
            HandleParseError(1, EZERR_NONE, NULL, 0, 0);
            return 0;
        }

        /* Create VM singleton */
        if (g_pVmCartZ == NULL) {
            g_pVmCartZ = EzMachine_Create();
            if (g_pVmCartZ != NULL) {
                EzMachine_DeclareVariable(g_pVmCartZ, "x");
                EzMachine_DeclareVariable(g_pVmCartZ, "y");
                EzMachine_DeclareVariable(g_pVmCartZ, "pi");
                EzMachine_DeclareVariable(g_pVmCartZ, "t");
                EzMachine_AllocateVariables(g_pVmCartZ);
                EzMachine_SetVariableByIndex(g_pVmCartZ, 2, PZ_PI);
            }
        }

        /* Compile */
        if (g_pVmCartZ != NULL) {
            iCompileError = EzMachine_Compile(g_pVmCartZ, g_pAstCartZ, szErrorBuf);
            if (iCompileError != EZERR_NONE) {
                HandleParseError(0, iCompileError, szErrorBuf, 0, 0);
				return 0;
            }
        }

        /* Build render tree */
        g_pRenderNode = Render_Transform(g_pAstCartZ, NULL, NULL);
    }

    if (g_pRenderNode == NULL) return 0;

    RenderNode_CalculateSize(g_pRenderNode, &g_rzConfig);

    /* Center formula */
    g_iFormulaX = (iW - g_pRenderNode->sLayout.iWidth) / 2;
    if (g_iFormulaX < 0) g_iFormulaX = 0;
    g_iFormulaY = (iH - g_pRenderNode->sLayout.iAscent - g_pRenderNode->sLayout.iDescent) / 2 + g_pRenderNode->sLayout.iAscent;
    
	g_bParseSuccess = true;
	g_iMainFormState = MAIN_FORM_READY;
    return 1;
}

static void MainFormDrawIdle(void) {
	Int16 iW = g_pBmpBufFormula->iW;
	Int16 iH = g_pBmpBufFormula->iH;
	Int16 y, iLen;
	static const char* szLines[] = {
		"\x17 Plotter-Z \x18",
		"Graphing Tool",
		"Input and Parse to start"
	};
	const int iCount = sizeof(szLines) / sizeof(szLines[0]);
	int i;

	BmpBuffer_FillRect(g_pBmpBufFormula, 0, 0, iW, iH, 0);

	y = (iH - iCount * CURRENT_FONT_HEIGHT) / 2;
	for (i = 0; i < iCount; ++i) {
		iLen = (Int16)(StrLen(szLines[i]) * CURRENT_FONT_WIDTH);
		BmpBuffer_PutText(g_pBmpBufFormula,
			(iW - iLen) / 2, y, (UInt8*)szLines[i], 1);
		y += CURRENT_FONT_HEIGHT;
	}
}

static void MainFormDrawFormula(void) {
    Int16 x, y;
    Int16 iW, iH;

    iW = g_pBmpBufFormula->iW;
    iH = g_pBmpBufFormula->iH;

    /* Line 2: formula rendering */
    RenderNode_Draw(g_pRenderNode, &g_rzConfig, g_iFormulaX, g_iFormulaY);

    /* Line 1: Type label filled background */
    {
        const char* szLabel = szFuncTypeLabel[g_iFuncType];
        BmpBuffer_FillRect(g_pBmpBufFormula, 0, 0, iW, CURRENT_FONT_HEIGHT, 1);
        BmpBuffer_PutText(g_pBmpBufFormula, (iW - CURRENT_FONT_WIDTH * StrLen(szLabel)) / 2, 0, (UInt8*)szLabel, 0);
    }

    /* Line 3: Ready> on filled background */
    {
        const char* szReady = "Ready\x18";
        Int16 iLen = (Int16)(StrLen(szReady) * CURRENT_FONT_WIDTH);
        x = iW - iLen - 2;
        y = iH - CURRENT_FONT_HEIGHT;
        BmpBuffer_FillRect(g_pBmpBufFormula, 0, y,
            iW, CURRENT_FONT_HEIGHT, 1);
        BmpBuffer_PutText(g_pBmpBufFormula, x, y, (UInt8*)szReady, 0);
    }
}

static void MainFormDrawError(void) {
    int iW, iH, iTop;
    static const char* szTitle = "ERROR";

	iH = g_pBmpBufFormula->iH;
	iTop = iH / 2 - CURRENT_FONT_HEIGHT;

	/* Top Line */
    iW = StrLen(szTitle) * CURRENT_FONT_WIDTH;
	BmpBuffer_FillRect(g_pBmpBufFormula, 0, 0, g_pBmpBufFormula->iW, CURRENT_FONT_HEIGHT, 1);
    BmpBuffer_PutText(g_pBmpBufFormula, (g_pBmpBufFormula->iW - iW) / 2, 0, (const UInt8 *)szTitle, 0);
    
	/* Error Line 1 */
    iW = StrLen(g_szErrMsgLine1) * CURRENT_FONT_WIDTH;
    BmpBuffer_PutText(g_pBmpBufFormula, (g_pBmpBufFormula->iW - iW) / 2, iTop, (const UInt8 *)g_szErrMsgLine1, 1);

	/* Error Line 2 */
    iW = StrLen(g_szErrMsgLine2) * CURRENT_FONT_WIDTH;
    BmpBuffer_PutText(g_pBmpBufFormula, (g_pBmpBufFormula->iW - iW) / 2, iTop + 8, (const UInt8 *)g_szErrMsgLine2, 1);

	iW = g_pBmpBufFormula->iW;
    {
		Int16 x, y;
        const char* szReady = "\x16 Please re-edit expr";
        x = (iW - StrLen(szReady) * CURRENT_FONT_WIDTH)/2;
        y = iH - CURRENT_FONT_HEIGHT;
        BmpBuffer_FillRect(g_pBmpBufFormula, 0, y,
            iW, CURRENT_FONT_HEIGHT, 1);
        BmpBuffer_PutText(g_pBmpBufFormula, x, y, (UInt8*)szReady, 0);
    }
}

static void MainFormBitmapRedraw(void) {
	BmpBuffer_AllClear(g_pBmpBufFormula);

	switch (g_iMainFormState) {
		case MAIN_FORM_IDLE:
			MainFormDrawIdle();
			break;
		case MAIN_FORM_ERROR:
			MainFormDrawError();
			break;
		case MAIN_FORM_READY:
			MainFormDrawFormula();
			break;
	}
}

static void MainFormInit(FormType *frmP) {
	MainFormBitmapRedraw();
	/* Plot button starts disabled */
	if (!g_bParseSuccess) {
		ControlType *ctlDraw;
		ctlDraw = (ControlType*)FrmGetObjectPtr(frmP,
			FrmGetObjectIndex(frmP, MainDrawButton));
		if (ctlDraw != NULL) {
			CtlHideControl(ctlDraw);
		}
	}
}

static void MainFormStartParse(void) {
	ControlType *pCtlPlot;

	ParseAndRenderExpr();
	MainFormBitmapRedraw();

	/* Enable or disable Draw button */
	pCtlPlot = (ControlType*)GetObjectPtr(MainDrawButton);
	if (pCtlPlot != NULL) {
		if (g_bParseSuccess)
			CtlShowControl(pCtlPlot);
		else
			CtlHideControl(pCtlPlot);
	}

	/* Trigger redraw */
	FrmUpdateForm(MainForm, frmRedrawUpdateCode);
}

static void WinEditorSetText(FieldType* fieldP, const char* szText) {
    MemHandle newHandle;
    MemHandle oldHandle;
    Char* pText;
    UInt16 iTextLen;

	if (fieldP == NULL) return;

    iTextLen = StrLen(szText) + 1;

    newHandle = MemHandleNew(iTextLen);
    if (newHandle == NULL) {
        return; 
    }

    pText = (Char*)MemHandleLock(newHandle);
    StrCopy(pText, szText);
    
    MemHandleUnlock(newHandle);

    oldHandle = FldGetTextHandle(fieldP);

    FldSetTextHandle(fieldP, newHandle);

    if (oldHandle != NULL) {
        MemHandleFree(oldHandle);
    }
}

static void WinEditorSetFloatValue(FormType * frmP, UInt16 id, double fValue) {
	FieldType* fieldP = (FieldType*)FrmGetObjectPtr(frmP, FrmGetObjectIndex(frmP, id));
	char szBuf[50];
	Utils_Ftoa((double)fValue, szBuf, 4);
	WinEditorSetText(fieldP, szBuf);
}

static void WinEditorSetIntValue(FormType * frmP, UInt16 id, int iValue) {
	FieldType* fieldP = (FieldType*)FrmGetObjectPtr(frmP, FrmGetObjectIndex(frmP, id));
	char szBuf[50];
	StrIToA(szBuf, iValue);
	WinEditorSetText(fieldP, szBuf);
}

static char* WinEditorGetText(FieldType* fieldP, char* szBuf) {
	MemHandle handle;
	MemPtr text;
	handle = FldGetTextHandle(fieldP);
	text = MemHandleLock(handle);
	StrCopy(szBuf, (const char*)text);
	MemHandleUnlock(handle);
	return szBuf;
}

static PZ_FLOAT WinEditorGetFloatValue(FormType * frmP, UInt16 id) {
	FieldType* fieldP = (FieldType*)FrmGetObjectPtr(frmP, FrmGetObjectIndex(frmP, id));
	char szBuf[50];
	return Utils_Atof(WinEditorGetText(fieldP, szBuf));
}

static PZ_FLOAT WinEditorGetIntValue(FormType * frmP, UInt16 id, int iMin, int iMax) {
	FieldType* fieldP = (FieldType*)FrmGetObjectPtr(frmP, FrmGetObjectIndex(frmP, id));
	char szBuf[50];
	int iVal = Utils_Atoi(WinEditorGetText(fieldP, szBuf));
	if (iVal < iMin) return iMin;
	if (iVal > iMax) return iMax;
	return iVal;
}

static Boolean MainFormDoCommand(UInt16 command) {
	Boolean handled = false;

	switch (command) {
		case OptionsAboutPlotterZ: {
			FormType * frmP;

			MenuEraseStatus(0);

			frmP = FrmInitForm (AboutForm);
			FrmDoDialog (frmP);
			FrmDeleteForm (frmP);

			handled = true;
			break;
		}
		case OptionsWinEditor: {
			FormType * frmP;
			UInt16 controlID;

			MenuEraseStatus(0);

			frmP = FrmInitForm(WinEditorForm);

			/* Populate fields from Camera */
			{
				WinEditorSetFloatValue(frmP, WinEditorFieldXmin, (double)Camera.xMin);
				WinEditorSetFloatValue(frmP, WinEditorFieldXmax, (double)Camera.xMax);
				WinEditorSetIntValue(frmP, WinEditorFieldXgrid, Camera.xGrid);
				WinEditorSetFloatValue(frmP, WinEditorFieldYmin, (double)Camera.yMin);
				WinEditorSetFloatValue(frmP, WinEditorFieldYmax, (double)Camera.yMax);
				WinEditorSetIntValue(frmP, WinEditorFieldYgrid, Camera.yGrid);
				WinEditorSetFloatValue(frmP, WinEditorFieldZmin, (double)Camera.zMin);
				WinEditorSetFloatValue(frmP, WinEditorFieldZmax, (double)Camera.zMax);
				WinEditorSetFloatValue(frmP, WinEditorFieldUmin, (double)Camera.uMin);
				WinEditorSetFloatValue(frmP, WinEditorFieldUmax, (double)Camera.uMax);
				WinEditorSetIntValue(frmP, WinEditorFieldUgrid, Camera.uGrid);
				WinEditorSetFloatValue(frmP, WinEditorFieldVmin, (double)Camera.vMin);
				WinEditorSetFloatValue(frmP, WinEditorFieldVmax, (double)Camera.vMax);
				WinEditorSetIntValue(frmP, WinEditorFieldVgrid, Camera.vGrid);
			}

			controlID = FrmDoDialog(frmP);

			if (controlID == WinEditorOKButton) {
				Camera.xMin = WinEditorGetFloatValue(frmP, WinEditorFieldXmin);
				Camera.xMax = WinEditorGetFloatValue(frmP, WinEditorFieldXmax);
				Camera.xGrid = WinEditorGetIntValue(frmP, WinEditorFieldXgrid, 5, X_GRID_MAX);
				Camera.yMin = WinEditorGetFloatValue(frmP, WinEditorFieldYmin);
				Camera.yMax = WinEditorGetFloatValue(frmP, WinEditorFieldYmax);
				Camera.yGrid = WinEditorGetIntValue(frmP, WinEditorFieldYgrid, 5, Y_GRID_MAX);
				Camera.zMin = WinEditorGetFloatValue(frmP, WinEditorFieldZmin);
				Camera.zMax = WinEditorGetFloatValue(frmP, WinEditorFieldZmax);
				Camera.uMin = WinEditorGetFloatValue(frmP, WinEditorFieldUmin);
				Camera.uMax = WinEditorGetFloatValue(frmP, WinEditorFieldUmax);
				Camera.uGrid = WinEditorGetIntValue(frmP, WinEditorFieldUgrid, 5, U_GRID_MAX);
				Camera.vMin = WinEditorGetFloatValue(frmP, WinEditorFieldVmin);
				Camera.vMax = WinEditorGetFloatValue(frmP, WinEditorFieldVmax);
				Camera.vGrid = WinEditorGetIntValue(frmP, WinEditorFieldVgrid, 5, V_GRID_MAX);
			}

			FrmDeleteForm(frmP);

			handled = true;
			break;
		}

		case OptionsSamples: {
			FormType * frmP;
			UInt16 controlID;
			ListType * lstP;
			Int16 iSel;
			const int iCount = sizeof(PlotterZSamples) / sizeof(PlotterZSamples[0]);
			Char** ppItems;
			Int16 i;

			MenuEraseStatus(0);

			frmP = FrmInitForm(SamplesForm);
			lstP = (ListType*)FrmGetObjectPtr(frmP,
				FrmGetObjectIndex(frmP, SamplesListID));

			/* Allocate string pointer array */
			ppItems = (Char**)MemPtrNew(iCount * sizeof(Char*));
			for (i = 0; i < iCount; ++i)
				ppItems[i] = (char *)PlotterZSamples[i].szName;

			LstSetListChoices(lstP, ppItems, (UInt16)iCount);
			/* LstDrawList(lstP); */

			controlID = FrmDoDialog(frmP);

			if (controlID == SamplesOKButton) {
				iSel = (Int16)LstGetSelection(lstP);
				if (iSel >= 0 && iSel < iCount) {
					const PzSample* p = &PlotterZSamples[iSel];
					Camera.xMin = p->xMin;
					Camera.xMax = p->xMax;
					Camera.yMin = p->yMin;
					Camera.yMax = p->yMax;
					Camera.zMin = p->zMin;
					Camera.zMax = p->zMax;
					Camera.uMin = p->uMin;
					Camera.uMax = p->uMax;
					Camera.vMin = p->vMin;
					Camera.vMax = p->vMax;
					Camera.xGrid = 15;
					Camera.yGrid = 15;
					Camera.uGrid = 15;
					Camera.vGrid = 15;
					g_iFuncType = p->iFuncType;
					switch (p->iFuncType) {
						case FUNC_TYPE_IMPLICIT:
						    Utils_StringCopy(g_szImplicit, sizeof(g_szImplicit), p->szExpr[0]);
							break;
						case FUNC_TYPE_CARTESIAN:
							Utils_StringCopy(g_szCartExpr, sizeof(g_szCartExpr), p->szExpr[0]);
							break;
						case FUNC_TYPE_PARAMETRIC:
							for (i = 0; i < 3; ++i) {
								Utils_StringCopy(g_szParmExpr[i], PARM_EXPR_LENGTH, p->szExpr[i]);
							}
							break;
					}
				}
				MainFormStartParse();
			}
		
			FrmDeleteForm(frmP);
			MemPtrFree(ppItems);

			/* Force MainForm redraw */
			{
				FormType * frmMain = FrmGetFormPtr(MainForm);
				if (frmMain != NULL) {
					FrmEraseForm(frmMain);
					FrmDrawForm(frmMain);
				}
				FrmUpdateForm(MainForm, frmRedrawUpdateCode);
			}

			handled = true;
			break;
		}
	}

	return handled;
}

Boolean MainFormHandleEvent(EventType * eventP) {
	Boolean handled = false;
	FormType * frmP;

	switch (eventP->eType) {
		case menuEvent:
			return MainFormDoCommand(eventP->data.menu.itemID);

		case frmOpenEvent:
			frmP = FrmGetActiveForm();
			MainFormInit(frmP);
			FrmDrawForm(frmP);
			FrmUpdateForm(MainForm, frmRedrawUpdateCode);
			handled = true;
			break;

		case frmUpdateEvent:
			WinDrawBitmap(g_pBmpBufFormula->pBmp, 0, 15);
			handled = true;
			break;

		case penDownEvent:
			/* Only start drag if parsed OK and on canvas area */
			if (g_iMainFormState == MAIN_FORM_READY && eventP->screenY > 16 && eventP->screenY < 116) {
				g_bDrawPenDown = true;
				g_iDrawPrevX = eventP->screenX;
				g_iDrawPrevY = eventP->screenY;
				g_dwLastDrawUpdate = 0;
				handled = true;
			}
			break;

		case penMoveEvent:
			if (g_bDrawPenDown) {
				Int16 iDeltaX, iDeltaY;
				Int16 iCurX, iCurY;

				iCurX = eventP->screenX;
				iCurY = eventP->screenY;
				iDeltaX = iCurX - g_iDrawPrevX;
				iDeltaY = iCurY - g_iDrawPrevY;
				g_iDrawPrevX = iCurX;
				g_iDrawPrevY = iCurY;

				if (iDeltaX != 0 || iDeltaY != 0) {
					UInt32 dwNow;
					g_iFormulaX = (Int16)(g_iFormulaX + iDeltaX);
					g_iFormulaY = (Int16)(g_iFormulaY + iDeltaY);

					dwNow = TimGetTicks();
					if (dwNow - g_dwLastDrawUpdate
					    >= (UInt32)g_iFormulaDragThreshold) {
						MainFormBitmapRedraw();
						WinDrawBitmap(g_pBmpBufFormula->pBmp, 0, 15);
						g_dwLastDrawUpdate = dwNow;
					}
				}
				handled = true;
			}
			break;

		case penUpEvent:
			if (g_bDrawPenDown) {
				MainFormBitmapRedraw();
				WinDrawBitmap(g_pBmpBufFormula->pBmp, 0, 15);
				handled = true;
			}
			g_bDrawPenDown = false;
			g_dwLastDrawUpdate = 0;
			break;
			handled = true;
			break;

		case ctlSelectEvent: {
			if (eventP->data.ctlSelect.controlID == MainCartesianButton) {
				FormType * frmP;
				FieldType * field;
				UInt16 controlID;

				frmP = FrmInitForm(CartesianForm);

				/* Populate field */
				field = (FieldType*)FrmGetObjectPtr(frmP,
					FrmGetObjectIndex(frmP, CartesianExprField));
				if (field != NULL)
					FldInsert(field, g_szCartExpr, StrLen(g_szCartExpr));

				controlID = FrmDoDialog(frmP);

				if (controlID == CartesianOKButton) {
					MemHandle handle;
					MemPtr text;
					handle = FldGetTextHandle(field);
					if (handle) {
						text = MemHandleLock(handle);
						if (text) {
							UInt32 len = StrLen((const char*)text);
							UInt32 count = (len > (sizeof(g_szCartExpr) - 1))
							             ? (sizeof(g_szCartExpr) - 1) : len;
							MemMove(g_szCartExpr, text, count);
							g_szCartExpr[count] = '\0';
							
						}
						MemHandleUnlock(handle);
						g_iFuncType = FUNC_TYPE_CARTESIAN;
						MainFormStartParse();
					}
				}

				FrmDeleteForm(frmP);
				handled = true;
				break;
			}
			else if (eventP->data.ctlSelect.controlID == MainParametricButton) {
				FormType * frmP;
				FieldType * fields[3];
				UInt16 controlID;
				int i;
				UInt16 fieldIds[3] = { ParmExprField1, ParmExprField2, ParmExprField3 };

				frmP = FrmInitForm(ParametricForm);

				/* Populate fields */
				for (i = 0; i < 3; ++i) {
					fields[i] = (FieldType*)FrmGetObjectPtr(frmP,
						FrmGetObjectIndex(frmP, fieldIds[i]));
					if (fields[i] != NULL)
						FldInsert(fields[i], g_szParmExpr[i], StrLen(g_szParmExpr[i]));
				}

				controlID = FrmDoDialog(frmP);

				if (controlID == ParmOKButton) {
					for (i = 0; i < 3; ++i) {
						if (fields[i] != NULL) {
							MemHandle handle;
							MemPtr text;
							handle = FldGetTextHandle(fields[i]);
							if (handle) {
								text = MemHandleLock(handle);
								if (text) {
									UInt32 len = StrLen((const char*)text);
									UInt32 count = (len > (sizeof(g_szParmExpr[i]) - 1))
									             ? (sizeof(g_szParmExpr[i]) - 1) : len;
									MemMove(g_szParmExpr[i], text, count);
									g_szParmExpr[i][count] = '\0';
								}
								MemHandleUnlock(handle);
								g_iFuncType = FUNC_TYPE_PARAMETRIC;
								MainFormStartParse();
							}
						}
					}
				}
				FrmDeleteForm(frmP);
				handled = true;
				break;
			}
else if (eventP->data.ctlSelect.controlID == MainImplicitButton) {
				FormType * frmP;
				FieldType * field;
				UInt16 controlID;

				frmP = FrmInitForm(ImplicitInputForm);

				/* Populate field */
				field = (FieldType*)FrmGetObjectPtr(frmP,
					FrmGetObjectIndex(frmP, ImplicitExprField));
				if (field != NULL)
					FldInsert(field, g_szImplicit, StrLen(g_szImplicit));

				controlID = FrmDoDialog(frmP);

				if (controlID == ImplicitOKButton) {
					MemHandle handle;
					MemPtr text;
					handle = FldGetTextHandle(field);
					if (handle) {
						text = MemHandleLock(handle);
						if (text) {
							UInt32 len = StrLen((const char*)text);
							UInt32 count = (len > (sizeof(g_szImplicit) - 1))
							             ? (sizeof(g_szImplicit) - 1) : len;
							MemMove(g_szImplicit, text, count);
							g_szImplicit[count] = '\0';
							
						}
						MemHandleUnlock(handle);
						g_iFuncType = FUNC_TYPE_IMPLICIT;
						MainFormStartParse();
					}
				}

				FrmDeleteForm(frmP);
				handled = true;
				break;
			}
			else if (eventP->data.ctlSelect.controlID == MainDrawButton) {
				if (g_iFuncType == FUNC_TYPE_IMPLICIT) {
                    FrmGotoForm(ImplicitFuncForm);
                }
                else {
                    FrmGotoForm(GraphForm);
                }
				handled = true;
				break;
			}

			break;
		}
	}

	return handled;
}