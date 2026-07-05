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

static EzIaMachine* s_pIaVm = NULL;

static void RenderImplicitFunction() {

}

Boolean ImplicitFuncFormHandleEvent(EventType * eventP) {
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

            RenderImplicitFunction();

			WinDrawBitmap(g_pBmpCanvas->pBmp, 0, 0);
			handled = true;
			break;
		}
	}

	return handled;
}