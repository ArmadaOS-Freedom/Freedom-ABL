/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Outline coordinates from Freedom's 512 px double-sail logo. */
#pragma once

typedef struct { float X, Y; } SAIL_POINT;

STATIC CONST SAIL_POINT mLargeSail[] = {
  {316.315f,63.5f}, {324.671f,102.812f}, {329.069f,143.587f}, {329.069f,185.389f},
  {329.069f,256.56f}, {316.323f,324.753f}, {292.994f,387.813f},
  {280.821f,386.354f}, {268.43f,385.603f}, {255.863f,385.603f},
  {201.724f,385.603f}, {150.84f,399.54f}, {106.604f,424.022f},
  {213.937f,333.588f}, {290.014f,207.24f}, {316.315f,63.5f}
};
STATIC CONST SAIL_POINT mSmallSail[] = {
  {356.398f,169.27f}, {377.349f,214.386f}, {389.045f,264.671f}, {389.045f,317.689f},
  {389.045f,349.698f}, {384.781f,380.71f}, {376.793f,410.191f},
  {356.908f,401.716f}, {335.953f,395.269f}, {314.186f,391.106f},
  {341.415f,323.756f}, {356.411f,250.15f}, {356.411f,173.041f},
  {356.411f,171.783f}, {356.406f,170.526f}, {356.398f,169.27f}
};

typedef enum { SAIL_BACKDROP, SAIL_MARK, SAIL_HIGHLIGHT, SAIL_SHADE, SAIL_BADGE } SAIL_LAYER;

STATIC struct {
  MASK Art[4];
  MASK Badge;
} mSails;

STATIC VOID
SailsReset (VOID)
{
  for (UINTN Index = 0; Index < sizeof mSails.Art / sizeof mSails.Art[0]; Index++) {
    FreePool (mSails.Art[Index].Data);
  }
  FreePool (mSails.Badge.Data);
  ZeroMem (&mSails, sizeof (mSails));
}

STATIC float
SailUnit (IN float Value)
{
  return Value < 0 ? 0 : Value > 1 ? 1 : Value;
}

STATIC UINT8
SailOpacity (IN SAIL_LAYER Layer, IN float X, IN float Y, IN INT32 Row, IN INT32 Height)
{
  if (Layer == SAIL_BACKDROP) {
    float T = (float)Row / Height;
    float Fade = SailUnit (T / .15f) * SailUnit ((1 - T) / .30f);
    float Gradient = SailUnit (((X - 75) * 290 + (Y - 410) * -15) / 84325);
    return (UINT8)(48 * Fade * (.55f + .45f * Gradient));
  }
  if (Layer == SAIL_HIGHLIGHT) {
    float Gradient = SailUnit (((X - 115) * 211 + (Y - 421) * -331) / 154082);
    return (UINT8)(72 * (1 - Gradient));
  }
  if (Layer == SAIL_SHADE) {
    float Gradient = SailUnit (((X - 300) * 90 + (Y - 415) * -245) / 68125);
    return (UINT8)(108 * (1 - Gradient));
  }
  return 255;
}

STATIC VOID
SailPaint (IN OUT MASK *Mask, IN CONST SAIL_POINT *Path, IN float Scale,
           IN float Left, IN float Top, IN SAIL_LAYER Layer)
{
  // RasterMask accumulates coverage across rows. Keep the entire closed
  // outline in its raster, then crop it to the artwork's visible area.
  float MinX = Path[0].X, MinY = Path[0].Y, MaxX = MinX, MaxY = MinY;
  for (UINTN Index = 1; Index < 16; Index++) {
    if (MinX > Path[Index].X) MinX = Path[Index].X;
    if (MinY > Path[Index].Y) MinY = Path[Index].Y;
    if (MaxX < Path[Index].X) MaxX = Path[Index].X;
    if (MaxY < Path[Index].Y) MaxY = Path[Index].Y;
  }
  INT32 X0 = (INT32)(Left + Scale * MinX) - 2;
  INT32 Y0 = (INT32)(Top + Scale * MinY) - 2;
  INT32 X1 = (INT32)(Left + Scale * MaxX) + 2;
  INT32 Y1 = (INT32)(Top + Scale * MaxY) + 2;
  if (X1 <= 0 || Y1 <= 0 || X0 >= Mask->W || Y0 >= Mask->H) return;

  RASTER Raster;
  MASK *Coverage;
  if (!RasterStart (X1 - X0, Y1 - Y0, &Raster, &Coverage)) return;
  for (UINTN Curve = 0; Curve < 5; Curve++) {
    CONST SAIL_POINT *P = Path + 3 * Curve;
    RasterCubic (&Raster,
      Left - X0 + Scale * P[0].X, Top - Y0 + Scale * P[0].Y,
      Left - X0 + Scale * P[1].X, Top - Y0 + Scale * P[1].Y,
      Left - X0 + Scale * P[2].X, Top - Y0 + Scale * P[2].Y,
      Left - X0 + Scale * P[3].X, Top - Y0 + Scale * P[3].Y);
  }
  Coverage = RasterFinish (&Raster, Coverage);
  INT32 FirstX = X0 > 0 ? X0 : 0, EndX = X1 < Mask->W ? X1 : Mask->W;
  INT32 FirstY = Y0 > 0 ? Y0 : 0, EndY = Y1 < Mask->H ? Y1 : Mask->H;
  for (INT32 Y = FirstY; Y < EndY; Y++) {
    float LocalY = (Y + .5f - Top) / Scale;
    for (INT32 X = FirstX; X < EndX; X++) {
      UINTN Index = (UINTN)Y * Mask->W + X;
      UINT8 Pixel = Coverage->Data[(UINTN)(Y - Y0) * Coverage->W + (X - X0)];
      if (!Pixel) continue;
      UINT8 Opacity = SailOpacity (Layer, (X + .5f - Left) / Scale, LocalY, Y, Mask->H);
      UINT8 Alpha = (UINT8)(Pixel * (UINT32)Opacity / 255);
      if (Mask->Data[Index] < Alpha) Mask->Data[Index] = Alpha;
    }
  }
  FreePool (Coverage);
}

STATIC BOOLEAN
SailMask (IN OUT MASK *Mask, IN RECT R)
{
  if (Mask->Data && Mask->W == R.W && Mask->H == R.H) return FALSE;
  FreePool (Mask->Data);
  *Mask = (MASK){0};
  if (R.W <= 0 || R.H <= 0 || (UINTN)R.W * R.H > 2100000) return FALSE;
  UINT8 *Alpha = AllocateZeroPool ((UINTN)R.W * R.H);
  if (!Alpha) return FALSE;
  *Mask = (MASK){R.W, R.H, Alpha};
  return TRUE;
}

STATIC VOID
SailArt (IN RECT R)
{
  float Unit = (float)R.W / 383;
  float Large = Unit * 2.47f, Small = Unit * .66f;
  float ArtX = R.W * .39f - 248 * Large, ArtY = R.H * .615f - 244 * Large;
  float LogoX = R.W * .46f - 248 * Small, LogoY = R.H * .48f - 244 * Small;
  UINT32 Colors[] = {THEME_ACCENT, THEME_ACCENT, THEME_TEXT, THEME_NIGHT};
  for (UINTN Layer = 0; Layer < sizeof mSails.Art / sizeof mSails.Art[0]; Layer++) {
    MASK *Mask = &mSails.Art[Layer];
    if (SailMask (Mask, R)) {
      if (Layer == SAIL_BACKDROP) {
        SailPaint (Mask, mLargeSail, Large, ArtX, ArtY, SAIL_BACKDROP);
        SailPaint (Mask, mSmallSail, Large, ArtX, ArtY, SAIL_BACKDROP);
      } else {
        if (Layer != SAIL_SHADE) SailPaint (Mask, mLargeSail, Small, LogoX, LogoY, Layer);
        if (Layer != SAIL_HIGHLIGHT) SailPaint (Mask, mSmallSail, Small, LogoX, LogoY, Layer);
      }
    }
    if (Mask->Data) DrawMask (R.X, R.Y, Mask, Colors[Layer]);
  }
}

STATIC VOID
SailBadge (IN RECT R, IN BOOLEAN Day)
{
  RoundRect (R, 1.5f, Day ? THEME_ACCENT : THEME_CARD);
  if (!Day) Ring (R, 1.5f, .5f, THEME_LINE);
  if (SailMask (&mSails.Badge, R)) {
    float Scale = (float)R.W * .86f / 512;
    float X = R.W * .5f - 248 * Scale, Y = R.H * .5f - 244 * Scale;
    SailPaint (&mSails.Badge, mLargeSail, Scale, X, Y, SAIL_BADGE);
    SailPaint (&mSails.Badge, mSmallSail, Scale, X, Y, SAIL_BADGE);
  }
  if (mSails.Badge.Data) DrawMask (R.X, R.Y, &mSails.Badge, 0xffffff);
}
