/* SPDX-License-Identifier: GPL-3.0-only */
/* Artwork from Freedom kShimC, src/ui/menu_star_chart.h. The linework
 * is rendered with OpenABL masks, with no kShim input or storage code. */
typedef struct { INT32 x, y; } STAR_POINT;
STATIC CONST STAR_POINT Star_body[] = {{820,25},{780,210},{710,350},{650,430},{790,375},{695,550},{600,620},{720,575},
        {570,770},{395,840},{260,815},{140,935},{195,640},{270,440},{390,280},{620,155}};
STATIC CONST STAR_POINT Star_barbs[] = {{240,850},{150,900}, {350,745},{260,808}, {455,645},{395,700},
        {700,320},{790,375}, {720,420},{655,470}};
STATIC CONST STAR_POINT Star_dup[] = {{795,55},{757,215},{690,352},{632,432}};
STATIC CONST STAR_POINT Star_tablet[] = {{200,50},{900,180},{780,950},{80,820}};
STATIC CONST STAR_POINT Star_inner[] = {{235,120},{830,230},{715,880},{155,770}};
STATIC CONST STAR_POINT Star_orbit[] = {{992,413},{995,482},{978,552},{943,620},{891,683},{824,739},{745,786},{656,822},
        {561,845},{463,855},{367,852},{277,835},{195,805},{124,764},{68,712},{29,653},
        {7,587},{5,518},{22,448},{57,380},{109,317},{176,261},{255,214},{344,178},
        {439,155},{537,145},{633,148},{723,165},{805,195},{876,236},{932,288},{971,347}};
STATIC CONST STAR_POINT Star_orbit2[] = {{992,542},{957,610},{905,673},{838,729},{759,776},{670,812},{575,835}};
STATIC CONST STAR_POINT Star_ridgeL[] = {{0,880},{90,760},{200,470},{310,720},{430,380},
        {560,690},{680,540},{820,780},{1000,880}};
STATIC CONST STAR_POINT Star_snowL[] = {{200,500},{250,540},{430,410},{480,455},{680,570},{725,610}};
STATIC CONST STAR_POINT Star_ridgeR[] = {{0,860},{110,720},{230,440},{350,700},{470,560},
        {610,780},{740,470},{870,740},{1000,860}};
STATIC CONST STAR_POINT Star_snowR[] = {{230,470},{280,515},{740,500},{785,545}};

typedef struct {
  MASK Layer[3];
  UINT8 *Pixels;
  INT32 W, H;
} STAR_ART;

STATIC STAR_ART mStar[4];

STATIC VOID
StarReset (VOID)
{
  for (UINTN i = 0; i < 4; ++i) {
    if (mStar[i].Pixels) FreePool (mStar[i].Pixels);
  }
  ZeroMem (mStar, sizeof (mStar));
}

// Draw into alpha masks once per layout. Use a round stroke with a
// one-pixel antialiasing band. The panel never needs a full-screen layer.
STATIC VOID
StarLine (MASK *M, INT32 X, INT32 Y, INT32 U, INT32 V, INT32 Weight)
{
  float Dx = (float)(U-X), Dy = (float)(V-Y), Len = Dx*Dx + Dy*Dy;
  float Half = (float)Weight * 0.5f;
  float Outer = (Half+0.5f)*(Half+0.5f);
  float Inner = (Half-0.5f)*(Half-0.5f);
  INT32 Xo = Imax (0, Imin (X,U)-Weight), Xe = Imin (M->W-1, Imax (X,U)+Weight);
  INT32 Yo = Imax (0, Imin (Y,V)-Weight), Ye = Imin (M->H-1, Imax (Y,V)+Weight);
  for (INT32 j = Yo; j <= Ye; ++j) {
    for (INT32 i = Xo; i <= Xe; ++i) {
      float A = (float)(i-X), B = (float)(j-Y);
      float T = Len > 0 ? (A*Dx+B*Dy)/Len : 0;
      T = T < 0 ? 0 : (T > 1 ? 1 : T);
      A -= T*Dx; B -= T*Dy;
      float D = A*A+B*B;
      if (D < Outer) {
        UINT8 *P = &M->Data[(UINTN)j*M->W+i];
        UINT8 Op = D < Inner ? 255 : (UINT8)(255*(Outer-D)/(Outer-Inner));
        if (*P < Op) *P = Op;
      }
    }
  }
}

STATIC VOID
StarPath (MASK *M, RECT R, CONST STAR_POINT *P, UINTN Count, INT32 Weight,
          BOOLEAN Closed, BOOLEAN Pairs)
{
  for (UINTN i = 0; i+1 < Count+(Closed?1U:0U); i += Pairs ? 2 : 1) {
    CONST STAR_POINT A = P[i], B = P[(i+1)%Count];
    StarLine (M, R.X + A.x*R.W/1000, R.Y + A.y*R.H/1000,
              R.X + B.x*R.W/1000, R.Y + B.y*R.H/1000, Weight);
  }
}

STATIC VOID
StarFeather (MASK *Gold, MASK *Ink, RECT Box, INT32 Width)
{
  StarPath (Gold, Box, Star_body, 16, Width, TRUE, FALSE);
  StarPath (Ink, Box, Star_barbs, 10, 1, FALSE, TRUE);
  StarPath (Gold, Box, Star_dup, 4, 1, FALSE, TRUE);
  StarLine (Ink, Box.X+Box.W/10, Box.Y+Box.H*98/100,
            Box.X+Box.W*78/100, Box.Y+Box.H*11/100, Width);
}

STATIC VOID
StarTip (MASK *M, INT32 X, INT32 Y, INT32 R, INT32 W)
{
  STATIC CONST STAR_POINT Points[] = {
    {500,0},{605,370},{1000,500},{630,605},
    {500,1000},{395,630},{0,500},{370,395}
  };
  StarPath (M, Rect (X-R,Y-R,2*R,2*R), Points, 8, W, TRUE, FALSE);
}

STATIC VOID
StarSketch (UINTN Index, STAR_ART *S)
{
  MASK *Gold = &S->Layer[0], *Ink = &S->Layer[1], *Muted = &S->Layer[2];
  INT32 W = S->W, H = S->H, D = Imax (1, ToPxInt (0.85f));
  RECT Box = Inset (Rect (0,0,W,H),D+1);
  if (Index == 0) {
    StarFeather (Gold, Ink, Box, D);
  } else if (Index == 1) {
    STATIC CONST STAR_POINT Moon[] = {
      {1000,500},{962,691},{854,854},{691,962},{500,1000},{309,962},
      {146,854},{38,691},{0,500},{38,309},{146,146},{309,38},
      {500,0},{691,38},{854,146},{962,309}
    };
    INT32 Th = H*75/100, Tw = Th*82/100;
    RECT Tb = Rect ((W-Tw)/2, H*52/100-Th/2,Tw,Th);
    StarPath (Muted,Tb,Star_tablet,4,D,TRUE,FALSE);
    StarPath (Muted,Tb,Star_inner,4,D,TRUE,FALSE);
    StarPath (Ink,Box,Star_orbit,32,D,TRUE,FALSE);
    StarPath (Muted,Box,Star_orbit2,7,1,FALSE,FALSE);
    StarFeather (Gold,Ink,Rect (Tb.X+Tw*3/10,Tb.Y+Th*18/100,Tw*4/10,Th*64/100),D);
    StarTip (Ink,W*11/100,H*18/100,H*45/1000,D);
    StarTip (Gold,W*75/100,H*14/100,H*32/1000,D);
    StarTip (Muted,W*12/100,H*82/100,H*38/1000,D);
    StarTip (Gold,W*9/10,H*76/100,H*4/100,D);
    INT32 Radius = H*7/100;
    INT32 X = W*85/100, Y = H*33/100;
    StarPath (Muted,Rect (X-Radius,Y-Radius,2*Radius,2*Radius),Moon,16,D,TRUE,FALSE);
    StarLine (Muted,X-Radius/3,Y-Radius/4,X-Radius/8,Y-Radius/3,D);
    StarLine (Muted,X+Radius/5,Y+Radius/6,X+Radius/2,Y+Radius/12,D);
    StarLine (Muted,X-Radius/2,Y+Radius/3,X-Radius/4,Y+Radius/2,D);
  } else {
    BOOLEAN Left = Index == 2;
    StarPath (Muted,Box,Left ? Star_ridgeL : Star_ridgeR,9,D,FALSE,FALSE);
    StarPath (Ink,Box,Left ? Star_snowL : Star_snowR,Left ? 6 : 4,1,FALSE,TRUE);
    StarLine (Muted,Box.X,H-D-1,W-Box.X,H-D-1,1);
  }
}

STATIC VOID
StarDraw (UINTN Index, RECT R)
{
  STATIC CONST UINT32 Colors[] = { THEME_ACCENT, THEME_TEXT, THEME_TEXT2 };
  if (Index >= 4 || R.W < 12 || R.H < 8 || R.W > 4096 || R.H > 4096) return;
  STAR_ART *S = &mStar[Index];
  // Hint widths change across screens and locales even on the same panel.
  // This slot is used once per frame. FrameBegin discarded the old draw list.
  if (S->Pixels && (S->W != R.W || S->H != R.H)) {
    FreePool (S->Pixels);
    ZeroMem (S, sizeof (*S));
  }
  if (!S->Pixels) {
    UINTN Count = (UINTN)R.W * R.H;
    if (Count > 2100000) return;
    S->Pixels = AllocatePool (3*Count);
    if (!S->Pixels) return;
    ZeroMem (S->Pixels,3*Count);
    S->W = R.W; S->H = R.H;
    for (UINTN n=0; n < 3; ++n) {
      S->Layer[n] = (MASK){R.W,R.H,S->Pixels+n*Count};
    }
    StarSketch (Index,S);
  }
  for (UINTN n=0; n < 3; ++n) DrawMask (R.X,R.Y,&S->Layer[n],Colors[n]);
}
