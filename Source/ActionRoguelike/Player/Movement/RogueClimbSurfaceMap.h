// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "RogueClimbSurfaceMap.generated.h"

/*
 * The CLIMB SURFACE MAP - a small grid of the wall around the climber, MARCHED along the surface (Docs/climb/surface-warp.md).
 *
 * The climb's single description of the surface: the climb clips are authored against a FLAT wall, and the map records where
 * the REAL surface is over the whole reach area, every tick - so the pose can be warped onto it (a swinging hand follows a
 * cylinder instead of floating off it), the body's frame and move direction come from it, and every climb decision (grab,
 * stay, move, corner) reads it. It only DESCRIBES: each cell records its surface, whatever it leans (UpDot, bTouchable are
 * data); the owner decides what is climbable.
 *
 * Flat frame (world space): Origin = the capsule centre projected onto the plane; Right / Up span the plane (Up = gravity
 * flattened onto it, Right = the climber's right); Normal points out of the wall. A point of the clip's flat-wall pose is
 * (u, v) on the plane plus a height along Normal.
 *
 * Grid: (s, t) = DISTANCE ALONG THE SURFACE (cm). Seed cells are traced straight into the wall (the hand row, then the feet
 * row); every other cell is reached by stepping one cell spacing ALONG the surface from a neighbour (along the neighbour's
 * tangent, then down onto the surface along its normal) - so the grid wraps round a curve instead of missing it, and
 * neighbouring cells stay one spacing apart on the surface. Each cell stores its world surface point and normal. A march
 * stops only on GEOMETRY: a miss (a hole, past an edge), a turn sharper than MaxTurnPerCellDegrees (a corner - the corner
 * turn's ground), or a cell turned past side-on to the plane (the map is a height field over its frame). A STEP up to
 * StepMaxDepth (a riser, a ledge, a recess) is stepped over - up, across, down - and (s, t) carries on across it as the
 * distance on the faces either side (the riser itself isn't part of the surface); a deeper one stops the march.
 *
 * The warp reads the clip's flat (u, v) as (s, t): a hand 60 cm right of the body on the flat wall lands 60 cm round the
 * curve, at the clip's own clearance above the surface there. Directions carry over by the minimal rotation from the plane
 * normal to the local normal (TangentsAt) - Right becomes the surface's "right" there, Up its "up".
 */

/** What the map's trace callback reports (BuildFromSeedRows). */
struct FClimbSurfaceMapHit
{
	FVector Point = FVector::ZeroVector;
	FVector Normal = FVector::ZeroVector;
	// The owner's per-sample rule: something a hand or a foot may touch (not a ceiling). Recorded on the cell; only a SEED must
	// be touchable (it's the hold that decides the climb) - a march carries on over anything.
	bool bTouchable = false;
	// dot(normal, world up): the surface's lean, recorded on the cell for the owner to judge (walkable, wall, overhang).
	float UpDot = 0.0f;
};

/** The owner's line trace: true = a blocking hit that didn't start inside geometry. */
using FClimbSurfaceMapTraceFn = TFunctionRef<bool(const FVector& Start, const FVector& End, FClimbSurfaceMapHit& OutHit)>;

/** How to build the map (FClimbSurfaceMap::BuildFromSeedRows). */
struct FClimbSurfaceMapBuildSettings
{
	int32 Columns = 7;
	int32 Rows = 9;
	// Grid extent in (s, t): cm along the surface, measured on the flat plane's axes from the capsule centre.
	FVector2D Min = FVector2D(-70.0, -110.0);
	FVector2D Max = FVector2D(70.0, 90.0);
	// A seed trace runs along -Normal, from FrontReach in front of the plane to BackReach behind it.
	double FrontReach = 40.0;
	double BackReach = 80.0;
	// A step whose surface normal turns more than this from the cell it left is an edge or a corner: the march stops there.
	double MaxTurnPerCellDegrees = 50.0;
	// STEPS (cm off the surface; 0 = off): a riser, a ledge or a recess up to this deep is stepped over - when a step along the
	// surface fails (a riser in the way, or an edge with nothing under it), the march goes up this far (plus its lift), across
	// one step and down, and lands on a face up to this far in front of or behind the cell it left. A landing deeper than this
	// stops the march (the climb can't climb over it), even one the plain step reached.
	double StepMaxDepth = 0.0;
	// Every cell must face out of the wall at least this much (dot with the plane normal; 0 = up to side-on - the map is a
	// height field over its frame). A seed must face the climber (StartFacingDot), like every climb probe.
	double MinFacingDot = 0.0;
	double StartFacingDot = 0.3;
	// Published as FClimbSurfaceMap::SnapRadius (cm along the surface): see there.
	double SnapRadius = 24.0;
	// THE BODY BAND (cm along s from the capsule centre): the two seed rows - the RAILS, the hand row and the feet row - are
	// marched across the whole width; every other row only in the columns inside [BandMinS, BandMaxS] (where the body, its
	// strip and the stride's destination read between the rails). The rest of those rows is left unmarched (bSkipped).
	// The defaults = no band: every row across the whole width.
	double BandMinS = TNumericLimits<double>::Lowest();
	double BandMaxS = TNumericLimits<double>::Max();
};

/**
 * The TWO SEED ROWS of the staged build (BuildFromSeedRows), as heights along the plane's Up from Origin (cm).
 *  - The HAND row is traced first: no wall there = nothing to hold, and nothing is built. It is then marched over every cell it
 *    can reach, so one seed sets (s, t) across a continuous wall (no seam).
 *  - The FEET row is traced second (wall there = braced, none = hanging) and only fills what the hand march can't reach: the
 *    far side of a ledge or a gap between the hands and the feet.
 */
struct FClimbSurfaceMapSeedRows
{
	double HandHeight = 80.0;
	double FeetHeight = -90.0;
	// Each seed row is traced at the body's column first, then up to this many columns to either side (nearest first).
	int32 SideCells = 1;
	// THE LIP: no hold at HandHeight -> the hand seed steps down (half a row at a time) up to this far (cm) for the highest wall
	// below it - the hands hold the edge of a lip below their idle height (a hang at a ledge). 0 = only at HandHeight.
	double LipSearch = 0.0;
	// Stop after the hand row (stage 1): the cheap probe that decides a grab (entry, a corner turn's end pose).
	bool bHandRowOnly = false;
};

/**
 * One limb's REACH, as the mover component defines it - the single definition the reach leash, the pin placement and the
 * Climb Surface Warp rig node all use. Published per limb on FClimbLimbPin::Reach every tick.
 */
USTRUCT(BlueprintType)
struct FClimbLimbReach
{
	GENERATED_BODY()

	// How far the contact point may be from the limb's root (shoulder / hip) right now, in cm: the limb's span at its leash
	// angle (LimbLeashMaxMidAngle; a dead-hang hand: DeadHangLeashMaxMidAngle) - or, for a hold the clip itself placed
	// farther, that hold's own distance (up to the full reach).
	// 0 = unknown (no mesh yet): consumers skip their reach rule.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|LimbIK")
	float Limit = 0.0f;

	// The point that touches the surface (the palm socket / the ball), as an offset in ContactBone's local space. ContactBone =
	// the bone it hangs off (the hand / foot in a standard setup). Measure the limit to THIS point, not to the hand / foot bone.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|LimbIK")
	FName ContactBone = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|LimbIK")
	FVector ContactOffset = FVector::ZeroVector;
};

/** One sample of the map: the real surface at one (s, t) of the grid. */
USTRUCT(BlueprintType)
struct FClimbSurfaceMapCell
{
	GENERATED_BODY()

	// The march reached the surface here (whatever it leans - bTouchable / UpDot say). False = a hole, past an edge or a corner,
	// or a surface turned side-on to the frame - consumers fade their correction out there.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|SurfaceMap")
	bool bValid = false;

	// The surface point (world).
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|SurfaceMap")
	FVector Point = FVector::ZeroVector;

	// The surface normal there (world).
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|SurfaceMap")
	FVector Normal = FVector::ZeroVector;

	// Marched from the FEET seed (BuildFromSeedRows): the hand march couldn't reach this cell (it lies past a ledge or a gap),
	// so its (s, t) count from the feet seed instead. False for every cell the hands reached.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|SurfaceMap")
	bool bFromFeetSeed = false;

	// The owner's per-sample rule at this cell (FClimbSurfaceMapHit): a hand or a foot may touch it (not a ceiling).
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|SurfaceMap")
	bool bTouchable = false;

	// dot(normal, world up) here: +1 a floor, 0 a vertical wall, -1 a ceiling - the lean, for the owner to judge.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|SurfaceMap")
	float UpDot = 0.0f;

	// Never marched (bValid false): a row off the rails, outside the body band (FClimbSurfaceMapBuildSettings::BandMinS / MaxS)
	// - unknown, not a hole. Coverage counts it as surface next to a valid cell above or below it (IsCellSupported), so a hold
	// or a foot just off a rail keeps its full warp anywhere along the rail.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|SurfaceMap")
	bool bSkipped = false;
};

/** The map itself: a Columns x Rows grid over [Min, Max] in surface coordinates (s, t) (cm along the surface), world space. */
USTRUCT(BlueprintType)
struct FClimbSurfaceMap
{
	GENERATED_BODY()

	// Built this tick (climbing, or the grab probe off the wall - then often the hand row only). False = empty: nothing built, or
	// the last map dropped once the warp faded out after a mantle / corner turn / fall.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|SurfaceMap")
	bool bValid = false;

	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|SurfaceMap")
	FVector Origin = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|SurfaceMap")
	FVector Right = FVector::RightVector;

	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|SurfaceMap")
	FVector Up = FVector::UpVector;

	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|SurfaceMap")
	FVector Normal = FVector::ForwardVector;

	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|SurfaceMap")
	int32 Columns = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|SurfaceMap")
	int32 Rows = 0;

	// Grid extent in (s, t) (cm along the surface): column 0 sits at Min.X, the last column at Max.X; row 0 at Min.Y (lowest),
	// the last at Max.Y.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|SurfaceMap")
	FVector2D Min = FVector2D::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|SurfaceMap")
	FVector2D Max = FVector2D::ZeroVector;

	// SNAP: how far (cm, along the surface) a point with no surface under it may be moved onto nearby surface (FindSurface).
	// The warp fades out as that surface gets farther - full up to half of this, nothing at all of it - so a foot just past
	// the wall's edge still finds it, and one dangling over a void keeps the clip's (or the hang anim's) pose.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|SurfaceMap")
	float SnapRadius = 0.0f;

	// Row-major: Cells[Row * Columns + Column].
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|SurfaceMap")
	TArray<FClimbSurfaceMapCell> Cells;

	// The cell the march started from (an index into Cells); INDEX_NONE = no wall found to start from (every cell empty). In the
	// staged build (BuildFromSeedRows) this is the HAND seed.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|SurfaceMap")
	int32 StartCell = INDEX_NONE;

	// The staged build's seed rows (BuildFromSeedRows; INDEX_NONE otherwise). HandRow runs exactly through the hand height (the
	// grid shifts by up to half a cell for it); FeetRow is the row nearest the feet height, below the hands.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|SurfaceMap")
	int32 HandRow = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|SurfaceMap")
	int32 FeetRow = INDEX_NONE;

	// The cell the feet seed's trace found (an index into Cells); INDEX_NONE = no wall at the feet (the body hangs). The hand
	// march may have re-marched that cell since (a continuous wall): it is still where the feet seed hit, give or take.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|SurfaceMap")
	int32 FeetSeedCell = INDEX_NONE;

	// How far below the asked hand height the hand seed found its hold (cm; FClimbSurfaceMapSeedRows::LipSearch): 0 = at the
	// idle hands' height, more = the hands hold a lip below it.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|SurfaceMap")
	float HandRowDrop = 0.0f;

	// The body band's columns (BuildFromSeedRows, from FClimbSurfaceMapBuildSettings::BandMinS / MaxS): the rows off the rails
	// (HandRow, FeetRow) are marched only in [BandFirstColumn, BandLastColumn]. Every column without a band.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|SurfaceMap")
	int32 BandFirstColumn = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|SurfaceMap")
	int32 BandLastColumn = -1;

	/** Set up the frame and an empty (all-invalid) grid. Right = Normal x Up (the climber's right). */
	void Reset(const FVector& InOrigin, const FVector& InNormal, const FVector& InUp, int32 InColumns, int32 InRows,
		const FVector2D& InMin, const FVector2D& InMax);

	/**
	 * Replace the FLAT frame (Origin, Normal, Up, Right - what the clip's flat-wall pose is read in) and keep the cells as they
	 * are, (s, t) included. For a frame derived from this map after it was built (the climb frame): it differs from the build
	 * frame by a small turn, which moves (s, t) only to second order.
	 */
	void Rebase(const FVector& InOrigin, const FVector& InNormal, const FVector& InUp);

	/**
	 * Move the whole map rigidly - the frame and every cell: a point P goes to To + Rotation (P - From), a direction turns by
	 * Rotation; each cell's UpDot is measured again against WorldUp. (s, t) don't change. For a map HELD while the surface under
	 * it moves as one piece with the body (a creature's skin at rest: RefreshClimbSurface), instead of building it again.
	 */
	void ApplyRigidMotion(const FVector& From, const FVector& To, const FQuat& Rotation, const FVector& WorldUp);

	/**
	 * THE BUILD: reset, then MARCH the grid over the surface with the owner's line trace, from two seed rows
	 * (FClimbSurfaceMapSeedRows). The grid shifts by up to half a cell so a column runs through the body and a row through the
	 * hand height. Then:
	 *  1) HAND row: traced at the body's column (then +-1, ...) - a touchable surface facing the climber - and marched sideways.
	 *     No hold there: lower, up to Seeds.LipSearch (a lip below the idle hands). None = an empty map (StartCell INDEX_NONE).
	 *     Seeds.bHandRowOnly stops here.
	 *  2) FEET row: traced the same way at the row nearest the feet, marched sideways - then set aside.
	 *  3) The hand row floods the grid: every column up and down from it (through the middle and the feet row, to the bottom),
	 *     then the sideways fill. The feet row's cells come back only where the flood didn't reach, and flood into cells still
	 *     empty from there (never into the hands' cells), then their own sideways fill.
	 * THE BODY BAND (Settings.BandMinS / MaxS): the floods' columns run only inside it, and the sideways fill fills the rows off
	 * the rails only inside it - the hand and feet rows (the rails) still span the whole width (the sideways fill carries the
	 * feet row out from the band's hand-owned cells). The cells left out are marked bSkipped.
	 * A march steps over one empty cell (a small hole) and stops at the second, at an edge, at a turn sharper than
	 * MaxTurnPerCellDegrees, or at a cell turned side-on. Cost: ~2 traces per cell, plus the feet row again where the hands reach it.
	 */
	void BuildFromSeedRows(const FVector& InOrigin, const FVector& InNormal, const FVector& InUp,
		const FClimbSurfaceMapBuildSettings& Settings, const FClimbSurfaceMapSeedRows& Seeds, FClimbSurfaceMapTraceFn Trace);

	/**
	 * How many cells of the hand row within HalfWidth of the body's column (s = 0) are touchable surface - the hand purchase.
	 * Their average point and normal come out too (zero count = untouched).
	 */
	int32 CountHandRowCells(double HalfWidth, FVector* OutAveragePoint = nullptr, FVector* OutAverageNormal = nullptr) const;

	/** Surface coordinates (s, t) of a cell. */
	FVector2D CellUV(int32 Column, int32 Row) const;

	/** Cell spacing in (s, t) (cm). */
	FVector2D Spacing() const;

	/** FLAT-plane coordinates (u, v) of a world point - for the clip's flat-wall pose, whose (u, v) the warp reads as (s, t). */
	FVector2D ToUV(const FVector& World) const;

	/**
	 * Surface coordinates (s, t) of the surface point nearest World (a point on or near the real surface - a pin): the
	 * nearest valid cell, refined on the local tangent plane. False when the map has no valid cell.
	 */
	bool Locate(const FVector& World, FVector2D& OutUV) const;

	/** Signed height of a world point above the flat plane (cm, along Normal). */
	double HeightAbovePlane(const FVector& World) const { return FVector::DotProduct(World - Origin, Normal); }

	/** The world point at flat-plane coordinates (u, v), Height along Normal (negative = behind the plane). */
	FVector PlanePoint(const FVector2D& UV, double Height = 0.0) const { return Origin + Right * UV.X + Up * UV.Y + Normal * Height; }

	/** The surface point recorded for a cell (meaningless for an invalid cell). */
	FVector CellSurfacePoint(int32 Column, int32 Row) const { return Cell(Column, Row).Point; }

	const FClimbSurfaceMapCell& Cell(int32 Column, int32 Row) const { return Cells[Row * Columns + Column]; }
	FClimbSurfaceMapCell& Cell(int32 Column, int32 Row) { return Cells[Row * Columns + Column]; }

	/** The surface's "right" and "up" where its normal is SurfaceNormal: Right / Up turned by the minimal rotation Normal -> it. */
	void TangentsAt(const FVector& SurfaceNormal, FVector& OutRight, FVector& OutUp) const;

	/**
	 * The surface at (s, t): bilinear over the four surrounding cells. A missing corner (a hole) is extended from the valid
	 * ones along their tangents, so a point next to a hole stays where it belongs. Outside the grid it carries on along the
	 * edge's tangent (flat past the edge). False only with no valid corner.
	 * OutCoverage = how much real surface is around (bilinear over the corners' support - IsCellSupported): 1 on the surface
	 * and over a one-cell hole, falling to 0 one cell past the last valid cell. ON the surface = coverage >= 0.5, i.e. the
	 * wall's edge is taken halfway between the last valid cell and the first empty one (IsOnSurface).
	 */
	bool Sample(const FVector2D& UV, FVector& OutPoint, FVector& OutNormal, double* OutCoverage = nullptr) const;

	/** Coverage >= 0.5 at (s, t) (see Sample): the point is on the wall, not past its edge or over a hole bigger than a cell. */
	bool IsOnSurface(const FVector2D& UV) const;

	/**
	 * The surface's normal at (s, t) from its SHAPE: the cross product of the map's points one cell above / below and one cell
	 * to either side - not the normal of the triangle the trace hit. A faceted mesh (a 32-sided cylinder) reports one flat
	 * face's normal per trace, so a normal read under a point stays put across a facet and jumps at its edge; the points slide
	 * continuously over the facets, so this turns smoothly (on a circle the chord's perpendicular is the true radial direction),
	 * and on a flat wall it is the face's normal. Averages the surface over about a cell. A STEP between the neighbours (a riser
	 * the march stepped over: StepBetween) is taken out of the chords - two parallel faces, no turn. False without the
	 * neighbours' points.
	 */
	bool SampleShapeNormal(const FVector2D& UV, FVector& OutNormal) const;

	/**
	 * The surface spot for (s, t): (s, t) itself when it's on the surface (OutDistance 0); otherwise the nearest on-surface
	 * spot within SnapRadius (a ring of directions, then refined) and its distance. False when there's none - over a void.
	 */
	bool FindSurface(const FVector2D& UV, FVector2D& OutUV, double& OutDistance) const;

	/** How much of the warp a point gets whose surface is Distance away (FindSurface): 1 up to SnapRadius / 2, 0 at SnapRadius. */
	double SnapWeight(double Distance) const;

	/**
	 * THE WARP: a point of the flat-wall pose, moved onto the real surface. Its flat (u, v) becomes (s, t) - the same
	 * distances, measured along the surface - and its height above the plane (the clip's clearance) is kept, measured from
	 * the surface there along its normal. OutRotation turns the plane normal into the local normal: apply it to the point's
	 * orientation (a hand lies flat on the curve).
	 * WarpPoint SNAPS and FADES (FindSurface, SnapWeight): a point past the wall's edge moves onto the surface it finds within
	 * SnapRadius, and the result blends back toward Flat as that surface gets farther - OutSurfaceWeight is the blend (1 =
	 * fully warped). False over a void (no surface within SnapRadius): leave the point as it is.
	 * WarpPointAt is the raw lookup at (s, t): no snap, no fade; false only with no valid corner around.
	 */
	bool WarpPoint(const FVector& Flat, FVector& OutWarped, FQuat& OutRotation, double* OutSurfaceWeight = nullptr) const;
	bool WarpPointAt(const FVector2D& UV, double Height, FVector& OutWarped, FQuat& OutRotation, double* OutCoverage = nullptr) const;

	/**
	 * WarpPoint, kept within reach of Root (a shoulder or hip): after the snap, if the warped point is farther than MaxReach
	 * from Root, it moves to the NEAREST on-surface spot (a ring of directions in (s, t)) that is in reach - so a wide reach
	 * on a convex wall comes in sideways, keeping its height. OutReachLimited = it had to move. If nothing in reach
	 * qualifies, the snapped spot is used (the limb then straightens toward it). Fades like WarpPoint; false over a void.
	 * Callers pass MaxReach >= Flat's own distance, so the fade toward Flat stays in reach too.
	 */
	bool WarpPointWithinReach(const FVector& Flat, const FVector& Root, double MaxReach, FVector& OutWarped, FQuat& OutRotation,
		bool* OutReachLimited = nullptr, double* OutSurfaceWeight = nullptr) const;

	/**
	 * REACH SEARCHES. A spot = WarpPointAt(UV, Height): the surface at (s, t), then Height out along ITS normal. It qualifies
	 * when it's ON the surface (IsOnSurface) and within MaxReach of Root. Both return the qualifying (s, t) nearest StartUV
	 * (StartUV itself if it qualifies), searched out to MaxDistance along the surface; false if none.
	 *  - FindNearestInReach: any direction (a ring of 16 starting toward the root, then the best one refined).
	 *  - FindAlongLineInReach: only along the line through StartUV in Direction, either way (the shorter one wins).
	 */
	bool FindNearestInReach(const FVector2D& StartUV, double Height, const FVector& Root, double MaxReach, double MaxDistance,
		FVector2D& OutUV) const;
	bool FindAlongLineInReach(const FVector2D& StartUV, const FVector2D& Direction, double Height, const FVector& Root,
		double MaxReach, double MaxDistance, FVector2D& OutUV) const;

	/** A copy with the frame, points and normals moved by Transform (e.g. world -> a rig's component space). Uniform scale assumed. */
	FClimbSurfaceMap Transformed(const FTransform& Transform) const;

	/**
	 * THE STEP between two surface points (cm, signed: + B stands out in front of A, - it sits back): how far B lies off A's
	 * surface beyond what a bend between their normals explains. Measured along the mean of the two normals: a curve's chord is
	 * square to it (0 on a circle, however tight), a crease or a facet edge between them is allowed |B - A| sin(half the turn),
	 * and two parallel faces at different depths - a riser between them - give the riser's height. 0 = no step.
	 */
	static double StepBetween(const FVector& PointA, const FVector& NormalA, const FVector& PointB, const FVector& NormalB);

private:
	/**
	 * One march step: from a cell, Length along the surface in Direction - along it (MarchAlongSurface), else over a step
	 * (StepOver, Settings.StepMaxDepth).
	 */
	bool MarchStep(const FClimbSurfaceMapCell& From, const FVector& Direction, double Length,
		const FClimbSurfaceMapBuildSettings& Settings, FClimbSurfaceMapTraceFn Trace, FClimbSurfaceMapCell& OutCell) const;

	/**
	 * Length along the surface in Direction (turned onto its tangent plane). Steps along the tangent at a small lift; if the
	 * surface rises into the way (a concave curve, a bump) it climbs onto it and carries on with what's left; then traces down
	 * onto the surface, and pulls a convex step's chord back to Length - unless the landing is a step down (a recess, the far
	 * side of a block: StepBetween), which keeps its spot; one deeper than Settings.StepMaxDepth fails. Fails at a hole or an
	 * edge, on a non-wall, or past the turn limit.
	 */
	bool MarchAlongSurface(const FClimbSurfaceMapCell& From, const FVector& Direction, double Length,
		const FClimbSurfaceMapBuildSettings& Settings, FClimbSurfaceMapTraceFn Trace, FClimbSurfaceMapCell& OutCell) const;

	/**
	 * Over a STEP (Settings.StepMaxDepth > 0): up off the cell to StepMaxDepth + the lift (clear overhead), across Length
	 * (clear: a riser no taller than StepMaxDepth passes under), then down to StepMaxDepth below the cell's level. Lands on a
	 * face that faces out like any cell and turns no more than the turn limit from the cell it left. A riser taller than the
	 * depth blocks the way across (a corner, or the dead band), nothing within the depth below misses (an edge).
	 */
	bool StepOver(const FClimbSurfaceMapCell& From, const FVector& Direction, double Length,
		const FClimbSurfaceMapBuildSettings& Settings, FClimbSurfaceMapTraceFn Trace, FClimbSurfaceMapCell& OutCell) const;

	/** One step from cell (Column, Row) toward (Column + DC * Span, Row + DR * Span), DC / DR = -1, 0 or 1. */
	bool StepFromCell(int32 Column, int32 Row, int32 DC, int32 DR, int32 Span, const FClimbSurfaceMapBuildSettings& Settings,
		FClimbSurfaceMapTraceFn Trace, FClimbSurfaceMapCell& OutCell) const;

	/**
	 * March from (Column, Row) in (DC, DR) to the grid's edge: steps over one empty cell, stops at the second. Each cell it lands
	 * gets bFromFeetSeed. bOnlyIntoEmpty = stop at the first cell that is already filled (the feet flood meeting the hands').
	 */
	void MarchLine(int32 Column, int32 Row, int32 DC, int32 DR, const FClimbSurfaceMapBuildSettings& Settings,
		FClimbSurfaceMapTraceFn Trace, bool bFromFeetSeed = false, bool bOnlyIntoEmpty = false);

	/**
	 * The sideways fill: an empty cell next to a filled one (a column whose seed-row cell is a hole, or one cut short) is stepped
	 * into from it - a sweep each way, so a filled cell feeds the next. Only from cells whose bFromFeetSeed matches.
	 */
	void FillSideways(const FClimbSurfaceMapBuildSettings& Settings, FClimbSurfaceMapTraceFn Trace, bool bFromFeetSeed = false);

	/** A seed trace at cell Index: straight into the wall at its plane spot; counts on a touchable surface facing the climber. */
	bool TraceStartCell(int32 Index, const FClimbSurfaceMapBuildSettings& Settings, FClimbSurfaceMapTraceFn Trace);

	/**
	 * A cell counts as surface for coverage: valid, or a ONE-cell hole - empty with valid cells on both sides along its row or
	 * its column (the march steps over exactly these) - so a hand crossing a small gap isn't faded; or a SKIPPED cell (outside
	 * the body band) with a valid cell directly above or below it - a point just off a rail keeps its coverage.
	 */
	bool IsCellSupported(int32 Column, int32 Row) const;

	/** The build marches this cell: on a rail (HandRow / FeetRow), or inside the body band's columns. */
	bool IsMarchedCell(int32 Column, int32 Row) const
	{
		return Row == HandRow || Row == FeetRow || (Column >= BandFirstColumn && Column <= BandLastColumn);
	}

	/** The snap + fade + (optional) reach rule behind WarpPoint / WarpPointWithinReach. Root null = no reach rule. */
	bool WarpSnapped(const FVector& Flat, const FVector* Root, double MaxReach, FVector& OutWarped, FQuat& OutRotation,
		bool* OutReachLimited, double* OutSurfaceWeight) const;
};
