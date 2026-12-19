// SPDX-License-Identifier: MIT
// gdi32: device contexts, bitmaps, fonts, brushes and text.
#pragma once

#define GetRValue(rgb) ((BYTE)(rgb))
#define GetGValue(rgb) ((BYTE)(((WORD)(rgb)) >> 8))
#define GetBValue(rgb) ((BYTE)((rgb) >> 16))

inline BOOL SetRect(RECT * rect, int left, int top, int right, int bottom)
{
	if (rect == NULL) return FALSE;
	rect->left = left;
	rect->top = top;
	rect->right = right;
	rect->bottom = bottom;
	return TRUE;
}

inline BOOL SetRectEmpty(RECT * rect)
{
	return SetRect(rect, 0, 0, 0, 0);
}

inline BOOL OffsetRect(RECT * rect, int dx, int dy)
{
	if (rect == NULL) return FALSE;
	rect->left += dx;
	rect->right += dx;
	rect->top += dy;
	rect->bottom += dy;
	return TRUE;
}

inline BOOL PtInRect(RECT const * rect, POINT point)
{
	return point.x >= rect->left && point.x < rect->right && point.y >= rect->top && point.y < rect->bottom;
}

#define BI_RGB       0
#define BI_RLE8      1
#define BI_RLE4      2
#define BI_BITFIELDS 3

#pragma pack(push, 2)
typedef struct tagBITMAPFILEHEADER {
	WORD  bfType;
	DWORD bfSize;
	WORD  bfReserved1;
	WORD  bfReserved2;
	DWORD bfOffBits;
} BITMAPFILEHEADER, * LPBITMAPFILEHEADER, * PBITMAPFILEHEADER;
#pragma pack(pop)

typedef struct tagBITMAPINFOHEADER {
	DWORD biSize;
	LONG  biWidth;
	LONG  biHeight;
	WORD  biPlanes;
	WORD  biBitCount;
	DWORD biCompression;
	DWORD biSizeImage;
	LONG  biXPelsPerMeter;
	LONG  biYPelsPerMeter;
	DWORD biClrUsed;
	DWORD biClrImportant;
} BITMAPINFOHEADER, * LPBITMAPINFOHEADER, * PBITMAPINFOHEADER;

typedef struct tagRGBQUAD {
	BYTE rgbBlue;
	BYTE rgbGreen;
	BYTE rgbRed;
	BYTE rgbReserved;
} RGBQUAD, * LPRGBQUAD;

typedef struct tagBITMAPINFO {
	BITMAPINFOHEADER bmiHeader;
	RGBQUAD          bmiColors[1];
} BITMAPINFO, * LPBITMAPINFO, * PBITMAPINFO;

static_assert(sizeof(BITMAPFILEHEADER) == 14, "BITMAPFILEHEADER is 14 bytes");
static_assert(sizeof(BITMAPINFOHEADER) == 40, "BITMAPINFOHEADER is 40 bytes");

// Text is copied unchanged: the game's strings are treated as already being in the OEM code page.
inline BOOL CharToOemBuffA(char const * source, char * dest, DWORD length)
{
	for (DWORD i = 0; i < length; i++) dest[i] = source[i];
	return TRUE;
}
#define CharToOemBuff CharToOemBuffA
