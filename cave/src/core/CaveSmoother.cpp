#include "CaveSmoother.h"

#include <iostream>
#include <vector>

#include "Cave.h"
#include "CaveInfo.h"
#include "Debug.h"
#include "TileTypes.h"

namespace Cave {

/// SK-01 (cave_smoother_keep_open.md): false if writing `tile` at cave cell
/// (x, y) would make a walkable cell solid.
static bool keepsWalkable(const TileMap &tm, int x, int y, int tile) {
  return !Cave::isEmpty(tm, x, y) || Cave::isEmpty(tile);
}

//
// There are
// - 4 tiles for the 45 degree slopes (T45_<corner>
// - 4 tiles for the 60 degree 2 vertical tiles (T60_VT_<corner>)
// - 4 tiles for the 60 degree 2 horizontal tiles (T60_HZ_<corner>
//
// Where <corner> is the "solid" corner
// For <corner> number the corners of tile/tile pair clockwise
// from Top Left e.g./ for the 2 tile horizontal pair
//
// 1--|--2
// |  |  |
// 4__|__3
//
// 0000001
// 0001111  => T60_HZ_3 (since 3 is the "solid" corner)
// 1111111
//

//
// The TileGrid's are a 4x4 of tiles where
//   X = don't care
//   B = blank
//   S = set
//   N = loc of 1st tile to change
//   M = loc of 2nd tile to change (of loc1 a one tile update)
//   O = loc of 1st tile to change, but the tile is currently FLOOR
//
// YES. 'N'/'O' = pos1 and 'M' = pos2. Don't @ me!
//
// The UpdateInfo holds a pointer to the TileGrid and the two tiles to replace
// the 'N' and 'M' with. The updates is then a list of all the updates
// to check for a match with in the order to check them (2 tile updates need
// checked first because the single tile update is more general and will also
// match what should be a 2 tile update)
//
// The createUpdateInfos parses the grid for each update and set the pos1, pos2
// based on NM and the mask/update based on XBS.
// i.e. the pattern is just a friendly way to give a method to populate these
// valuesRoundTileInfo is the machine-friendly format. It has a mask and value
//
// The roundEdges iterates over each edge cell and calc's the value for the
// 4x4 grid to the right and down of it. The list of updatesis then searched
// to find a match and set the tile(s) for each matching update.
//
// Two grids are maintained; inGrid is just a copy of the TileMapLayer so
// we aren' getting the tile atlas all the time to find walls and because
// the actual TileMapLayer is being updates.
// The smoothedGrid is a bool if tile has been smoothed
// This stops a tile being updated twice.
//
// We want to check the 4x4 using the top and left border walls and have the
// 4x4 go 'off the side' of right/bottom borders. To do this the two grids
// are larger than the TileMapLayer and the inGrid copy is shifted by 1,1
// e.g. pos 0,0 on the input map is stored at 1,1 in inGrid and we re-adjust
// when setting the tile.
//
const int GRD_W = 4;
const int GRD_H = 4;
const unsigned char X = 'x';
const unsigned char S = 's';
const unsigned char B = 'b';
const unsigned char N = 'n';
const unsigned char M = 'm';
const unsigned char O = 'o';
//
// Two tile updates (30 and 60 slopes)
//
unsigned char TileGrid60b[GRD_H][GRD_W] = {
    {X, S, X, X}, {B, N, S, X}, {B, M, S, X}, {B, B, S, X}};
unsigned char TileGrid60d[GRD_H][GRD_W] = {
    {S, B, B, X}, {S, M, B, X}, {S, N, B, X}, {X, S, X, X}};
unsigned char TileGrid60c[GRD_H][GRD_W] = {
    {X, B, B, S}, {X, B, M, S}, {X, B, N, S}, {X, X, S, X}};
unsigned char TileGrid60a[GRD_H][GRD_W] = {
    {X, S, X, X}, {S, N, B, X}, {S, M, B, X}, {S, B, B, X}};

unsigned char TileGrid30a[GRD_H][GRD_W] = {
    {X, S, S, S}, {S, N, M, B}, {X, B, B, B}, {X, X, X, X}};
unsigned char TileGrid30d[GRD_H][GRD_W] = {
    {X, X, X, X}, {X, B, B, B}, {S, N, M, B}, {X, S, S, S}};
unsigned char TileGrid30c[GRD_H][GRD_W] = {
    {X, X, X, X}, {B, B, B, X}, {B, M, N, S}, {S, S, S, X}};
unsigned char TileGrid30b[GRD_H][GRD_W] = {
    {X, X, X, X}, {S, S, S, X}, {B, M, N, S}, {B, B, B, X}};

// Smoothing can fill FLOOR tiles e.g. Horz/Vert "thin" end tile
// So I now split the 30/60 into 2 the above checks for 3 blanks
// and puts the 30/60. These check for SBB (or BBS) and instead
// puts a blank where the N would be and a 45 for the M.
//
// Horz 2 tile, with 45 and FLOOR
//
unsigned char TileGridHFa[GRD_H][GRD_W] = {
    {X, S, S, S}, {S, N, M, B}, {X, B, B, S}, {X, X, X, X}};
unsigned char TileGridHFd[GRD_H][GRD_W] = {
    {X, X, X, X}, {X, B, B, S}, {S, N, M, B}, {X, S, S, S}};
unsigned char TileGridHFc[GRD_H][GRD_W] = {
    {X, X, X, X}, {S, B, B, X}, {B, M, N, S}, {S, S, S, X}};
unsigned char TileGridHFb[GRD_H][GRD_W] = {
    {X, X, X, X}, {B, S, S, X}, {B, M, N, S}, {B, B, B, X}};

// Vert 2 tile, with 45 and FLOOR
unsigned char TileGridVFb[GRD_H][GRD_W] = {
    {X, S, X, X}, {B, N, S, X}, {B, M, S, X}, {S, B, S, X}};
unsigned char TileGridVFd[GRD_H][GRD_W] = {
    {S, B, S, X}, {S, M, B, X}, {S, N, B, X}, {X, S, X, X}};
unsigned char TileGridVFc[GRD_H][GRD_W] = {
    {X, S, B, S}, {X, B, M, S}, {X, B, N, S}, {X, X, S, X}};
unsigned char TileGridVFa[GRD_H][GRD_W] = {
    {X, S, X, X}, {S, N, B, X}, {S, M, B, X}, {S, B, S, X}};

//
// Single 45 degree tile updates
//
unsigned char TileGrid45b[GRD_H][GRD_W] = {
    {X, X, S, X}, {X, B, N, S}, {X, X, B, X}, {X, X, X, X}};
unsigned char TileGrid45c[GRD_H][GRD_W] = {
    {X, X, B, X}, {X, B, N, S}, {X, X, S, X}, {X, X, X, X}};
unsigned char TileGrid45d[GRD_H][GRD_W] = {
    {X, B, X, X}, {S, N, B, X}, {X, S, X, X}, {X, X, X, X}};
unsigned char TileGrid45a[GRD_H][GRD_W] = {
    {X, S, X, X}, {S, N, B, X}, {X, B, X, X}, {X, X, X, X}};
//
// End cap tile updates
// - West, North, East, South
//
unsigned char TileGridNDw[GRD_H][GRD_W] = {
    {X, X, B, S}, {X, B, N, S}, {X, X, B, S}, {X, X, X, X}};
unsigned char TileGridNDn[GRD_H][GRD_W] = {
    {X, X, X, X}, {X, B, X, X}, {B, N, B, X}, {S, S, S, X}};
unsigned char TileGridNDe[GRD_H][GRD_W] = {
    {S, B, X, X}, {S, N, B, X}, {S, B, X, X}, {X, X, X, X}};
unsigned char TileGridNDs[GRD_H][GRD_W] = {
    {S, S, S, X}, {B, N, B, X}, {X, B, X, X}, {X, X, X, X}};
//
// Single isolated tile update
//
unsigned char TileGridNGL[GRD_H][GRD_W] = {
    {X, B, X, X}, {B, N, B, X}, {X, B, X, X}, {X, X, X, X}};
//
// A line of 2 walls to put end cap on
//
unsigned char TileGrid2Dn[GRD_H][GRD_W] = {
    {X, B, X, X}, {B, N, B, X}, {X, S, X, X}, {X, X, X, X}};
unsigned char TileGrid2Ds[GRD_H][GRD_W] = {
    {X, X, X, X}, {X, S, X, X}, {B, N, B, X}, {X, B, X, X}};
unsigned char TileGrid2De[GRD_H][GRD_W] = {
    {X, X, B, X}, {X, S, N, B}, {X, X, B, X}, {X, X, X, X}};
unsigned char TileGrid2Dw[GRD_H][GRD_W] = {
    {X, B, X, X}, {B, N, S, X}, {X, B, X, X}, {X, X, X, X}};
//
// Added for bit sticking off end. Not sure why TileRounder doesn't need it
//
unsigned char TileGrid21n[GRD_H][GRD_W] = {
    {X, X, X, X}, {B, B, X, X}, {S, N, B, X}, {S, B, X, X}};
unsigned char TileGrid22n[GRD_H][GRD_W] = {
    {X, X, X, X}, {S, S, B, X}, {B, N, B, X}, {X, B, X, X}};
unsigned char TileGrid23n[GRD_H][GRD_W] = {
    {X, X, X, X}, {X, B, S, X}, {B, N, S, X}, {X, B, B, X}};
unsigned char TileGrid24n[GRD_H][GRD_W] = {
    {X, X, X, X}, {X, B, X, X}, {B, N, B, X}, {B, S, S, X}};

unsigned char TileGrid25n[GRD_H][GRD_W] = {
    {X, X, X, X}, {S, B, X, X}, {S, N, B, X}, {B, B, X, X}};
unsigned char TileGrid26n[GRD_H][GRD_W] = {
    {X, X, X, X}, {B, S, S, X}, {B, N, B, X}, {X, B, X, X}};
unsigned char TileGrid27n[GRD_H][GRD_W] = {
    {X, X, X, X}, {X, B, B, X}, {B, N, S, X}, {X, B, S, X}};
unsigned char TileGrid28n[GRD_H][GRD_W] = {
    {X, X, X, X}, {X, B, X, X}, {B, N, B, X}, {S, S, B, X}};
//
// Dead-End updates (both corners rounded)
// - East, South, West, North
// - Need 2 versions to handle map borders
//
unsigned char TileGridDEn1[GRD_H][GRD_W] = {
    {X, S, X, X}, {S, O, S, X}, {X, B, X, X}, {X, X, X, X}};
unsigned char TileGridDEn2[GRD_H][GRD_W] = {
    {X, X, S, X}, {X, S, O, S}, {X, X, B, X}, {X, X, X, X}};

unsigned char TileGridDEs1[GRD_H][GRD_W] = {
    {X, X, X, X}, {X, B, X, X}, {S, O, S, X}, {X, S, X, X}};
unsigned char TileGridDEs2[GRD_H][GRD_W] = {
    {X, X, X, X}, {X, X, B, X}, {X, S, O, S}, {X, X, S, X}};

unsigned char TileGridDEe1[GRD_H][GRD_W] = {
    {X, X, S, X}, {X, B, O, S}, {X, X, S, X}, {X, X, X, X}};
unsigned char TileGridDEe2[GRD_H][GRD_W] = {
    {X, X, X, X}, {X, X, S, X}, {X, B, O, S}, {X, X, S, X}};

unsigned char TileGridDEw1[GRD_H][GRD_W] = {
    {X, S, X, X}, {S, O, B, X}, {X, S, X, X}, {X, X, X, X}};
unsigned char TileGridDEw2[GRD_H][GRD_W] = {
    {X, X, X, X}, {X, S, X, X}, {S, O, B, X}, {X, S, X, X}};

// - N but moved and right a row to handle stop CORNER match
// and maybe problems at map corners.
// - S moved right

// - E and W but moved up a row to handle problem with border dead-ends
// getting matched with Croner updates first

//
// Corner updates (1 corner rounded)
// - Corner A, B, C, D
//
unsigned char TileGridCRa[GRD_H][GRD_W] = {
    {X, S, X, X}, {S, O, X, X}, {X, B, X, X}, {X, X, X, X}};
unsigned char TileGridCRb[GRD_H][GRD_W] = {
    {X, X, S, X}, {X, X, O, S}, {X, X, B, X}, {X, X, X, X}};
unsigned char TileGridCRc[GRD_H][GRD_W] = {
    {X, X, X, X}, {X, X, X, X}, {X, B, O, S}, {X, X, S, X}};
unsigned char TileGridCRd[GRD_H][GRD_W] = {
    {X, X, X, X}, {X, X, X, X}, {S, O, B, X}, {X, S, X, X}};

///////////////////////////////////////////

unsigned char TileDiagNE[GRD_H][GRD_W] = {
    {X, X, X, X}, {X, S, B, X}, {X, B, N, X}, {X, X, X, X}};

unsigned char TileDiagNW[GRD_H][GRD_W] = {
    {X, X, X, X}, {X, B, S, X}, {X, N, B, X}, {X, X, X, X}};

// Mirrors of the two above: open the UPPER wall of the pair. Used only when
// the lower one is a client template tile that setCell will not overwrite
// (CuteLott specs/features/client_template_tiles.md C-04a); listed after the
// originals, so a gap the originals can close never reaches these.
unsigned char TileDiagNEup[GRD_H][GRD_W] = {
    {X, X, X, X}, {X, N, B, X}, {X, B, S, X}, {X, X, X, X}};

unsigned char TileDiagNWup[GRD_H][GRD_W] = {
    {X, X, X, X}, {X, B, N, X}, {X, S, B, X}, {X, X, X, X}};

///////////////////////////////////////////

// a,b,c,d = Corner TL, RT, BR, BL e.g.
// a   b
//  001
//  011   = T45c  ('c' since bottom right set)
//  111
// d   c

// or
//  1000 0000
//  1111 1000   = T30d1 and T30d2
//  1111 1111
// d1   d2
//

////////////////////////////////////////////////////////////////

//
// Pattern is the NMXBS 4x4 grid to us in
// createUpdateInfos to populate the mask/value.offsets
//
// Take the input value of the 4x4 grid for the point being
// checked, apply the mask and compare it to UpdateInfo value.
// If equal then a pattern match has been found. and the
// offset(s) are used on the input put and the tile(s) updated.
//
struct UpdateInfo {
  unsigned char (*pattern)[GRD_W];
  int mask;
  int value;
  // Offsets from the top left corner point being used to
  // create the 4x4 grid of tile1 ad tile2
  int xoff1, yoff1;
  int xoff2, yoff2;
  // The 1 or 2 tiles to update
  TileName t1;
  TileName t2;
};

UpdateInfo updates[] = {
    // Two tiles (30 and 60)
    {TileGrid30a, 0, 0, 0, 0, 0, 0, H30a1, H30a2},
    {TileGrid60b, 0, 0, 0, 0, 0, 0, V60b1, V60b2},
    {TileGrid30c, 0, 0, 0, 0, 0, 0, H30c1, H30c2},
    {TileGrid60d, 0, 0, 0, 0, 0, 0, V60d1, V60d2},

    {TileGrid30b, 0, 0, 0, 0, 0, 0, H30b1, H30b2},
    {TileGrid60c, 0, 0, 0, 0, 0, 0, V60c1, V60c2},
    {TileGrid30d, 0, 0, 0, 0, 0, 0, H30d1, H30d2},
    {TileGrid60a, 0, 0, 0, 0, 0, 0, V60a1, V60a2},

    // Two horz tiles (FLOOR and 45)
    {TileGridHFa, 0, 0, 0, 0, 0, 0, T45a, FLOOR},
    {TileGridHFb, 0, 0, 0, 0, 0, 0, T45b, FLOOR},
    {TileGridHFc, 0, 0, 0, 0, 0, 0, T45c, FLOOR},
    {TileGridHFd, 0, 0, 0, 0, 0, 0, T45d, FLOOR},

    // Two vert tiles (FLOOR and 45)
    {TileGridVFa, 0, 0, 0, 0, 0, 0, T45a, FLOOR},
    {TileGridVFb, 0, 0, 0, 0, 0, 0, T45b, FLOOR},
    {TileGridVFc, 0, 0, 0, 0, 0, 0, T45c, FLOOR},
    {TileGridVFd, 0, 0, 0, 0, 0, 0, T45d, FLOOR},

    // single tiles
    {TileGrid45b, 0, 0, 0, 0, 0, 0, T45b, IGNORE},
    {TileGrid45c, 0, 0, 0, 0, 0, 0, T45c, IGNORE},
    {TileGrid45d, 0, 0, 0, 0, 0, 0, T45d, IGNORE},
    {TileGrid45a, 0, 0, 0, 0, 0, 0, T45a, IGNORE},
    // end caps
    {TileGridNDw, 0, 0, 0, 0, 0, 0, FLOOR, IGNORE},
    {TileGridNDe, 0, 0, 0, 0, 0, 0, FLOOR, IGNORE},
    {TileGridNDn, 0, 0, 0, 0, 0, 0, FLOOR, IGNORE},
    {TileGridNDs, 0, 0, 0, 0, 0, 0, FLOOR, IGNORE},
    // The single isolated tile
    {TileGridNGL, 0, 0, 0, 0, 0, 0, SINGLE, IGNORE},
    // 2 vert/horz tiles
    {TileGrid2Dn, 0, 0, 0, 0, 0, 0, END_N, IGNORE},
    {TileGrid2Ds, 0, 0, 0, 0, 0, 0, END_S, IGNORE},
    {TileGrid2De, 0, 0, 0, 0, 0, 0, END_E, IGNORE},
    {TileGrid2Dw, 0, 0, 0, 0, 0, 0, END_W, IGNORE},
#if 0
    // Bit sticking off end
    { TileGrid21n,  0, 0, 0,0, 0,0, FLOOR, IGNORE},
    { TileGrid22n,  0, 0, 0,0, 0,0, FLOOR, IGNORE},
    { TileGrid23n,  0, 0, 0,0, 0,0, FLOOR, IGNORE},
    { TileGrid24n,  0, 0, 0,0, 0,0, FLOOR, IGNORE},

    { TileGrid25n,  0, 0, 0,0, 0,0, FLOOR, IGNORE},
    { TileGrid26n,  0, 0, 0,0, 0,0, FLOOR, IGNORE},
    { TileGrid27n,  0, 0, 0,0, 0,0, FLOOR, IGNORE},
    { TileGrid28n,  0, 0, 0,0, 0,0, FLOOR, IGNORE}
#endif
};
//
// For rounding anywhere there is a FLOOR with a 90 degree corner
// e.g. a dead-end of a corridor
UpdateInfo cornerUpdates[] = {
    // dead-ends (round both corners)
    {TileGridDEn1, 0, 0, 0, 0, 0, 0, DEND_N, IGNORE},
    {TileGridDEs1, 0, 0, 0, 0, 0, 0, DEND_S, IGNORE},
    {TileGridDEe1, 0, 0, 0, 0, 0, 0, DEND_E, IGNORE},
    {TileGridDEw1, 0, 0, 0, 0, 0, 0, DEND_W, IGNORE},
    {TileGridDEn2, 0, 0, 0, 0, 0, 0, DEND_N, IGNORE},
    {TileGridDEs2, 0, 0, 0, 0, 0, 0, DEND_S, IGNORE},
    {TileGridDEe2, 0, 0, 0, 0, 0, 0, DEND_E, IGNORE},
    {TileGridDEw2, 0, 0, 0, 0, 0, 0, DEND_W, IGNORE},
    // corners (round a single corner)
    {TileGridCRa, 0, 0, 0, 0, 0, 0, CORNR_A, IGNORE},
    {TileGridCRb, 0, 0, 0, 0, 0, 0, CORNR_B, IGNORE},
    {TileGridCRc, 0, 0, 0, 0, 0, 0, CORNR_C, IGNORE},
    {TileGridCRd, 0, 0, 0, 0, 0, 0, CORNR_D, IGNORE},
};

UpdateInfo diagonalUpdates[] = {
    {TileDiagNE, 0, 0, 0, 0, 0, 0, FLOOR, IGNORE},
    {TileDiagNW, 0, 0, 0, 0, 0, 0, FLOOR, IGNORE},
    {TileDiagNEup, 0, 0, 0, 0, 0, 0, FLOOR, IGNORE}, // C-04a
    {TileDiagNWup, 0, 0, 0, 0, 0, 0, FLOOR, IGNORE}, // C-04a
};

//
// Short-side end-caps (CuteLott specs/features/wall_edge_effects.md).
//
// A DEND/CORNR chamfer moves the floor boundary a quarter-tile inside the
// tile, but an adjacent END cap's art paints its side edge line full length,
// so past that corner the two overlap and the boundary reads as two lines.
// After the corner pass has placed the rounded tiles, retarget any END cap
// meeting one of those chamfers to the variant whose side line stops short.
// A plain WALL needs nothing: the client draws its edges in code, per face,
// and already shortens them at chamfers.
//
// Corner bits, A=TL B=TR C=BR D=BL (TileTypes.h).
static const int CN_A = 1, CN_B = 2, CN_C = 4, CN_D = 8;

/// Corners cut away from a tile: the rounded floor tiles, and for END caps
/// their own tip chamfers — which tell us whether a cap's edge line even
/// reaches a given corner.
static int cutCorners(int tile) {
  switch (tile) {
  case DEND_N: return CN_A | CN_B;
  case DEND_S: return CN_C | CN_D;
  case DEND_E: return CN_B | CN_C;
  case DEND_W: return CN_A | CN_D;
  case CORNR_A: return CN_A;
  case CORNR_B: return CN_B;
  case CORNR_C: return CN_C;
  case CORNR_D: return CN_D;
  case END_N: case END_N_CTE: case END_N_CTW: case END_N_CT2:
    return CN_A | CN_B;
  case END_S: case END_S_CTE: case END_S_CTW: case END_S_CT2:
    return CN_C | CN_D;
  case END_E: case END_E_CTN: case END_E_CTS: case END_E_CT2:
    return CN_B | CN_C;
  case END_W: case END_W_CTN: case END_W_CTS: case END_W_CT2:
    return CN_A | CN_D;
  default: return 0;
  }
}

/// Any end-cap, plain or short-sided. Counts as SOLID for the corner pass.
static bool isEndCap(int tile) {
  switch (tile) {
  case END_N: case END_N_CTE: case END_N_CTW: case END_N_CT2:
  case END_S: case END_S_CTE: case END_S_CTW: case END_S_CT2:
  case END_E: case END_E_CTN: case END_E_CTS: case END_E_CT2:
  case END_W: case END_W_CTN: case END_W_CTS: case END_W_CT2:
    return true;
  default: return false;
  }
}

static bool isRoundedFloor(int tile) {
  return tile == DEND_N || tile == DEND_S || tile == DEND_E || tile == DEND_W ||
         tile == CORNR_A || tile == CORNR_B || tile == CORNR_C ||
         tile == CORNR_D;
}

/// Shorten the cap's edge line on the side facing (dx,dy). Returns the tile
/// unchanged when that side is the cap's tip or its back — neither carries a
/// side line to shorten — or when it is already shortened there.
static int retractEndCap(int tile, int dx, int dy) {
  const bool east = dx > 0, west = dx < 0, north = dy < 0, south = dy > 0;
  switch (tile) {
  // N/S caps point along Y, so their side lines are east and west.
  case END_N:     return east ? END_N_CTE : west ? END_N_CTW : tile;
  case END_N_CTE: return west ? END_N_CT2 : tile;
  case END_N_CTW: return east ? END_N_CT2 : tile;
  case END_S:     return east ? END_S_CTE : west ? END_S_CTW : tile;
  case END_S_CTE: return west ? END_S_CT2 : tile;
  case END_S_CTW: return east ? END_S_CT2 : tile;
  // E/W caps point along X, so their side lines are north and south.
  case END_E:     return north ? END_E_CTN : south ? END_E_CTS : tile;
  case END_E_CTN: return south ? END_E_CT2 : tile;
  case END_E_CTS: return north ? END_E_CT2 : tile;
  case END_W:     return north ? END_W_CTN : south ? END_W_CTS : tile;
  case END_W_CTN: return south ? END_W_CT2 : tile;
  case END_W_CTS: return north ? END_W_CT2 : tile;
  default: return tile; // already shortened both sides, or not a cap
  }
}

static void retargetEndCaps(TileMap &tileMap, int w, int h) {
  // Each chamfered corner is shared with two orthogonal neighbours. Crossing
  // the shared edge mirrors the corner letter, so the same physical point is
  // a different corner on the neighbour.
  struct CornerLink { int corner, dx, dy, nbrCorner; };
  static const CornerLink kLinks[] = {
      {CN_A, -1, 0, CN_B}, {CN_A, 0, -1, CN_D}, // top-left:     west, north
      {CN_B, 1, 0, CN_A},  {CN_B, 0, -1, CN_C}, // top-right:    east, north
      {CN_C, 1, 0, CN_D},  {CN_C, 0, 1, CN_B},  // bottom-right: east, south
      {CN_D, -1, 0, CN_C}, {CN_D, 0, 1, CN_A},  // bottom-left:  west, south
  };

  for (int y = 0; y < h; y++) {
    for (int x = 0; x < w; x++) {
      const int tile = Cave::getTile(tileMap, x, y);
      if (!isRoundedFloor(tile)) continue;
      const int cuts = cutCorners(tile);
      for (const CornerLink &l : kLinks) {
        if (!(cuts & l.corner)) continue;
        const int nx = x + l.dx, ny = y + l.dy;
        if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
        const int nbr = Cave::getTile(tileMap, nx, ny);
        if (!isEndCap(nbr)) continue;
        // The cap's own tip chamfer already stops its line short there.
        if (cutCorners(nbr) & l.nbrCorner) continue;
        // Face direction is back toward this cell.
        const int upd = retractEndCap(nbr, -l.dx, -l.dy);
        if (upd != nbr) Cave::setCell(tileMap, nx, ny, upd);
      }
    }
  }
}

//
// For rounding anywhere there is a sharp point e.g.
// two adjacent 45 degree slopes /\.
typedef TileName TileName2x2[2][2];

struct PointUpdate {
  const TileName2x2 *grids;
  int numGrids;
  int xoff1;
  int yoff1;
  TileName tile1;
};

template <size_t NUM>
constexpr PointUpdate make_point_update(const TileName2x2 (&grids)[NUM],
                                        int xoff1, int yoff1, TileName tile1) {
  return {grids, static_cast<int>(NUM), xoff1, yoff1, tile1};
}

static const TileName2x2 Grids_45a_2CUTS[] = {
    {{IGNORE, T45d}, {T45b, T45a}},
    {{IGNORE, T45d}, {H30b1, T45a}},
    {{IGNORE, T45d}, {V60b2, T45a}},

    {{IGNORE, H30d1}, {V60b1, T45a}},  
    {{IGNORE, H30d1}, {H30b2, T45a}},  
    {{IGNORE, H30d1}, {T45b, T45a}},  
    
    {{IGNORE, V60d1}, {V60b1, T45a}},  
    {{IGNORE, V60d1}, {H30b2, T45a}},  
    {{IGNORE, V60d1}, {T45b, T45a}},  
};

static const TileName2x2 Grids_45b_2CUTS[] = {
    {{T45c, IGNORE}, {T45b, T45a}},
    {{T45c, IGNORE}, {V60a2, T45a}},
    {{T45c, IGNORE}, {H30a1, T45a}},

    {{H30c2, IGNORE}, {T45b, T45a}},
    {{H30c2, IGNORE}, {T45b, H30a1}},
    {{H30c2, IGNORE}, {T45b, V60a2}},    

    {{V60c1, IGNORE}, {T45b, T45a}},
    {{V60c1, IGNORE}, {T45b, H30a1}},
    {{V60c1, IGNORE}, {T45b, V60a2}},
};

static const TileName2x2 Grids_45c_2CUTS[] = {
    {{T45c, T45d}, {T45b, IGNORE}},
    {{T45c, T45d}, {V60b1, IGNORE}},
    {{T45c, T45d}, {H30b2, IGNORE}},

    {{T45c, H30d1}, {T45b, IGNORE}},
    {{T45c, H30d1}, {V60b1, IGNORE}},
    {{T45c, H30d1}, {H30b2, IGNORE}},

    {{T45c, V60d2}, {T45b, IGNORE}},
    {{T45c, V60d2}, {V60b1, IGNORE}},
    {{T45c, V60d2}, {H30b2, IGNORE}},
};

static const TileName2x2 Grids_45d_2CUTS[] = {
    {{T45c, T45d}, {IGNORE, T45a}},
    {{T45c, T45d}, {IGNORE, V60a1}},
    {{T45c, T45d}, {IGNORE, H30a2}},

    {{V60c2, T45d}, {IGNORE, T45a}},
    {{V60c2, T45d}, {IGNORE, V60a1}},
    {{V60c2, T45d}, {IGNORE, H30a2}},

    {{H30c1, T45d}, {IGNORE, T45a}},
    {{H30c1, T45d}, {IGNORE, V60a1}},
    {{H30c1, T45d}, {IGNORE, H30a2}},
};

// 2 corners (b and d) from T45a
static const TileName2x2 Grids_45a_bCUT[] = {
    {{IGNORE, T45d}, {IGNORE, T45a}},

    {{IGNORE, H30d2}, {IGNORE, T45a}},
    {{IGNORE, V60d1}, {IGNORE, T45a}},
};
static const TileName2x2 Grids_45a_dCUT[] = {
    {{IGNORE, IGNORE}, {T45b, T45a}},

    {{IGNORE, IGNORE}, {V60b2, T45a}},
    {{IGNORE, IGNORE}, {H30b1, T45a}},
};
// 2 corners (a and c) from T45b
static const TileName2x2 Grids_45b_aCUT[] = {
    {{T45c, IGNORE}, {T45b, IGNORE}},

    {{H30c2, IGNORE}, {T45b, IGNORE}},
    {{V60c1, IGNORE}, {T45b, IGNORE}},
};
static const TileName2x2 Grids_45b_cCUT[] = {
    {{IGNORE, IGNORE}, {T45b, T45a}},

    {{IGNORE, IGNORE}, {T45b, V60a2}},
    {{IGNORE, IGNORE}, {T45b, H30a1}},
};
// 2 corners (b and d) from T45c
static const TileName2x2 Grids_45c_bCUT[] = {
    {{T45c, T45d}, {IGNORE, IGNORE}},

    {{T45c, V60d2}, {IGNORE, IGNORE}},
    {{T45c, H30d1}, {IGNORE, IGNORE}},
};
static const TileName2x2 Grids_45c_dCUT[] = {
    {{T45c, IGNORE}, {T45b, IGNORE}},

    {{T45c, IGNORE}, {H30b2, IGNORE}},
    {{T45c, IGNORE}, {V60b1, IGNORE}},
};
// 2 corners (a and c) from T45d
static const TileName2x2 Grids_45d_aCUT[] = {
    {{T45c, T45d}, {IGNORE, IGNORE}},

    {{V60c2, T45d}, {IGNORE, IGNORE}},
    {{H30c1, T45d}, {IGNORE, IGNORE}},
};
static const TileName2x2 Grids_45d_cCUT[] = {
    {{IGNORE, T45d}, {IGNORE, T45a}},

    {{IGNORE, T45d}, {IGNORE, H30a2}},
    {{IGNORE, T45d}, {IGNORE, V60a1}},
};

static const TileName2x2 Grids_30a[] = {
    {{H30b1, H30a1}, {IGNORE, IGNORE}},
    {{T45b, H30a1}, {IGNORE, IGNORE}}
};
static const TileName2x2 Grids_30b[] = {
    {{H30b1, H30a1}, {IGNORE, IGNORE}},
    {{H30b1, T45a}, {IGNORE, IGNORE}}
};
static const TileName2x2 Grids_30c[] = {
    {{H30c1, H30d1}, {IGNORE, IGNORE}},
    {{H30c1, T45d}, {IGNORE, IGNORE}}
};
static const TileName2x2 Grids_30d[] = {
    {{H30c1, H30d1}, {IGNORE, IGNORE}},
    {{T45c, H30d1}, {IGNORE, IGNORE}}
};

static const TileName2x2 Grids_60a[] = {
    {{IGNORE, V60d1}, { IGNORE, V60a1}},
    {{IGNORE, T45d}, { IGNORE, V60a1}}
};
static const TileName2x2 Grids_60b[] = {
    {{IGNORE, V60c1}, { IGNORE,V60b1}},
    {{IGNORE, T45c}, { IGNORE,V60b1}}
};
static const TileName2x2 Grids_60c[] = {
    {{IGNORE, V60c1}, { IGNORE,V60b1}},
    {{IGNORE, V60c1}, { IGNORE,T45b}}
};
static const TileName2x2 Grids_60d[] = {
    {{IGNORE, V60d1}, { IGNORE, V60a1}},
    {{IGNORE, V60d1}, { IGNORE, T45a}}
};

static const PointUpdate Grid45a_2CUT =
    make_point_update(Grids_45a_2CUTS, 1, 1, T45a2CT);
static const PointUpdate Grid45b_2CUT =
    make_point_update(Grids_45b_2CUTS, 0, 1, T45b2CT);
static const PointUpdate Grid45c_2CUT =
    make_point_update(Grids_45c_2CUTS, 0, 0, T45c2CT);
static const PointUpdate Grid45d_2CUT =
    make_point_update(Grids_45d_2CUTS, 1, 0, T45d2CT);

static const PointUpdate Grid45a_bCUT =
    make_point_update(Grids_45a_bCUT, 1, 1, T45abCT);
static const PointUpdate Grid45a_dCUT =
    make_point_update(Grids_45a_dCUT, 1, 1, T45adCT);
static const PointUpdate Grid45b_aCUT =
    make_point_update(Grids_45b_aCUT, 0, 1, T45baCT);
static const PointUpdate Grid45b_cCUT =
    make_point_update(Grids_45b_cCUT, 0, 1, T45bcCT);
static const PointUpdate Grid45c_bCUT =
    make_point_update(Grids_45c_bCUT, 0, 0, T45cbCT);
static const PointUpdate Grid45c_dCUT =
    make_point_update(Grids_45c_dCUT, 0, 0, T45cdCT);
static const PointUpdate Grid45d_aCUT =
    make_point_update(Grids_45d_aCUT, 1, 0, T45daCT);
static const PointUpdate Grid45d_cCUT =
    make_point_update(Grids_45d_cCUT, 1, 0, T45dcCT);

static const PointUpdate Grid30a_CUT =
    make_point_update(Grids_30a, 1, 0, H30a1CT);
static const PointUpdate Grid30b_CUT =
    make_point_update(Grids_30b, 0, 0, H30b1CT);
static const PointUpdate Grid30c_CUT =
    make_point_update(Grids_30c, 0, 0, H30c1CT);
static const PointUpdate Grid30d_CUT =
    make_point_update(Grids_30d, 1, 0, H30d1CT);

static const PointUpdate Grid60a_CUT =
    make_point_update(Grids_60a, 1, 1, V60a1CT);
static const PointUpdate Grid60b_CUT =
    make_point_update(Grids_60b, 1, 1, V60b1CT);
static const PointUpdate Grid60c_CUT =
    make_point_update(Grids_60c, 1, 0, V60c1CT);
static const PointUpdate Grid60d_CUT =
    make_point_update(Grids_60d, 1, 0, V60d1CT);

static const PointUpdate pointUpdates[] = {
    Grid45a_2CUT, Grid45b_2CUT, Grid45c_2CUT, Grid45d_2CUT,

    Grid45a_bCUT, Grid45a_dCUT, Grid45b_aCUT, Grid45b_cCUT,
    Grid45c_bCUT, Grid45c_dCUT, Grid45d_aCUT, Grid45d_cCUT,

    Grid30a_CUT, Grid30b_CUT, Grid30c_CUT, Grid30d_CUT,
    Grid60a_CUT, Grid60b_CUT, Grid60c_CUT, Grid60d_CUT,
};

//
// Use the patterns to calc and modify the updates with mask,value and offsets
//
template <size_t SZ> void createUpdateInfos(UpdateInfo (&updateInfos)[SZ]) {
  LOG_INFO("====================== SMOOTH CREATE UPDATES");
  for (auto &u : updateInfos) {
    const unsigned char (*grid)[GRD_W] = u.pattern;
    int l_mask = 0;
    int l_value = 0;
    int l_xOff1 = -1;
    int l_yOff1 = -1;
    int l_xOff2 = -1;
    int l_yOff2 = -1;
    int s = (GRD_H * GRD_W) - 1;
    for (int r = 0; r < GRD_H; ++r) {
      for (int c = 0; c < GRD_W; ++c) {
        switch (grid[r][c]) {
        case X:
          l_mask |= 0 << s;
          l_value |= 0 << s;
          break;
        case B:
          l_mask |= 1 << s;
          l_value |= 0 << s;
          break;
        case S:
          l_mask |= 1 << s;
          l_value |= 1 << s;
          break;
        case N:
          l_mask |= 1 << s;
          l_value |= 1 << s;
          l_xOff1 = c;
          l_yOff1 = r;
          break;
        case M:
          l_mask |= 1 << s;
          l_value |= 0 << s;
          l_xOff2 = c;
          l_yOff2 = r;
          break;
        case O:
          l_mask |= 1 << s;
          l_value |= 0 << s;
          l_xOff1 = c;
          l_yOff1 = r;
          break;
        default:
          LOG_ABORT("Invalid tile: " << grid[r][c] << " at " << r << "," << c);
          break;
        }
        --s;
      }
    }
    if (l_xOff1 == -1) {
      LOG_ABORT("No tile position. " << u.t1 << "," << u.t2);
    }
    u.mask = l_mask;
    u.value = l_value;
    u.xoff1 = l_xOff1;
    u.yoff1 = l_yOff1;
    // Make P2 = P1 so don't need to check if 1 or 2 tiles being updated
    u.xoff2 = (l_xOff2 == -1) ? l_xOff1 : l_xOff2;
    u.yoff2 = (l_yOff2 == -1) ? l_yOff1 : l_yOff2;
    LOG_DEBUG("UPDATE: msk:" << std::hex << u.mask << " val:" << u.value
                             << std::dec << " of1: " << u.xoff1 << ","
                             << u.yoff1 << " of2: " << u.xoff2 << ","
                             << u.yoff2);
  }
}

void createUpdateInfos() {
  createUpdateInfos(updates);
  createUpdateInfos(cornerUpdates);
  createUpdateInfos(diagonalUpdates);
}

//////////////////////////////////////////////////

CaveSmoother::CaveSmoother(TileMap &tm, const CaveInfo &i)
    : mInfo(i), mTileMap(tm) {
  createUpdateInfos();
}

CaveSmoother::~CaveSmoother() {}

void CaveSmoother::smooth() {
  std::vector<std::vector<bool>> smoothedGrid(
      mInfo.mCaveHeight + GRD_H + 1,
      std::vector<bool>(mInfo.mCaveWidth + GRD_W + 1, false));

  if (mInfo.mSmoothing) {
    smoothEdges(smoothedGrid);

    if (mInfo.mSmoothCorners) {
      smoothCorners(smoothedGrid);
    }
    if (mInfo.mSmoothPoints) {
      smoothPoints();
    }
  } else {
    removeDiagonalGaps();
  }
}

/////////////////////////////////////////////////////////////////////////////

template <size_t SZ>
bool CaveSmoother::smoothTheGrid(UpdateInfo (&updateInfos)[SZ],
                                 std::vector<std::vector<int>> &inGrid,
                                 std::vector<std::vector<bool>> &smoothedGrid,
                                 bool updateInGrid) {
  bool changed = false;
  //
  // Smooth the grid
  //
  for (int y = 0; y < mInfo.mCaveHeight; y++) {
    for (int x = 0; x < mInfo.mCaveWidth; x++) {
      // Get the value of the 4x4 grid
      LOG_DEBUG("==MASK value " << x << "," << y);
      int value = 0;
      int shift = (GRD_H * GRD_W) - 1;
      for (int r = 0; r < GRD_H; ++r) {
        for (int c = 0; c < GRD_W; ++c) {
          if (inGrid[y + r][x + c] == SOLID) {
            value |= (1 << shift);
          }
          --shift;
        }
      }
      LOG_DEBUG("==FIND " << x << "," << y << " val:" << std::hex << value
                          << std::dec);

      // Find the matching update(s) for that value
      //
      int idx = 0;
      for (const auto &up : updateInfos) {
        LOG_DEBUG("  NEXT up:" << idx << " msk:" << std::hex << up.mask
                               << " val:" << up.value << " inVal:" << value
                               << " and:" << (value & up.mask) << std::dec);
        if ((value & up.mask) == up.value) {
          Vector2i pos1{x + up.xoff1, y + up.yoff1};
          Vector2i pos2{x + up.xoff2, y + up.yoff2};

          LOG_DEBUG("      FOUND1 up:" << idx << " p1:" << pos1.x << ","
                                       << pos1.y << " p2:" << pos2.x << ","
                                       << pos2.y);
          // Ensure not smoothed it already
          // - can check both pos since p2 == p1 if no 2nd tile
          // Never make a walkable cell solid; a two-tile slope is written
          // whole or not at all (cave_smoother_keep_open.md SK-01, SK-02).
          if ((smoothedGrid[pos1.y][pos1.x] == false) &&
              (smoothedGrid[pos2.y][pos2.x] == false) &&
              keepsWalkable(mTileMap, pos1.x - 1, pos1.y - 1, up.t1) &&
              (up.t2 == IGNORE ||
               keepsWalkable(mTileMap, pos2.x - 1, pos2.y - 1, up.t2)) &&
              // Diagonal-gap step (the only caller with updateInGrid): a
              // template tile drops the write (C-04), so do not record it as
              // opened - let the mirror pattern open the other wall instead
              // (client_template_tiles.md C-04a).
              (!updateInGrid ||
               Cave::getTile(mTileMap, pos1.x - 1, pos1.y - 1) <
                   CLIENT_TILE_BASE)) {
            LOG_DEBUG("         SMOOTH1 -> " << up.t1);
            // Smooth the first (N/O) tile
            // - Need to translate the grid pos back to cave pos
            Cave::setCell(mTileMap, pos1.x - 1, pos1.y - 1, up.t1);
            // Removing Diagonals needs to update the inGrid
            if (updateInGrid) {
              inGrid[pos1.y][pos1.x] = up.t1;
            }
            smoothedGrid[pos1.y][pos1.x] = true;
            changed = true;
            // Check if there is a second (M) tile
            if (up.t2 != IGNORE) {
              LOG_DEBUG("      FOUND2 " << pos2.x << "," << pos2.y);
              LOG_DEBUG("         SMOOTH2 -> " << up.t2);
              // Smooth the second (M) tile
              // - Need to translate the grid pos back to cave pos
              Cave::setCell(mTileMap, pos2.x - 1, pos2.y - 1, up.t2);
              // Removing Diagonals needs to update the inGrid
              if (updateInGrid) {
                inGrid[pos2.y][pos2.x] = up.t2;
              }
              smoothedGrid[pos2.y][pos2.x] = true;
            } else {
              LOG_DEBUG("  IGNORE TILE2: " << pos2.x << "," << pos2.y);
            }
            // Diagonal-gap step: one opening per window. `value` was read
            // before this write, so the C-04a mirror would still match and
            // open the other wall too (client_template_tiles.md C-04a).
            if (updateInGrid) {
              break;
            }
          } else {
            LOG_DEBUG("  IGNORE p1:" << smoothedGrid[pos1.y][pos1.x]
                                     << " p2:" << smoothedGrid[pos2.y][pos2.x]);
          }
        }
        ++idx;
      }
    }
  }
  return changed;
}

/////////////////////////////////////////////////////////////////////////////

//
// Copy the input, create a 4x4 grid value for each pos (bit set = wall)
// and find any matching update(s). For each match set the TileMapLayer
// cell(s) for the 1 or 2 tiles for each update.
//
void CaveSmoother::smoothEdges(std::vector<std::vector<bool>> &smoothedGrid) {
  //
  // NOTE: So we can do a 4x4 with the top and left edge being the border
  // we shift the maze 0,0 to 1,1. We also make it wider to allow the
  // right and bottom edges to be a border
  //
  LOG_INFO("====================== SMOOTH EDGES");
  //
  // Copy the current cave
  // NOTE: Translate the cave 0,0 => 1,1 of grids
  //
  std::vector<std::vector<int>> inGrid(
      mInfo.mCaveHeight + GRD_H + 1,
      std::vector<int>(mInfo.mCaveWidth + GRD_W + 1, SOLID));

  LOG_INFO("===== PRE SMOOTH MAP =====");
  for (int y = 0; y < mInfo.mCaveHeight; y++) {
    for (int x = 0; x < mInfo.mCaveWidth; x++) {
      inGrid[y + 1][x + 1] = Cave::isEmpty(mTileMap, x, y) ? FLOOR : SOLID;
      LOG_DEBUG_CONT((Cave::isEmpty(mTileMap, x, y) ? " " : "#"));
    }
    LOG_DEBUG("");
  }
  LOG_INFO("REMOVE DIAGONALS BEFORE SMOOTHING");
  smoothTheGrid(diagonalUpdates, inGrid, smoothedGrid, true);
  smoothTheGrid(updates, inGrid, smoothedGrid);
}

void CaveSmoother::smoothCorners(std::vector<std::vector<bool>> &smoothedGrid) {
  //
  // NOTE: So we can do a 4x4 with the top and left edge being the border
  // we shift the maze 0,0 to 1,1. We also make it wider to allow the
  // right and bottom edges to be a border
  //
  LOG_INFO("====================== SMOOTH CORNERS");
  //
  // Copy the current cave
  // NOTE: Translate the cave 0,0 => 1,1 of grids
  //
  std::vector<std::vector<int>> inGrid(
      mInfo.mCaveHeight + GRD_H + 1,
      std::vector<int>(mInfo.mCaveWidth + GRD_W + 1, SOLID));

  for (int y = 0; y < mInfo.mCaveHeight; y++) {
    for (int x = 0; x < mInfo.mCaveWidth; x++) {
      // Walls and End caps can make right angle corners we want to round
      // Thought I could do something clever with IGNORE vs FLOOR, but all
      // the smoothed tiles are treated as not set, hence I pass in the
      // smoothedGrid
      bool isWall = Cave::isWall(mTileMap, x, y) ||
                    isEndCap(Cave::getTile(mTileMap, x, y));
      inGrid[y + 1][x + 1] = isWall                          ? SOLID
                             : Cave::isFloor(mTileMap, x, y) ? FLOOR
                                                             : IGNORE;
    }
  }
  smoothTheGrid(cornerUpdates, inGrid, smoothedGrid);
  // Runs after, so it sees the DEND/CORNR tiles the pass just wrote (inGrid
  // was snapshotted before it, and matches on solid/blank only, so it cannot
  // express "neighbour is a rounded tile" itself).
  retargetEndCaps(mTileMap, mInfo.mCaveWidth, mInfo.mCaveHeight);
}

void CaveSmoother::smoothPoints() {
  LOG_INFO("====================== SMOOTH POINTS");
  auto tileMapCopy(mTileMap);
  std::vector<std::vector<bool>> smoothedGrid(
      mInfo.mCaveHeight + 2 + 1,
      std::vector<bool>(mInfo.mCaveWidth + 2 + 1, false));
  for (int y = 0; y < mInfo.mCaveHeight; y++) {
    for (int x = 0; x < mInfo.mCaveWidth; x++) {
      int idx = 0;
      for (const auto &up : pointUpdates) {
        for (int i = 0; i < up.numGrids; ++i) {
          if (smoothedGrid[y + up.yoff1][x + up.xoff1])
            continue;
          bool match = true;
          LOG_DEBUG("SPNT: " << x << "," << y << " up:" << up.xoff1 << ","
                             << up.yoff1 << " tile:" << up.tile1);
          const auto *grid = up.grids[i];
          for (int yo = 0; yo < 2 && match; ++yo) {
            for (int xo = 0; xo < 2 && match; ++xo) {
              TileName wantTile = grid[yo][xo];
              if (wantTile != IGNORE) {
                // Use the original grid to check for matches
                if (!Cave::isTile(tileMapCopy, x + xo, y + yo, wantTile)) {
                  match = false;
                } else {
                  LOG_DEBUG("...match off: " << xo << "," << yo);
                }
              }
            }
          }
          // SK-01: a CUT form never lands on a walkable cell.
          if (match &&
              keepsWalkable(mTileMap, x + up.xoff1, y + up.yoff1, up.tile1)) {
            LOG_DEBUG("...FULL MATCH set:" << x + 1 + up.xoff1 << ","
                                           << y + 1 + up.yoff1
                                           << " tile:" << up.tile1);
            Cave::setCell(mTileMap, x + up.xoff1, y + up.yoff1, up.tile1);
            smoothedGrid[y + up.yoff1][x + up.xoff1] = true;
            break;
          }
        }
      }
    }
  }
}

void CaveSmoother::removeDiagonalGaps() {
  std::vector<std::vector<bool>> smoothedGrid(
      mInfo.mCaveHeight + GRD_H + 1,
      std::vector<bool>(mInfo.mCaveWidth + GRD_W + 1, false));

  //
  // NOTE: So we can do a 4x4 with the top and left edge being the border
  // we shift the maze 0,0 to 1,1. We also make it wider to allow the
  // right and bottom edges to be a border
  //
  LOG_INFO("====================== REMOVE DIAGONAL GAPS");
  //
  // Copy the current cave
  // NOTE: Translate the cave 0,0 => 1,1 of grids
  //
  std::vector<std::vector<int>> inGrid(
      mInfo.mCaveHeight + GRD_H + 1,
      std::vector<int>(mInfo.mCaveWidth + GRD_W + 1, SOLID));

  for (int y = 0; y < mInfo.mCaveHeight; y++) {
    for (int x = 0; x < mInfo.mCaveWidth; x++) {
      inGrid[y + 1][x + 1] = Cave::isEmpty(mTileMap, x, y) ? FLOOR : SOLID;
    }
  }
  smoothTheGrid(diagonalUpdates, inGrid, smoothedGrid, true);
}

} // namespace Cave