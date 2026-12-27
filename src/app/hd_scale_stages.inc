// The steps of HD Mod's scaling filters (HD_MCR.dll of 5.0), each as the colour of one pixel of the step's picture. The
// text is both C++ (hd_scale.cpp: compared with HD's own code to the bit) and HLSL (gpu_scale.cpp: what the game draws
// with): H3_SHARED passes its argument through in the first and makes a string of it in the second. So only what both
// languages have: int, int3 (red, green, blue, 0..255), functions declared before their use, no arrays.
//
// The includer provides
//   int3 In(int x, int y)    the step's input, black outside the picture (HD's buffers have a black border there)
//   int Brightness(int3 c)   see hd_scale.cpp
//   bool Same(int3, int3)
//   inW, inH, outW, outH     the sizes of the step's input and output
//   gain, shift              Sharpen's weights; side, centre: Unsharp's

H3_SHARED(
static const int kMaxLevel = 255;  // of a colour
static const int kQuarterShift = 2;
static const int kNextButOne = 2;  // texels away
)

// Nearest texel, as HD's "Off".
H3_SHARED(
int3 Nearest(int x, int y) { return In(x * inW / outW, y * inH / outH); }
)

// Bilinear in 16.16 with 8 bits of the fraction, from the texels' corners (not their centres).
H3_SHARED(
static const int kFixedShift = 16;
static const int kFixedHalf = 0x8000;
static const int kPartShift = 8;
static const int kPartMask = 255;

int3 Mix(int3 a, int3 b, int part) { return a + ((b * part) >> kPartShift) - ((a * part) >> kPartShift); }

int3 Bilinear(int x, int y) {
    int sx = ((inW << kFixedShift) + kFixedHalf) / outW * x;
    int sy = ((inH << kFixedShift) + kFixedHalf) / outH * y;
    int px = sx >> kFixedShift;
    int py = sy >> kFixedShift;
    int partX = (sx >> kPartShift) & kPartMask;
    int3 upper = Mix(In(px, py), In(px + 1, py), partX);
    int3 lower = Mix(In(px, py + 1), In(px + 1, py + 1), partX);
    return Mix(upper, lower, (sy >> kPartShift) & kPartMask);
}
)

// The sharpeners. Sharpen and SharpenTwice weigh the pixel against its right and lower neighbours.
H3_SHARED(
int3 Sharpen(int x, int y) {
    return min(max(In(x, y) * gain - In(x + 1, y) - In(x, y + 1), 0) >> shift, kMaxLevel);
}

int3 SharpenTwice(int x, int y) {
    int3 c = In(x, y);
    return min(max(c + (c >> 1) - (In(x + 1, y) >> kQuarterShift) - (In(x, y + 1) >> kQuarterShift), 0), kMaxLevel);
}

int3 Unsharp(int x, int y) {
    if (x == 0 || y == 0) return In(-1, -1);
    int3 around = In(x - 1, y) + In(x + 1, y) + In(x, y - 1) + In(x, y + 1);
    return min(max(In(x, y) * centre - around * side, 0) >> kFixedShift, kMaxLevel);
}
)

// What the enlargers share: colours count as alike within 15 levels of brightness.
H3_SHARED(
static const int kAlike = 5921370;

int3 Clamped(int x, int y) { return In(clamp(x, 0, inW - 1), clamp(y, 0, inH - 1)); }
int3 Average(int3 a, int3 b) { return (a + b) >> 1; }

bool Alike(int3 a, int3 b) {
    int apart = Brightness(a) - Brightness(b);
    return apart >= -kAlike && apart < kAlike;
}
)

// Scale2x with alike colours in place of equal ones and an average in place of a copy.
H3_SHARED(
int3 Scale2x(int x, int y) {
    int px = x >> 1;
    int py = y >> 1;
    int3 c = Clamped(px, py);
    int3 up = Clamped(px, py - 1);
    int3 left = Clamped(px - 1, py);
    int3 right = Clamped(px + 1, py);
    int3 down = Clamped(px, py + 1);
    if (Alike(up, down) || Alike(left, right)) return c;
    if ((y & 1) == 0) {
        if ((x & 1) == 0) return Alike(left, up) ? Average(left, up) : c;
        return Alike(up, right) ? Average(right, up) : c;
    }
    if ((x & 1) == 0) return Alike(left, down) ? Average(down, left) : c;
    return Alike(down, right) ? Average(down, right) : c;
}
)

// SmoothSaI (2xSaI with alike colours). The texels around the pixel a:
//   i e f j
//   g a b k
//   h c d l
//   m n o
H3_SHARED(
static const int kBothAlike = 2;

int Vote(int3 a, int3 b, int3 one, int3 other) {
    int likeA = 0;
    int likeB = 0;
    if (Alike(a, one)) likeA += 1; else if (Alike(b, one)) likeB += 1;
    if (Alike(a, other)) likeA += 1; else if (Alike(b, other)) likeB += 1;
    return (likeB < kBothAlike ? 0 : 1) - (likeA < kBothAlike ? 0 : 1);
}

// The pixel between a and b; a with d and b with c are not both alike.
int3 SaiSide(int3 a, int3 b, int3 c, int3 d, int3 e, int3 f, int3 h, int3 i, int3 j, int3 l) {
    bool ad = Alike(a, d);
    bool bc = Alike(b, c);
    if (ad) {
        if (Alike(a, e) && Alike(b, l)) return a;
        if (Alike(a, c) && Alike(a, f) && !Alike(b, e) && Alike(b, j)) return a;
        return Average(a, b);
    }
    if (bc) {
        if (Alike(b, f) && Alike(a, h)) return b;
    } else if (Alike(a, c) && Alike(a, f) && !Alike(b, e) && Alike(b, j)) return a;
    if (Alike(b, e) && Alike(b, d) && !Alike(a, f) && Alike(a, i)) return b;
    return Average(a, b);
}
)
H3_SHARED(
int3 SmoothSai(int x, int y) {
    int px = x >> 1;
    int py = y >> 1;
    int3 a = Clamped(px, py);
    if ((x & 1) == 0 && (y & 1) == 0) return a;
    int3 b = Clamped(px + 1, py);
    int3 c = Clamped(px, py + 1);
    int3 d = Clamped(px + 1, py + 1);
    int3 e = Clamped(px, py - 1);
    int3 f = Clamped(px + 1, py - 1);
    int3 g = Clamped(px - 1, py);
    int3 h = Clamped(px - 1, py + 1);
    int3 i = Clamped(px - 1, py - 1);
    bool ad = Alike(a, d);
    bool bc = Alike(b, c);
    if (ad && bc) {
        if (Alike(a, b)) return a;
        if ((y & 1) == 0) return Average(a, b);
        if ((x & 1) == 0) return Average(a, c);
    }
    if ((y & 1) == 0) return SaiSide(a, b, c, d, e, f, h, i, Clamped(px + kNextButOne, py - 1), Clamped(px + kNextButOne, py + 1));
    if ((x & 1) == 0) return SaiSide(a, c, b, d, g, h, f, i, Clamped(px - 1, py + kNextButOne), Clamped(px + 1, py + kNextButOne));
    if (ad != bc) return ad ? a : b;
    if (ad) {
        int votes = Vote(a, b, Clamped(px + kNextButOne, py + 1), Clamped(px + 1, py + kNextButOne)) - Vote(b, a, h, Clamped(px, py + kNextButOne)) -
                    Vote(b, a, Clamped(px + kNextButOne, py), f) + Vote(a, b, g, e);
        if (votes != 0) return votes > 0 ? a : b;
    }
    return (a + b + c + d) >> kQuarterShift;
}
)

// xBRZ x2. Corners: which of the four texels meeting right below (x, y) give their corner to an edge running through:
// 2 bits each for the texel itself, its right, its lower and its lower right one (0 no, 1 yes, 2 a dominant edge).
H3_SHARED(
static const int kDominant = 2;
static const int kCornerMask = 3;
static const int kRightCorner = 2;  // the fields' places
static const int kLowerCorner = 4;
static const int kLowerRightCorner = 6;
static const int kMiddleWeight = 4;  // of the two texels the edge would part
static const int kDominantTimes = 4;

int3 Edge(int x, int y) { return In(max(x, 0), max(y, 0)); }

uint Apart(int3 a, int3 b) { return uint(abs(Brightness(a) - Brightness(b))); }

int Corners(int x, int y) {
    if (x < 0 || y < 0) return 0;
    int3 f = In(x, y);
    int3 g = In(x + 1, y);
    int3 j = In(x, y + 1);
    int3 k = In(x + 1, y + 1);
    if ((Same(f, g) && Same(j, k)) || (Same(f, j) && Same(g, k))) return 0;
    uint rising = Apart(Edge(x - 1, y + 1), f) + Apart(f, Edge(x + 1, y - 1)) + Apart(In(x, y + kNextButOne), k) +
                  Apart(k, In(x + kNextButOne, y)) + kMiddleWeight * Apart(j, g);
    uint falling = Apart(Edge(x - 1, y), j) + Apart(j, In(x + 1, y + kNextButOne)) + Apart(Edge(x, y - 1), g) +
                   Apart(g, In(x + kNextButOne, y + 1)) + kMiddleWeight * Apart(f, k);
    if (rising < falling) {
        int kind = kDominantTimes * rising < falling ? kDominant : 1;
        return (!Same(f, g) && !Same(f, j) ? kind : 0) + (!Same(k, j) && !Same(k, g) ? kind << kLowerRightCorner : 0);
    }
    if (falling < rising) {
        int kind = kDominantTimes * falling < rising ? kDominant : 1;
        return (!Same(j, f) && !Same(j, k) ? kind << kLowerCorner : 0) + (!Same(g, f) && !Same(g, k) ? kind << kRightCorner : 0);
    }
    return 0;
}
)
// One corner of the texel (x, y) cut off: (fx, fy) and (hx, hy) are the two sides the corner lies between, (cellX,
// cellY) in -1 / 1 the quarter whose colour is `now`; own, nextF and nextH the corner's kind and its neighbours' along
// the sides f and h.
H3_SHARED(
static const int kPartsShift = 8;      // the parts below are of 256
static const int kBluntNow = 200;      // a corner with no line cut: the texel's own part and the paint's
static const int kBluntPaint = 56;
static const int kDoubleNow = 43;      // both slopes at once
static const int kDoublePaint = 213;
static const int kSlopeTimes = 2;      // one side this many times the other: a slope, not a diagonal

int3 CutCorner(int3 now, int x, int y, int fx, int fy, int hx, int hy, int own, int nextF, int nextH, int cellX, int cellY) {
    if (own == 0) return now;
    int along = cellX * fx + cellY * fy;
    int across = cellX * hx + cellY * hy;
    if (along < 0 && across < 0) return now;
    int3 e = In(x, y);
    int3 f = Edge(x + fx, y + fy);
    int3 h = Edge(x + hx, y + hy);
    int3 i = Edge(x + fx + hx, y + fy + hy);
    int3 c = Edge(x + fx - hx, y + fy - hy);
    int3 g = Edge(x + hx - fx, y + hy - fy);
    bool cutLine = true;
    if (own < kDominant) {
        if (nextF != 0 && !Alike(e, g)) cutLine = false;
        else if (nextH != 0 && !Alike(e, c)) cutLine = false;
        else if (!Alike(e, i) && Alike(g, h) && Alike(h, i) && Alike(i, f) && Alike(f, c)) cutLine = false;
    }
    int3 paint = Apart(e, f) <= Apart(e, h) ? f : h;
    bool corner = along > 0 && across > 0;
    if (!cutLine) return corner ? (now * kBluntNow + paint * kBluntPaint) >> kPartsShift : now;
    uint fg = Apart(f, g);
    uint hc = Apart(h, c);
    bool shallow = kSlopeTimes * fg <= hc && !Same(e, g) && !Same(Edge(x - fx, y - fy), g);
    bool steep = kSlopeTimes * hc <= fg && !Same(e, c) && !Same(Edge(x - hx, y - hy), c);
    if (corner) {
        if (shallow && steep) return (now * kDoubleNow + paint * kDoublePaint) >> kPartsShift;
        if (shallow || steep) return paint + ((now - paint) >> kQuarterShift);
        return Average(now, paint);
    }
    if (across > 0 ? shallow : steep) return now + ((paint - now) >> kQuarterShift);
    return now;
}

int3 Xbrz(int x, int y) {
    int px = x >> 1;
    int py = y >> 1;
    int cellX = (x & 1) != 0 ? 1 : -1;
    int cellY = (y & 1) != 0 ? 1 : -1;
    int lowerRight = Corners(px, py) & kCornerMask;
    int upperRight = (Corners(px, py - 1) >> kLowerCorner) & kCornerMask;
    int upperLeft = (Corners(px - 1, py - 1) >> kLowerRightCorner) & kCornerMask;
    int lowerLeft = (Corners(px - 1, py) >> kRightCorner) & kCornerMask;
    int3 now = In(px, py);
    now = CutCorner(now, px, py, 1, 0, 0, 1, lowerRight, upperRight, lowerLeft, cellX, cellY);
    now = CutCorner(now, px, py, 0, -1, 1, 0, upperRight, upperLeft, lowerRight, cellX, cellY);
    now = CutCorner(now, px, py, -1, 0, 0, -1, upperLeft, lowerLeft, upperRight, cellX, cellY);
    now = CutCorner(now, px, py, 0, 1, -1, 0, lowerLeft, lowerRight, upperLeft, cellX, cellY);
    return now;
}
)
