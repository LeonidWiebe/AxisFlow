// Unit tests for AxisFlowSolver -- the pure math layer.
// No Qt, no Coin, no FreeCAD runtime: links only against FreeCAD's Base
// (Vector3d / Matrix4D). Fast, deterministic, headless.

#include <gtest/gtest.h>
#include <cmath>

#include "AxisFlowSolver.h"

using namespace AxisFlowGui;

namespace {
constexpr double kEps = 1e-9;

// Base::Vector3d has an *explicit* constructor, so a braced {x,y,z} cannot be
// used for copy-list-initialization of a function argument. Small helper.
Base::Vector3d V(double x, double y, double z) { return Base::Vector3d(x, y, z); }

void expectVec(const Base::Vector3d& got, double x, double y, double z, double eps = kEps)
{
    EXPECT_NEAR(got.x, x, eps);
    EXPECT_NEAR(got.y, y, eps);
    EXPECT_NEAR(got.z, z, eps);
}
} // namespace

// ---- defaults -------------------------------------------------------------

TEST(Solver, DefaultsAreWorldAligned)
{
    AxisFlowSolver s;
    EXPECT_EQ(s.getMode(), CompassMode::Rectangular);
    EXPECT_EQ(s.lockMask(), 0u);
    expectVec(s.getOrigin(), 0, 0, 0);
    expectVec(s.getPlaneU(), 1, 0, 0);
    expectVec(s.getPlaneV(), 0, 1, 0);
    expectVec(s.getPlaneNormal(), 0, 0, 1);
}

TEST(Solver, NoLockNoOverridePassesRawThrough)
{
    AxisFlowSolver s;
    s.setRawPoint(V(3, 4, 5));
    expectVec(s.getSolvedPoint(), 3, 4, 5);
    expectVec(s.getLocalOffset(), 3, 4, 5);
}

// ---- field locks ----------------------------------------------------------
// A lock FREEZES one field at a value; the free fields keep following the
// cursor. "Movement along X only" is the composition of two locks (Y and Z
// frozen at 0) -- that is what SmartLock sets.

TEST(Solver, FrozenFieldHoldsItsValueOthersFollow)
{
    AxisFlowSolver s;
    s.setRawPoint(V(3, 4, 5));
    s.lockValueX(3.0);                  // freeze X at its current value
    EXPECT_EQ(s.lockMask(), unsigned(LockBitX));
    s.setRawPoint(V(7, 8, 9));          // cursor moved
    expectVec(s.getSolvedPoint(), 3, 8, 9);
}

TEST(Solver, SmartLockPairConstrainsMovementToTheAxis)
{
    AxisFlowSolver s;
    s.lockValueY(0.0);                  // SmartLock along X: Y and Z frozen at 0
    s.lockValueZ(0.0);
    s.setRawPoint(V(3, 4, 5));
    expectVec(s.getSolvedPoint(), 3, 0, 0);
    s.setRawPoint(V(-6, 1, 2));
    expectVec(s.getSolvedPoint(), -6, 0, 0);
}

TEST(Solver, TypedValueDropsTheLockFlagButKeepsTheFieldFixed)
{
    AxisFlowSolver s;
    s.lockValueX(3.0);
    EXPECT_EQ(s.lockMask(), unsigned(LockBitX));
    s.setValueX(10.0);                  // typing replaces the lock flavour
    EXPECT_EQ(s.lockMask(), 0u);
    EXPECT_TRUE(s.hasValueX());
    s.setRawPoint(V(1, 2, 3));
    expectVec(s.getSolvedPoint(), 10, 2, 3);
}

TEST(Solver, LockIsRelativeToOrigin)
{
    AxisFlowSolver s;
    s.setOrigin(V(1, 1, 1));
    s.setRawPoint(V(4, 5, 6));          // offset (3,4,5)
    s.lockValueY(0.0);                  // constrain to the compass X axis
    s.lockValueZ(0.0);
    expectVec(s.getSolvedPoint(), 4, 1, 1);   // origin + 3*u
}

TEST(Solver, LockZPinsTheSnappedPointHeight)
{
    // An object snap replaces the cursor as the point being placed; a Z lock
    // then pins its height in COMPASS space (the snapped x/y stay live).
    AxisFlowSolver s;
    s.setRawPoint(V(0, 0, 0));
    s.lockValueZ(0.0);                  // keep the point on the compass plane
    s.setSnapPoint(V(30, 40, 7));
    expectVec(s.getSolvedPoint(), 30, 40, 0);
}

// ---- keyboard overrides ---------------------------------------------------

TEST(Solver, OverrideXForcesComponentOthersFollowCursor)
{
    AxisFlowSolver s;
    s.setRawPoint(V(3, 4, 5));
    s.setValueX(10.0);
    EXPECT_TRUE(s.hasValueX());
    EXPECT_FALSE(s.hasValueY());
    expectVec(s.getSolvedPoint(), 10, 4, 5);
}

TEST(Solver, ClearingOneOverrideLeavesOthers)
{
    AxisFlowSolver s;
    s.setRawPoint(V(3, 4, 5));
    s.setValueX(10.0);
    s.setValueY(20.0);
    s.clearValueX();
    EXPECT_FALSE(s.hasValueX());
    EXPECT_TRUE(s.hasValueY());
    expectVec(s.getSolvedPoint(), 3, 20, 5);
}

TEST(Solver, ClearKeyValuesReleasesEverything)
{
    AxisFlowSolver s;
    s.setRawPoint(V(3, 4, 5));
    s.setValueX(10.0);
    s.setValueZ(30.0);
    s.clearKeyValues();
    EXPECT_FALSE(s.hasValueX());
    EXPECT_FALSE(s.hasValueZ());
    expectVec(s.getSolvedPoint(), 3, 4, 5);
}

// ---- override value getters ----------------------------------------------

TEST(Solver, ValueGettersReflectSetAndClear)
{
    AxisFlowSolver s;
    EXPECT_FALSE(s.hasValueX());
    EXPECT_TRUE(std::isnan(s.getValueX()));

    s.setValueX(7.5);
    EXPECT_TRUE(s.hasValueX());
    EXPECT_DOUBLE_EQ(s.getValueX(), 7.5);

    s.setValueX(-2.25);                 // a signed override round-trips
    EXPECT_DOUBLE_EQ(s.getValueX(), -2.25);

    s.clearValueX();
    EXPECT_FALSE(s.hasValueX());
    EXPECT_TRUE(std::isnan(s.getValueX()));
}

// ---- nearest axis ---------------------------------------------------------

TEST(Solver, NearestAxisPicksTheLeaningDirection)
{
    AxisFlowSolver s;
    s.setRawPoint(V(10, 1, 0));
    EXPECT_EQ(s.nearestAxis(), AxisLock::X);
    s.setRawPoint(V(1, 10, 0));
    EXPECT_EQ(s.nearestAxis(), AxisLock::Y);
}

// ---- rotated working plane (exercises the world<->local transform) --------

TEST(Solver, RotatedPlaneBasisIsReported)
{
    AxisFlowSolver s;
    s.setPlane(V(0, 1, 0), V(-1, 0, 0), V(0, 0, 1));   // 90 deg about Z
    expectVec(s.getPlaneU(), 0, 1, 0);
    expectVec(s.getPlaneV(), -1, 0, 0);
    expectVec(s.getPlaneNormal(), 0, 0, 1);
}

TEST(Solver, LockOnRotatedPlaneProjectsOntoWorldAxis)
{
    AxisFlowSolver s;
    s.setPlane(V(0, 1, 0), V(-1, 0, 0), V(0, 0, 1));   // compass u == world +Y
    s.setRawPoint(V(3, 4, 5));
    s.lockValueY(0.0);                  // constrain movement to compass u
    s.lockValueZ(0.0);
    // offset . u = (3,4,5).(0,1,0) = 4 -> 4*u = (0,4,0)
    expectVec(s.getSolvedPoint(), 0, 4, 0);
}

TEST(Solver, PlaneBasisStaysOrthonormal)
{
    AxisFlowSolver s;
    s.setPlane(V(0, 1, 0), V(-1, 0, 0), V(0, 0, 1));
    const Base::Vector3d u = s.getPlaneU(), v = s.getPlaneV(), n = s.getPlaneNormal();
    EXPECT_NEAR(u.Length(), 1.0, kEps);
    EXPECT_NEAR(v.Length(), 1.0, kEps);
    EXPECT_NEAR(n.Length(), 1.0, kEps);
    EXPECT_NEAR(u.Dot(v), 0.0, kEps);
    EXPECT_NEAR(u.Dot(n), 0.0, kEps);
    EXPECT_NEAR(v.Dot(n), 0.0, kEps);
}

// ---- polar ----------------------------------------------------------------

TEST(Solver, PolarDistanceAndAngle)
{
    AxisFlowSolver s;
    s.setMode(CompassMode::Polar);
    s.setRawPoint(V(3, 4, 0));                          // on the XY plane
    EXPECT_NEAR(s.getDistance(), 5.0, 1e-6);
    EXPECT_NEAR(s.getAngleDeg(), 53.13010235, 1e-4);
}

// Polar locks: freezing the angle constrains the point to a ray (the distance
// stays live from the cursor); freezing the distance fixes the length (the
// angle stays live). Both fall out of the unified fixed-slot model, closing
// the former "polar branch ignores the lock" limitation (roadmap item 9).
TEST(Solver, PolarAngleLockConstrainsToRay)
{
    AxisFlowSolver s;
    s.setMode(CompassMode::Polar);
    s.setRawPoint(V(3, 4, 0));          // dist 5, angle ~53 deg
    s.lockValueAngle(0.0);              // SmartLock-style: onto the +X ray
    expectVec(s.getSolvedPoint(), 5, 0, 0);
}

TEST(Solver, PolarDistanceLockFixesTheLength)
{
    AxisFlowSolver s;
    s.setMode(CompassMode::Polar);
    s.setRawPoint(V(3, 4, 0));          // direction 3-4-5
    s.lockValueDist(10.0);
    expectVec(s.getSolvedPoint(), 6, 8, 0);
}

// The lock flavour matters for indexing: a lock keeps distance indexing alive
// (SmartLock along an axis should still snap lengths on it), while a typed
// value suppresses the candidate (the entry already pins the point).
TEST(Solver, DistanceIndexingSurvivesLocksButNotTypedEntry)
{
    AxisFlowSolver s;
    s.setUseDistanceIndexing(true);
    s.setIndexTolerancePx(8);
    s.setViewScale(1.0);                // 1 world unit per pixel
    s.setIndexedDistance(5.0);

    s.setRawPoint(V(4.8, 0.3, 0));      // length ~4.81, within tolerance
    EXPECT_TRUE(s.indexing().distanceActive);

    s.lockValueY(0.0);                  // SmartLock pair: locks do not suppress
    s.lockValueZ(0.0);
    EXPECT_TRUE(s.indexing().distanceActive);
    expectVec(s.getSolvedPoint(), 5, 0, 0);   // snapped onto the axis at D=5

    s.setValueX(4.8);                   // a typed entry does suppress
    EXPECT_FALSE(s.indexing().distanceActive);
}

// A non-zero freeze is NOT the SmartLock case above: scaling to the indexed
// length would move the coordinate the lock holds, so distance indexing has to
// stand down instead of dragging the point off the locked line.
TEST(Solver, FrozenXSurvivesDistanceIndexing)
{
    AxisFlowSolver s;
    s.setUseDistanceIndexing(true);
    s.setIndexTolerancePx(8);
    s.setViewScale(1.0);
    s.setIndexedDistance(50.0);

    s.setRawPoint(V(50, 0.5, 0));       // length ~50.0025, within tolerance
    s.lockValueX(50.0);
    const IndexingResult r = s.indexing();
    EXPECT_FALSE(r.distanceActive);
    expectVec(s.getSolvedPoint(), 50, 0.5, 0);
}

TEST(Solver, FrozenYSurvivesDistanceIndexing)
{
    AxisFlowSolver s;
    s.setUseDistanceIndexing(true);
    s.setIndexTolerancePx(8);
    s.setViewScale(1.0);
    s.setIndexedDistance(50.0);

    s.setRawPoint(V(0.5, 50, 0));
    s.lockValueY(50.0);
    EXPECT_FALSE(s.indexing().distanceActive);
    expectVec(s.getSolvedPoint(), 0.5, 50, 0);
}

// The polar distance field shows the in-plane length, the same one a LockD
// freezes. getDistance() includes the out-of-plane component and therefore
// disagreed with the lock whenever the point left the compass plane (an object
// snap off the plane, or a locked Z).
TEST(Solver, PlaneDistanceIgnoresTheOutOfPlaneComponent)
{
    AxisFlowSolver s;
    s.setRawPoint(V(3, 4, 12));          // 3-4-12: 3-D length 13, in-plane 5
    EXPECT_NEAR(s.getDistance(), 13.0, 1e-9);
    EXPECT_NEAR(s.getPlaneDistance(), 5.0, 1e-9);
}

TEST(Solver, PlaneDistanceIsTheLengthTheLockFreezes)
{
    // LockD captures the SOLVED in-plane length (AxisFlowService::setSlotLock
    // does the same: hypot of the indexing result), and the field then shows
    // that number because it is held. So the invariant worth pinning is that a
    // polar solve builds the point from the in-plane length, not from the 3-D
    // one -- with a Z above the plane the angle must stay the cursor's.
    AxisFlowSolver s;
    s.setMode(CompassMode::Polar);
    s.setRawPoint(V(3, 4, 12));          // in-plane 3-4 (dist 5), 12 above it
    const Base::Vector3d p = s.getSolvedPoint();
    EXPECT_NEAR(std::sqrt(p.x*p.x + p.y*p.y), 5.0, 1e-9);
    EXPECT_NEAR(p.z, 12.0, 1e-9);

    s.lockValueDist(10.0);               // freeze the in-plane length
    const Base::Vector3d q = s.getSolvedPoint();
    EXPECT_NEAR(std::sqrt(q.x*q.x + q.y*q.y), 10.0, 1e-9);
    EXPECT_NEAR(std::atan2(q.y, q.x), std::atan2(4.0, 3.0), 1e-9);
    EXPECT_NEAR(q.z, 12.0, 1e-9);        // the out-of-plane part is carried over
    // The field reads planeDistance(), which is the length the lock holds.
    // getDistance() reports the RAW offset's 3-D length and does not follow the
    // lock -- which is exactly why the panel must not use it.
    EXPECT_NEAR(s.getPlaneDistance(), 10.0, 1e-9);
    EXPECT_NEAR(s.getDistance(), 13.0, 1e-9);   // raw 3-4-12, lock not applied
}

TEST(Solver, PolarDistanceLockSurvivesDistanceIndexing)
{
    AxisFlowSolver s;
    s.setMode(CompassMode::Polar);
    s.setUseDistanceIndexing(true);
    s.setIndexTolerancePx(8);
    s.setViewScale(1.0);
    s.setIndexedDistance(50.5);         // close enough to snap 50 -> 50.5

    s.setRawPoint(V(50, 0.5, 0));
    s.lockValueDist(50.0);
    EXPECT_FALSE(s.indexing().distanceActive);
    EXPECT_NEAR(s.getSolvedPoint().Length(), 50.0, 1e-9);
}

TEST(Solver, PolarAngleLockLeavesDistanceIndexingAlone)
{
    // Scaling keeps the direction, so fixing the angle costs nothing.
    AxisFlowSolver s;
    s.setMode(CompassMode::Polar);
    s.setUseDistanceIndexing(true);
    s.setIndexTolerancePx(8);
    s.setViewScale(1.0);
    s.setIndexedDistance(55.0);

    s.setRawPoint(V(30, 40, 0));        // 3-4-5: distance 50, angle ~53 deg
    s.lockValueAngle(0.0);              // onto the +X ray
    EXPECT_TRUE(s.indexing().distanceActive);
    expectVec(s.getSolvedPoint(), 55, 0, 0);
}

// ---- typed values vs locks (the panel's two cancel layers) ----------------

TEST(Solver, TypedMaskReportsTypedSlotsOnly)
{
    AxisFlowSolver s;
    EXPECT_EQ(s.typedMask(), 0u);
    EXPECT_FALSE(s.typedEntryActive());

    s.setValueX(150.0);                 // typed
    s.lockValueY(0.0);                  // lock
    EXPECT_EQ(s.typedMask(), unsigned(LockBitX));
    EXPECT_TRUE(s.typedEntryActive());

    s.setValueY(5.0);                   // typing over a lock clears its bit
    EXPECT_TRUE((s.typedMask() & LockBitY) != 0);
    EXPECT_TRUE((s.lockMask() & LockBitY) == 0);
}

TEST(Solver, ClearTypedValuesKeepsTheLocks)
{
    AxisFlowSolver s;
    s.setValueX(150.0);                 // typed
    s.lockValueY(0.0);                  // lock
    s.lockValueZ(0.0);
    s.clearTypedValues();

    EXPECT_FALSE(s.hasValueX());        // the typed value is gone
    EXPECT_TRUE(s.hasValueY());         // the locks survive
    EXPECT_TRUE(s.hasValueZ());
    EXPECT_TRUE((s.lockMask() & LockBitY) != 0);
    EXPECT_TRUE((s.lockMask() & LockBitZ) != 0);
    EXPECT_EQ(s.typedMask(), 0u);
    // clearKeyValues() is still the "everything" version.
    s.clearKeyValues();
    EXPECT_FALSE(s.hasValueY());
    EXPECT_EQ(s.lockMask(), 0u);
}

// ---- SmartLock must not overwrite what was typed ---------------------------
// smartLockToggle() freezes the two "other" fields at 0, but only the free
// ones: a typed value already pins its field, and overwriting it with 0 threw
// the entry away. The decision lives here rather than in the service so it can
// be tested without the parameter tree.

TEST(Solver, LockZeroIfFreeLeavesATypedValueAlone)
{
    AxisFlowSolver s;
    s.setValueX(150.0);                 // typed X
    s.setRawPoint(V(150, 3, 0));        // cursor leaning towards X
    EXPECT_FALSE(s.lockZeroIfFree(LockBitX));   // refused: X is taken
    EXPECT_DOUBLE_EQ(s.getValueX(), 150.0);
    EXPECT_TRUE((s.lockMask() & LockBitX) == 0);   // and it is still typed

    EXPECT_TRUE(s.lockZeroIfFree(LockBitY));    // free: freeze it at 0
    EXPECT_TRUE(s.lockZeroIfFree(LockBitZ));
    expectVec(s.getSolvedPoint(), 150, 0, 0);
}

TEST(Solver, LockZeroIfFreeLeavesALockedFieldAlone)
{
    AxisFlowSolver s;
    s.lockValueY(7.0);                  // a real lock, not zero
    EXPECT_FALSE(s.lockZeroIfFree(LockBitY));
    EXPECT_DOUBLE_EQ(s.getValueY(), 7.0);          // not overwritten with 0
    EXPECT_TRUE((s.lockMask() & LockBitY) != 0);

    EXPECT_TRUE(s.lockZeroIfFree(LockBitX));       // a free slot still freezes
    EXPECT_DOUBLE_EQ(s.getValueX(), 0.0);
}

// ---- candidate axis under locks --------------------------------------------
// A lock that pins the point onto an axis keeps the candidate axis visible
// (compass feedback that the cursor is riding the axis). Lock feedback, not
// soft indexing: it needs no view scale and works in any frame.

TEST(Solver, SmartLockPairKeepsTheCandidateAxisVisible)
{
    AxisFlowSolver s;
    s.lockValueY(0.0);                  // SmartLock along X
    s.lockValueZ(0.0);
    s.setRawPoint(V(7, 2, 0));
    const IndexingResult r = s.indexing();
    EXPECT_TRUE(r.axisActive);          // no setViewScale() on purpose
    EXPECT_EQ(r.axis, IndexAxis::X);
    EXPECT_EQ(r.kind, IndexKind::Axis);
}

TEST(Solver, OffAxisLockDoesNotLightTheCandidateAxis)
{
    AxisFlowSolver s;
    s.setRawPoint(V(3, 4, 0));
    s.lockValueY(4.0);                  // frozen off the axis: a parallel line
    EXPECT_FALSE(s.indexing().axisActive);
}

TEST(Solver, PolarAngleLockLightsTheMatchingAxis)
{
    AxisFlowSolver s;
    s.setMode(CompassMode::Polar);
    s.setRawPoint(V(3, 4, 0));
    s.lockValueAngle(90.0);             // polar SmartLock onto the +Y ray
    const IndexingResult r = s.indexing();
    EXPECT_TRUE(r.axisActive);
    EXPECT_EQ(r.axis, IndexAxis::Y);
    s.lockValueAngle(-180.0);           // (-180,180] end of the atan2 range
    EXPECT_EQ(s.indexing().axis, IndexAxis::X);
}

// ---- compass follows direction ---------------------------------------------
// rotateToDirection() aligns the compass +X (u) with the segment just drawn.

TEST(Solver, FollowKeepNormalRotatesInPlaneOnly)
{
    AxisFlowSolver s;
    s.rotateToDirection(V(3, 4, 7), /*keepNormal=*/true);   // z part is dropped
    expectVec(s.getPlaneU(), 0.6, 0.8, 0);
    expectVec(s.getPlaneNormal(), 0, 0, 1);                 // Z untouched
    expectVec(s.getPlaneV(), -0.8, 0.6, 0);                 // v = n x u
}

TEST(Solver, FollowFullTakesTheDirectionAndKeepsTheNormalClose)
{
    AxisFlowSolver s;
    const double r = 1.0 / std::sqrt(2.0);
    s.rotateToDirection(V(1, 0, 1), /*keepNormal=*/false);
    expectVec(s.getPlaneU(), r, 0, r);
    expectVec(s.getPlaneV(), 0, 1, 0);                      // old v survives
    expectVec(s.getPlaneNormal(), -r, 0, r);                // closest to old +Z
}

TEST(Solver, FollowFullAlongTheOldNormalFallsBackToOldV)
{
    AxisFlowSolver s;
    s.rotateToDirection(V(0, 0, 5), /*keepNormal=*/false);  // straight up
    expectVec(s.getPlaneU(), 0, 0, 1);
    expectVec(s.getPlaneNormal(), 0, 1, 0);                 // old v takes over
    expectVec(s.getPlaneV(), 1, 0, 0);                      // v = n x u
}

TEST(Solver, FollowIgnoresADegenerateDirection)
{
    AxisFlowSolver s;
    s.rotateToDirection(V(0, 0, 0), false);                 // zero segment
    expectVec(s.getPlaneU(), 1, 0, 0);
    s.rotateToDirection(V(0, 0, 3), true);                  // along n, keep Z:
    expectVec(s.getPlaneU(), 1, 0, 0);                      // nothing in-plane
    expectVec(s.getPlaneNormal(), 0, 0, 1);
}

TEST(Solver, FollowedCompassSolvesInTheNewFrame)
{
    AxisFlowSolver s;
    s.rotateToDirection(V(0, 5, 0), true);                  // u -> world +Y
    s.setRawPoint(V(0, 7, 0));                              // along the new u
    const IndexingResult ix = s.indexing();
    EXPECT_DOUBLE_EQ(ix.lx, 7.0);                           // local x = 7
    EXPECT_DOUBLE_EQ(ix.ly, 0.0);
}

// ---- rotate about the compass's own axis ---------------------------------

TEST(Solver, RotateAboutXSwingsYIntoZ)
{
    // Right-hand rule about +X: v -> n, n -> -v; u untouched.
    AxisFlowSolver s;
    s.rotateAboutAxis(0, 90.0);
    expectVec(s.getPlaneU(), 1, 0, 0);
    expectVec(s.getPlaneV(), 0, 0, 1);
    expectVec(s.getPlaneNormal(), 0, -1, 0);
}

TEST(Solver, RotateAboutYSwingsZIntoX)
{
    AxisFlowSolver s;
    s.rotateAboutAxis(1, 90.0);
    expectVec(s.getPlaneU(), 0, 0, -1);
    expectVec(s.getPlaneV(), 0, 1, 0);
    expectVec(s.getPlaneNormal(), 1, 0, 0);
}

TEST(Solver, RotateAboutZSwingsXIntoY)
{
    AxisFlowSolver s;
    s.rotateAboutAxis(2, 90.0);
    expectVec(s.getPlaneU(), 0, 1, 0);
    expectVec(s.getPlaneV(), -1, 0, 0);
    expectVec(s.getPlaneNormal(), 0, 0, 1);
}

TEST(Solver, FourRotationsReturnToTheStart)
{
    AxisFlowSolver s;
    for (int i = 0; i < 4; ++i)
        s.rotateAboutAxis(0, 90.0);
    expectVec(s.getPlaneU(), 1, 0, 0, 1e-9);
    expectVec(s.getPlaneV(), 0, 1, 0, 1e-9);
    expectVec(s.getPlaneNormal(), 0, 0, 1, 1e-9);
}

TEST(Solver, RotateAboutIsRelativeToTheCurrentPlane)
{
    // Unlike RotateTop/Front/Side, these work from wherever the compass is.
    AxisFlowSolver s;
    s.setPlane(V(0, 1, 0), V(0, 0, 1), V(1, 0, 0));   // side view
    s.rotateAboutAxis(2, 90.0);                        // about its own normal
    expectVec(s.getPlaneU(), 0, 0, 1);
    expectVec(s.getPlaneV(), 0, -1, 0);
    expectVec(s.getPlaneNormal(), 1, 0, 0);            // the axis itself stays
}

TEST(Solver, RotateAboutKeepsTheFrameOrthonormal)
{
    AxisFlowSolver s;
    s.rotateAboutAxis(1, 37.0);   // an arbitrary angle, not just 90
    const Base::Vector3d u = s.getPlaneU();
    const Base::Vector3d v = s.getPlaneV();
    const Base::Vector3d n = s.getPlaneNormal();
    EXPECT_NEAR(u.Length(), 1.0, kEps);
    EXPECT_NEAR(v.Length(), 1.0, kEps);
    EXPECT_NEAR(n.Length(), 1.0, kEps);
    EXPECT_NEAR(u.Dot(v), 0.0, kEps);
    EXPECT_NEAR(u.Dot(n), 0.0, kEps);
    EXPECT_NEAR(v.Dot(n), 0.0, kEps);
    expectVec(u.Cross(v), n.x, n.y, n.z);   // still right-handed
}

TEST(Solver, RotateAboutIgnoresAnInvalidAxis)
{
    AxisFlowSolver s;
    s.rotateAboutAxis(7, 90.0);
    expectVec(s.getPlaneU(), 1, 0, 0);
    expectVec(s.getPlaneV(), 0, 1, 0);
    expectVec(s.getPlaneNormal(), 0, 0, 1);
}

TEST(Solver, RotateAboutMovesThePointWithTheFrame)
{
    // The whole reason the action exists: the cursor offset is re-read in the
    // new frame, so a point 5 along Y lands 5 along Z after R X.
    AxisFlowSolver s;
    s.setOrigin(V(0, 0, 0));
    s.setRawPoint(V(0, 5, 0));
    expectVec(s.getLocalOffset(), 0, 5, 0);
    s.rotateAboutAxis(0, 90.0);
    expectVec(s.getLocalOffset(), 0, 0, -5);
}

// ---- alignCompassX --------------------------------------------------------
// Aiming the compass X axis at a computed direction. Used by the extrude tool,
// which stands the compass up along a wire's normal so the drag -- and the
// typed "X 150" followed by a click or P -- runs along the extrusion.

TEST(Solver, AlignCompassXPutsUOnTheGivenDirection)
{
    AxisFlowSolver s;
    s.alignCompassX(V(0, 0, 5));            // length must not matter
    expectVec(s.getPlaneU(), 0, 0, 1);
}

TEST(Solver, AlignCompassXBuildsAnOrthonormalFrame)
{
    // The point of the helper: setPlane() normalises but does not
    // orthogonalise, and localOf() inverts the matrix by transposing it, so a
    // skewed frame would silently give wrong coordinates.
    AxisFlowSolver s;
    s.alignCompassX(V(1, 2, 3));
    const Base::Vector3d u = s.getPlaneU();
    const Base::Vector3d v = s.getPlaneV();
    const Base::Vector3d n = s.getPlaneNormal();
    EXPECT_NEAR(u.Length(), 1.0, kEps);
    EXPECT_NEAR(v.Length(), 1.0, kEps);
    EXPECT_NEAR(n.Length(), 1.0, kEps);
    EXPECT_NEAR(u.Dot(v), 0.0, kEps);
    EXPECT_NEAR(u.Dot(n), 0.0, kEps);
    EXPECT_NEAR(v.Dot(n), 0.0, kEps);
}

TEST(Solver, AlignCompassXSurvivesADirectionAlongWorldZ)
{
    // The degenerate case the helper exists to handle: "up" defaults to world
    // Z, so a dir parallel to it would collapse the cross product. A vertical
    // wire normal is exactly that, and it is not exotic -- it is any wire drawn
    // on the XY plane.
    AxisFlowSolver s;
    s.alignCompassX(V(0, 0, 1));
    const Base::Vector3d u = s.getPlaneU();
    const Base::Vector3d v = s.getPlaneV();
    const Base::Vector3d n = s.getPlaneNormal();
    expectVec(u, 0, 0, 1);
    EXPECT_NEAR(v.Length(), 1.0, kEps);
    EXPECT_NEAR(n.Length(), 1.0, kEps);
    EXPECT_NEAR(u.Dot(v), 0.0, kEps);
    EXPECT_NEAR(u.Dot(n), 0.0, kEps);
}

TEST(Solver, AlignCompassXMakesTheDragReadAsX)
{
    // What the extrude tool actually depends on: after aiming the compass at
    // the normal, a cursor 40 along that normal reads as local X = 40, so the
    // panel's X field IS the extrusion length.
    AxisFlowSolver s;
    s.setOrigin(V(1, 1, 0));
    s.alignCompassX(V(0, 0, 1));
    s.setRawPoint(V(1, 1, 40));
    expectVec(s.getLocalOffset(), 40, 0, 0);
}

TEST(Solver, AlignCompassXIsStableAcrossRepeats)
{
    // Re-aiming at the same direction must not drift the other two axes: the
    // extrude tool re-aims whenever the selection changes.
    AxisFlowSolver s;
    s.alignCompassX(V(0, 1, 0));
    const Base::Vector3d v1 = s.getPlaneV();
    const Base::Vector3d n1 = s.getPlaneNormal();
    s.alignCompassX(V(0, 1, 0));
    expectVec(s.getPlaneV(), v1.x, v1.y, v1.z);
    expectVec(s.getPlaneNormal(), n1.x, n1.y, n1.z);
}

// ---- planarity ------------------------------------------------------------
// Points picked in the 3D view are unprojected through Coin's single-precision
// types, which left them ~5e-5 mm off the compass plane at metre-scale
// coordinates -- 500x OCC's default confusion of 1e-7, so a polyline drawn flat
// was rejected as non-planar by the extrude command. The tool now snaps the raw
// point onto the plane in double precision before handing it over; these pin the
// solver's half of the contract, that a raw point ON the plane stays on it.

TEST(Solver, SolvedPointStaysOnThePlane)
{
    AxisFlowSolver s;
    // A tilted plane with a far-from-origin anchor: the case that hurt, since
    // float error scales with the magnitude of the coordinates.
    Base::Vector3d n(0.1, 0.2, 0.97);
    n.Normalize();
    s.alignCompassX(V(1, 0, 0));
    s.setOrigin(V(1200, -800, 350));
    const Base::Vector3d o = s.getOrigin();
    const Base::Vector3d u = s.getPlaneU();
    const Base::Vector3d v = s.getPlaneV();
    const Base::Vector3d nn = s.getPlaneNormal();

    for (int i = 1; i <= 20; ++i) {
        const double a = i * 137.0, b = i * -91.0;
        s.setRawPoint(o + u * a + v * b);           // exactly on the plane
        const Base::Vector3d p = s.getSolvedPoint();
        EXPECT_NEAR((p - o).Dot(nn), 0.0, 1e-9);
    }
}

TEST(Solver, AnOutOfPlaneRawPointIsNotSilentlyFlattened)
{
    // The other half: when a point IS genuinely off the plane -- an object snap
    // to an endpoint above it -- the solver must pass that through. Flattening
    // everything would have been the lazy fix for the drift and would have
    // broken snapping to geometry off the working plane.
    AxisFlowSolver s;
    s.setOrigin(V(0, 0, 0));
    s.setRawPoint(V(3, 4, 25));
    EXPECT_NEAR(s.getSolvedPoint().z, 25.0, kEps);
}
