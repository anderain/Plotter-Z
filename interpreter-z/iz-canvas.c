#include <stdlib.h>
#include <string.h>
#include "iz.h"

struct IzCanvas {
    int            iWidth;
    int            iHeight;
    int            iStride;
    unsigned char* pPixels;
};

IzCanvas* IzCanvas_Create(int iWidth, int iHeight) {
    IzCanvas* pCanvas;
    long lBytes;
    if (iWidth <= 0 || iHeight <= 0) return NULL;
    pCanvas = (IzCanvas*)calloc(1, sizeof(IzCanvas));
    if (pCanvas == NULL) return NULL;
    pCanvas->iWidth = iWidth;
    pCanvas->iHeight = iHeight;
    pCanvas->iStride = (iWidth + 7) / 8;
    lBytes = (long)pCanvas->iStride * (long)iHeight;
    if (lBytes <= 0) {
        free(pCanvas);
        return NULL;
    }
    pCanvas->pPixels = (unsigned char*)calloc((size_t)lBytes, 1);
    if (pCanvas->pPixels == NULL) {
        free(pCanvas);
        return NULL;
    }
    return pCanvas;
}

void IzCanvas_Destroy(IzCanvas* pCanvas) {
    if (pCanvas == NULL) return;
    if (pCanvas->pPixels) free(pCanvas->pPixels);
    free(pCanvas);
}

int IzCanvas_GetWidth(const IzCanvas* pCanvas) {
    return pCanvas ? pCanvas->iWidth : 0;
}

int IzCanvas_GetHeight(const IzCanvas* pCanvas) {
    return pCanvas ? pCanvas->iHeight : 0;
}

void IzCanvas_Clear(IzCanvas* pCanvas) {
    if (pCanvas == NULL || pCanvas->pPixels == NULL) return;
    memset(pCanvas->pPixels, 0,
           (size_t)pCanvas->iStride * (size_t)pCanvas->iHeight);
}

void IzCanvas_SetPixel(IzCanvas* pCanvas, int iX, int iY, int iColor) {
    unsigned char* pByte;
    unsigned char mask;
    if (pCanvas == NULL) return;
    if (iX < 0 || iX >= pCanvas->iWidth || iY < 0 || iY >= pCanvas->iHeight) {
        return;
    }
    pByte = pCanvas->pPixels + (long)iY * pCanvas->iStride + (iX >> 3);
    mask = (unsigned char)(1U << (iX & 7));
    if (iColor != 0) {
        *pByte = (unsigned char)(*pByte | mask);
    } else {
        *pByte = (unsigned char)(*pByte & (unsigned char)(~mask));
    }
}

int IzCanvas_GetPixel(const IzCanvas* pCanvas, int iX, int iY) {
    const unsigned char* pByte;
    if (pCanvas == NULL) return 0;
    if (iX < 0 || iX >= pCanvas->iWidth || iY < 0 || iY >= pCanvas->iHeight) {
        return 0;
    }
    pByte = pCanvas->pPixels + (long)iY * pCanvas->iStride + (iX >> 3);
    return ((*pByte) & (unsigned char)(1U << (iX & 7))) != 0;
}

static int outCode(double x, double y, double xmin, double ymin,
                   double xmax, double ymax) {
    int code = 0;
    if (x < xmin) code |= 1;
    else if (x > xmax) code |= 2;
    if (y < ymin) code |= 4;
    else if (y > ymax) code |= 8;
    return code;
}

static int clipLine(double* px0, double* py0, double* px1, double* py1,
                    double xmin, double ymin, double xmax, double ymax) {
    double x0 = *px0, y0 = *py0, x1 = *px1, y1 = *py1;
    for (;;) {
        int c0 = outCode(x0, y0, xmin, ymin, xmax, ymax);
        int c1 = outCode(x1, y1, xmin, ymin, xmax, ymax);
        int c;
        double x = 0.0, y = 0.0;
        if ((c0 | c1) == 0) {
            *px0 = x0; *py0 = y0; *px1 = x1; *py1 = y1;
            return 1;
        }
        if ((c0 & c1) != 0) return 0;
        c = c0 != 0 ? c0 : c1;
        if (c & 8) {
            x = x0 + (x1 - x0) * (ymax - y0) / (y1 - y0);
            y = ymax;
        } else if (c & 4) {
            x = x0 + (x1 - x0) * (ymin - y0) / (y1 - y0);
            y = ymin;
        } else if (c & 2) {
            y = y0 + (y1 - y0) * (xmax - x0) / (x1 - x0);
            x = xmax;
        } else {
            y = y0 + (y1 - y0) * (xmin - x0) / (x1 - x0);
            x = xmin;
        }
        if (c == c0) {
            x0 = x; y0 = y;
        } else {
            x1 = x; y1 = y;
        }
    }
}

void IzCanvas_DrawLine(IzCanvas* pCanvas, int iX0, int iY0,
                       int iX1, int iY1, int iColor) {
    double x0, y0, x1, y1;
    int dx, dy, sx, sy, err, e2;
    if (pCanvas == NULL) return;
    if (iX0 == iX1 && iY0 == iY1) {
        IzCanvas_SetPixel(pCanvas, iX0, iY0, iColor);
        return;
    }
    x0 = (double)iX0; y0 = (double)iY0;
    x1 = (double)iX1; y1 = (double)iY1;
    if (!clipLine(&x0, &y0, &x1, &y1, 0.0, 0.0,
                  (double)(pCanvas->iWidth - 1), (double)(pCanvas->iHeight - 1))) {
        return;
    }
    iX0 = (int)(x0 + 0.5);
    iY0 = (int)(y0 + 0.5);
    iX1 = (int)(x1 + 0.5);
    iY1 = (int)(y1 + 0.5);
    dx = iX1 > iX0 ? iX1 - iX0 : iX0 - iX1;
    dy = iY1 > iY0 ? iY1 - iY0 : iY0 - iY1;
    sx = iX0 < iX1 ? 1 : -1;
    sy = iY0 < iY1 ? 1 : -1;
    err = dx - dy;
    for (;;) {
        IzCanvas_SetPixel(pCanvas, iX0, iY0, iColor);
        if (iX0 == iX1 && iY0 == iY1) break;
        e2 = 2 * err;
        if (e2 > -dy) {
            err -= dy;
            iX0 += sx;
        }
        if (e2 < dx) {
            err += dx;
            iY0 += sy;
        }
    }
}
